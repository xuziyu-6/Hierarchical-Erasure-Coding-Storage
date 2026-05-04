#pragma once

#include <string>
#include <unordered_map>
#include <vector>

static constexpr int NUM_NODES = 12;
static constexpr int RS_K = 8;
static constexpr int RS_M = 2;
static constexpr int RS_N = RS_K + RS_M;

struct ChunkLocation {
  std::string chunk_id;
  std::string tier;
  int stripe_id = -1;
  int data_node = -1;
  long size = 0;
  std::vector<int> rs_nodes;
  std::vector<int> parity_nodes;
  std::vector<int> cache_nodes;
};

struct DataBlockMeta {
  std::string chunk_id;
  int block_idx = -1;
  int node = -1;
  long size = 0;
  bool is_padding = false;
  std::string tier;
};

struct ParityBlockMeta {
  int block_idx = -1;
  int node = -1;
};

struct StripeMeta {
  int stripe_id = -1;
  int k = RS_K;
  int m = RS_M;
  std::vector<int> nodes;
  std::vector<DataBlockMeta> data_blocks;
  std::vector<ParityBlockMeta> parity_blocks;
};

inline std::string node_name(int node_id)
{
  return "node" + std::to_string(node_id);
}

inline std::string node_mailbox(int node_id)
{
  return "mbox_" + node_name(node_id);
}

inline std::string coord_mailbox()
{
  return "mbox_coord";
}

inline std::string client_mailbox(const std::string& client_id)
{
  return "mbox_" + client_id;
}

inline std::string coord_reply_mailbox(const std::string& request_id)
{
  return "mbox_coord_reply_" + request_id;
}

inline std::string data_block_filename(int stripe_id, int block_idx)
{
  return "stripe_" + std::to_string(stripe_id) + "_data_" + std::to_string(block_idx) + ".bin";
}

inline std::string parity_block_filename(int stripe_id, int block_idx)
{
  return "stripe_" + std::to_string(stripe_id) + "_parity_" + std::to_string(block_idx) + ".bin";
}

inline std::string shard_key(int stripe_id, int row_idx)
{
  return "stripe_" + std::to_string(stripe_id) + "_row_" + std::to_string(row_idx);
}