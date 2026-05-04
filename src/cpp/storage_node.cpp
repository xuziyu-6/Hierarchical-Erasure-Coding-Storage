#include "storage_node.h"
#include "messages.h"

#include <simgrid/s4u.hpp>

#include <filesystem>
#include <fstream>
#include <regex>
#include <unordered_set>

XBT_LOG_EXTERNAL_DEFAULT_CATEGORY(agent_memory_ec);

namespace sg4 = simgrid::s4u;
namespace fs = std::filesystem;

namespace {

struct NodeLocalState {
  int node_id = -1;
  bool failed = false;

  std::unordered_map<std::string, std::vector<unsigned char>> cached_chunks;
  std::unordered_map<std::string, std::vector<unsigned char>> data_chunks;
  std::unordered_map<std::string, std::vector<unsigned char>> shard_map;
};

std::string extract_string(const std::string& line, const std::string& key)
{
  std::regex re("\"" + key + "\"\\s*:\\s*\"([^\"]*)\"");
  std::smatch m;
  if (std::regex_search(line, m, re))
    return m[1];
  return "";
}

std::unordered_map<std::string, std::vector<unsigned char>>
load_original_chunk_bytes(const std::string& path)
{
  std::unordered_map<std::string, std::vector<unsigned char>> mp;
  std::ifstream fin(path);
  if (!fin)
    throw std::runtime_error("Cannot open original chunks file: " + path);

  std::string line;
  while (std::getline(fin, line)) {
    if (line.empty())
      continue;
    std::string chunk_id = extract_string(line, "chunk_id");
    std::string text = extract_string(line, "text");
    if (!chunk_id.empty()) {
      mp[chunk_id] = std::vector<unsigned char>(text.begin(), text.end());
    }
  }
  return mp;
}

void load_shards_from_disk(NodeLocalState& state, const std::string& storage_root)
{
  fs::path node_dir = fs::path(storage_root) / ("node_" + std::to_string(state.node_id));
  if (!fs::exists(node_dir))
    return;

  std::regex data_re(R"(stripe_(\d+)_data_(\d+)\.bin)");
  std::regex parity_re(R"(stripe_(\d+)_parity_(\d+)\.bin)");

  for (const auto& ent : fs::directory_iterator(node_dir)) {
    if (!ent.is_regular_file())
      continue;

    std::string fn = ent.path().filename().string();
    std::smatch m;

    int stripe_id = -1;
    int row_idx = -1;

    if (std::regex_match(fn, m, data_re)) {
      stripe_id = std::stoi(m[1]);
      row_idx = std::stoi(m[2]); // data row: 0..K-1
    } else if (std::regex_match(fn, m, parity_re)) {
      stripe_id = std::stoi(m[1]);
      row_idx = RS_K + std::stoi(m[2]); // parity row: K..K+M-1
    } else {
      continue;
    }

    std::ifstream fin(ent.path(), std::ios::binary);
    std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(fin)),
                                     std::istreambuf_iterator<char>());
    state.shard_map[shard_key(stripe_id, row_idx)] = bytes;
  }
}

NodeLocalState load_node_state(const NodeConfig& cfg)
{
  NodeLocalState state;
  state.node_id = cfg.node_id;

  auto original_map = load_original_chunk_bytes(cfg.original_chunks_path);

  if (cfg.chunk_map != nullptr) {
    for (const auto& kv : *cfg.chunk_map) {
      const auto& loc = kv.second;
      auto it = original_map.find(loc.chunk_id);
      if (it == original_map.end())
        continue;

      if (loc.data_node == cfg.node_id)
        state.data_chunks[loc.chunk_id] = it->second;

      for (int cn : loc.cache_nodes) {
        if (cn == cfg.node_id) {
          state.cached_chunks[loc.chunk_id] = it->second;
          break;
        }
      }
    }
  }

  load_shards_from_disk(state, cfg.storage_root);
  return state;
}

void send_reply(const Message& req, Message* reply, size_t payload_size)
{
  reply->request_id = req.request_id;
  reply->dst = req.src;
  auto* mbox = sg4::Mailbox::by_name(req.src);
  mbox->put(reply, payload_size);
}

void handle_read_chunk(const Message& req, NodeLocalState& state)
{
  auto* reply = new Message{};
  reply->type = MsgType::READ_CHUNK_REPLY;
  reply->src = node_mailbox(state.node_id);
  reply->chunk_id = req.chunk_id;

  if (state.failed) {
    reply->ok = false;
    reply->error = "node failed";
    send_reply(req, reply, 1);
    return;
  }

  if (req.is_cache) {
    auto it = state.cached_chunks.find(req.chunk_id);
    if (it != state.cached_chunks.end()) {
      reply->ok = true;
      reply->is_cache = true;
      reply->payload = it->second;
      send_reply(req, reply, reply->payload.size());
      return;
    }
  } else {
    auto it = state.data_chunks.find(req.chunk_id);
    if (it != state.data_chunks.end()) {
      reply->ok = true;
      reply->is_cache = false;
      reply->payload = it->second;
      send_reply(req, reply, reply->payload.size());
      return;
    }
  }

  reply->ok = false;
  reply->error = "chunk not found on node";
  send_reply(req, reply, 1);
}

void handle_read_shard(const Message& req, NodeLocalState& state)
{
  auto* reply = new Message{};
  reply->type = MsgType::READ_SHARD_REPLY;
  reply->src = node_mailbox(state.node_id);
  reply->stripe_id = req.stripe_id;
  reply->row_idx = req.row_idx;

  if (state.failed) {
    reply->ok = false;
    reply->error = "node failed";
    send_reply(req, reply, 1);
    return;
  }

  auto it = state.shard_map.find(shard_key(req.stripe_id, req.row_idx));
  if (it == state.shard_map.end()) {
    reply->ok = false;
    reply->error = "shard not found";
    send_reply(req, reply, 1);
    return;
  }

  reply->ok = true;
  reply->payload = it->second;
  send_reply(req, reply, reply->payload.size());
}

} // namespace

void storage_node_actor(NodeConfig cfg)
{
  NodeLocalState state = load_node_state(cfg);
  auto* inbox = sg4::Mailbox::by_name(node_mailbox(cfg.node_id));

  XBT_INFO("storage_node_%d started, cache_chunks=%zu data_chunks=%zu shards=%zu",
           cfg.node_id,
           state.cached_chunks.size(),
           state.data_chunks.size(),
           state.shard_map.size());

  while (true) {
    auto* msg = inbox->get<Message>();
    if (msg == nullptr)
      continue;

    if (msg->type == MsgType::SHUTDOWN) {
      delete msg;
      break;
    }

    if (msg->type == MsgType::FAIL_NODE) {
      state.failed = true;
      XBT_INFO("node%d enters failed state", cfg.node_id);
      delete msg;
      continue;
    }

    if (msg->type == MsgType::RECOVER_NODE) {
      state.failed = false;
      XBT_INFO("node%d recovers", cfg.node_id);
      delete msg;
      continue;
    }

    switch (msg->type) {
      case MsgType::READ_CHUNK:
        handle_read_chunk(*msg, state);
        break;
      case MsgType::READ_SHARD:
        handle_read_shard(*msg, state);
        break;
      default:
        break;
    }

    delete msg;
  }

  XBT_INFO("storage_node_%d exited", cfg.node_id);
}