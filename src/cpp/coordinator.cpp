#include "coordinator.h"
#include "messages.h"
#include "rs_codec.h"

#include <simgrid/s4u.hpp>

#include <algorithm>
#include <stdexcept>

XBT_LOG_EXTERNAL_DEFAULT_CATEGORY(agent_memory_ec);

namespace sg4 = simgrid::s4u;

namespace {

int find_target_block_idx(const StripeMeta& stripe, const std::string& chunk_id)
{
  for (const auto& blk : stripe.data_blocks) {
    if (!blk.is_padding && blk.chunk_id == chunk_id)
      return blk.block_idx;
  }
  return -1;
}

std::vector<unsigned char> reconstruct_chunk_bytes(
    const ChunkLocation& loc,
    const StripeMeta& stripe,
    const std::string& request_id)
{
  std::vector<int> available_rows;
  std::vector<std::vector<unsigned char>> available_shards;

  const std::string reply_mbox_name = coord_reply_mailbox(request_id);
  auto* reply_mbox = sg4::Mailbox::by_name(reply_mbox_name);

  // 先请求 data rows
  for (const auto& blk : stripe.data_blocks) {
    if (blk.is_padding)
      continue;

    auto* req = new Message{};
    req->type = MsgType::READ_SHARD;
    req->src = reply_mbox_name;
    req->dst = node_mailbox(blk.node);
    req->request_id = request_id;
    req->stripe_id = stripe.stripe_id;
    req->row_idx = blk.block_idx;

    sg4::Mailbox::by_name(node_mailbox(blk.node))->put(req, 64);
  }

  // 再请求 parity rows
  for (const auto& p : stripe.parity_blocks) {
    auto* req = new Message{};
    req->type = MsgType::READ_SHARD;
    req->src = reply_mbox_name;
    req->dst = node_mailbox(p.node);
    req->request_id = request_id;
    req->stripe_id = stripe.stripe_id;
    req->row_idx = RS_K + p.block_idx;

    sg4::Mailbox::by_name(node_mailbox(p.node))->put(req, 64);
  }

  // 期待总回复数 = real data blocks + parity blocks
  int expected = 0;
  for (const auto& blk : stripe.data_blocks)
    if (!blk.is_padding)
      expected++;
  expected += static_cast<int>(stripe.parity_blocks.size());

  for (int i = 0; i < expected; ++i) {
    auto* msg = reply_mbox->get<Message>();
    if (msg == nullptr)
      continue;

    if (msg->type == MsgType::READ_SHARD_REPLY && msg->ok) {
      available_rows.push_back(msg->row_idx);
      available_shards.push_back(msg->payload);
    }
    delete msg;
  }

  if (static_cast<int>(available_rows.size()) < stripe.k)
    throw std::runtime_error("not enough shards for reconstruct");

  // 只取前 K 个成功返回的 shard
  std::vector<int> rows_k;
  std::vector<std::vector<unsigned char>> shards_k;
  for (int i = 0; i < stripe.k; ++i) {
    rows_k.push_back(available_rows[i]);
    shards_k.push_back(available_shards[i]);
  }

  auto recovered = rs::recover_data_shards(rows_k, shards_k, stripe.k, stripe.m);

  int target_block_idx = find_target_block_idx(stripe, loc.chunk_id);
  if (target_block_idx < 0 || target_block_idx >= stripe.k)
    throw std::runtime_error("target chunk block_idx not found");

  std::vector<unsigned char> out = recovered[target_block_idx];
  if (static_cast<long>(out.size()) > loc.size)
    out.resize(static_cast<size_t>(loc.size));
  return out;
}

} // namespace

void coordinator_actor(CoordinatorConfig cfg)
{
  auto* inbox = sg4::Mailbox::by_name(coord_mailbox());

  XBT_INFO("coordinator started");

  while (true) {
    auto* msg = inbox->get<Message>();
    if (msg == nullptr)
      continue;

    if (msg->type == MsgType::SHUTDOWN) {
      delete msg;
      break;
    }

    if (msg->type == MsgType::RECONSTRUCT_CHUNK) {
      auto* reply = new Message{};
      reply->type = MsgType::RECONSTRUCT_CHUNK_REPLY;
      reply->src = coord_mailbox();
      reply->chunk_id = msg->chunk_id;

      try {
        const auto& loc = cfg.chunk_map->at(msg->chunk_id);
        const auto& stripe = cfg.stripe_map->at(loc.stripe_id);

        auto restored = reconstruct_chunk_bytes(loc, stripe, msg->request_id);
        reply->ok = true;
        reply->payload = std::move(restored);

        XBT_INFO("coordinator reconstructed chunk=%s stripe=%d size=%ld",
                 loc.chunk_id.c_str(), loc.stripe_id, loc.size);
      } catch (const std::exception& e) {
        reply->ok = false;
        reply->error = e.what();
        XBT_WARN("reconstruct failed chunk=%s err=%s",
                 msg->chunk_id.c_str(), e.what());
      }

      auto* dst = sg4::Mailbox::by_name(msg->src);
      dst->put(reply, reply->payload.empty() ? 1 : reply->payload.size());
    }

    delete msg;
  }

  XBT_INFO("coordinator exited");
}