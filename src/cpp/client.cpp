#include "client.h"
#include "messages.h"
#include "stats.h"

#include <simgrid/s4u.hpp>

#include <algorithm>
#include <fstream>
#include <regex>
#include <unordered_map>
#include <vector>

XBT_LOG_EXTERNAL_DEFAULT_CATEGORY(agent_memory_ec);

namespace sg4 = simgrid::s4u;

namespace {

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

std::string make_request_id(const std::string& client_id, int seq)
{
  long long t = static_cast<long long>(sg4::Engine::get_clock() * 1000000.0);
  return client_id + "_" + std::to_string(seq) + "_" + std::to_string(t);
}

bool try_read_from_cache(const std::string& client_id,
                         const std::string& request_id,
                         const ChunkLocation& loc,
                         std::vector<unsigned char>& out)
{
  auto* reply_mbox = sg4::Mailbox::by_name(client_mailbox(client_id));

  for (int cache_node : loc.cache_nodes) {
    auto* req = new Message{};
    req->type = MsgType::READ_CHUNK;
    req->src = client_mailbox(client_id);
    req->dst = node_mailbox(cache_node);
    req->request_id = request_id;
    req->chunk_id = loc.chunk_id;
    req->is_cache = true;

    sg4::Mailbox::by_name(node_mailbox(cache_node))->put(req, 64);

    auto* reply = reply_mbox->get<Message>();
    bool ok = (reply != nullptr && reply->type == MsgType::READ_CHUNK_REPLY && reply->ok);
    if (ok) {
      out = reply->payload;
      delete reply;
      return true;
    }
    if (reply)
      delete reply;
  }

  return false;
}

bool try_read_direct(const std::string& client_id,
                     const std::string& request_id,
                     const ChunkLocation& loc,
                     std::vector<unsigned char>& out)
{
  auto* req = new Message{};
  req->type = MsgType::READ_CHUNK;
  req->src = client_mailbox(client_id);
  req->dst = node_mailbox(loc.data_node);
  req->request_id = request_id;
  req->chunk_id = loc.chunk_id;
  req->is_cache = false;

  sg4::Mailbox::by_name(node_mailbox(loc.data_node))->put(req, 64);

  auto* reply_mbox = sg4::Mailbox::by_name(client_mailbox(client_id));
  auto* reply = reply_mbox->get<Message>();

  bool ok = (reply != nullptr && reply->type == MsgType::READ_CHUNK_REPLY && reply->ok);
  if (ok)
    out = reply->payload;

  if (reply)
    delete reply;

  return ok;
}

bool try_read_reconstruct(const std::string& client_id,
                          const std::string& request_id,
                          const ChunkLocation& loc,
                          std::vector<unsigned char>& out)
{
  auto* req = new Message{};
  req->type = MsgType::RECONSTRUCT_CHUNK;
  req->src = client_mailbox(client_id);
  req->dst = coord_mailbox();
  req->request_id = request_id;
  req->chunk_id = loc.chunk_id;
  req->stripe_id = loc.stripe_id;

  sg4::Mailbox::by_name(coord_mailbox())->put(req, 64);

  auto* reply_mbox = sg4::Mailbox::by_name(client_mailbox(client_id));
  auto* reply = reply_mbox->get<Message>();

  bool ok = (reply != nullptr &&
             reply->type == MsgType::RECONSTRUCT_CHUNK_REPLY &&
             reply->ok);
  if (ok)
    out = reply->payload;

  if (reply)
    delete reply;

  return ok;
}

std::string stage_from_client_id(const std::string& client_id)
{
  if (client_id.find("before") != std::string::npos)
    return "before_failure";
  return "after_failure";
}

} // namespace

void client_actor(ClientConfig cfg)
{
  sg4::this_actor::sleep_for(cfg.run_after);

  auto original_map = load_original_chunk_bytes(cfg.original_chunks_path);

  std::vector<std::string> chunk_ids;
  if (cfg.chunk_map != nullptr) {
    chunk_ids.reserve(cfg.chunk_map->size());
    for (const auto& kv : *cfg.chunk_map)
      chunk_ids.push_back(kv.first);
  }

  if (cfg.reverse_order)
    std::sort(chunk_ids.begin(), chunk_ids.end(), std::greater<>());
  else
    std::sort(chunk_ids.begin(), chunk_ids.end());

  const std::string stage = stage_from_client_id(cfg.client_id);

  int shown = 0;
  int seq = 0;

  for (const auto& chunk_id : chunk_ids) {
    const auto& loc = cfg.chunk_map->at(chunk_id);
    auto it = original_map.find(chunk_id);
    if (it == original_map.end())
      continue;

    std::vector<unsigned char> returned;
    std::string path = "failed";
    bool ok = false;

    std::string request_id = make_request_id(cfg.client_id, seq++);
    double t0 = sg4::Engine::get_clock();

    if (try_read_from_cache(cfg.client_id, request_id, loc, returned)) {
      path = "hot_cache";
      ok = true;
    } else if (try_read_direct(cfg.client_id, request_id, loc, returned)) {
      path = "rs_direct";
      ok = true;
    } else if (try_read_reconstruct(cfg.client_id, request_id, loc, returned)) {
      path = "rs_reconstruct";
      ok = true;
    }

    if (ok && returned != it->second) {
      XBT_WARN("[%s] chunk=%s byte mismatch after path=%s",
               cfg.client_id.c_str(), chunk_id.c_str(), path.c_str());
      ok = false;
      path = "failed";
    }

    double t1 = sg4::Engine::get_clock();
    record_read(stage, path, loc.size, t1 - t0, ok);

    XBT_INFO("[%s] READ chunk=%s tier=%s stripe=%d path=%s ok=%d size=%ld",
             cfg.client_id.c_str(),
             chunk_id.c_str(),
             loc.tier.c_str(),
             loc.stripe_id,
             path.c_str(),
             ok ? 1 : 0,
             loc.size);

    shown++;
    if (cfg.max_requests > 0 && shown >= cfg.max_requests)
      break;
  }

  XBT_INFO("[%s] finished", cfg.client_id.c_str());
}