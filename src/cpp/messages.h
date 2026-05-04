#pragma once

#include <string>
#include <vector>

enum class MsgType {
  READ_CHUNK,
  READ_CHUNK_REPLY,
  READ_SHARD,
  READ_SHARD_REPLY,
  RECONSTRUCT_CHUNK,
  RECONSTRUCT_CHUNK_REPLY,
  FAIL_NODE,
  RECOVER_NODE,
  SHUTDOWN
};

struct Message {
  MsgType type = MsgType::READ_CHUNK;

  std::string src;
  std::string dst;
  std::string request_id;

  std::string chunk_id;

  int stripe_id = -1;
  int row_idx = -1;      // 0..K-1 data, K..K+M-1 parity
  int block_idx = -1;    // local block idx
  int node_id = -1;

  bool ok = false;
  bool is_cache = false;

  std::vector<unsigned char> payload;
  std::string error;
};