#pragma once

#include "common.h"
#include <string>
#include <unordered_map>
#include <vector>

struct NodeConfig {
  int node_id = -1;
  std::string storage_root;
  std::string original_chunks_path;
  const std::unordered_map<std::string, ChunkLocation>* chunk_map = nullptr;
  const std::unordered_map<int, StripeMeta>* stripe_map = nullptr;
};

void storage_node_actor(NodeConfig cfg);