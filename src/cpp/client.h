#pragma once

#include "common.h"
#include <string>
#include <unordered_map>

struct ClientConfig {
  std::string client_id;
  double run_after = 0.0;
  bool reverse_order = false;
  int max_requests = 0;
  std::string original_chunks_path;
  const std::unordered_map<std::string, ChunkLocation>* chunk_map = nullptr;
};

void client_actor(ClientConfig cfg);