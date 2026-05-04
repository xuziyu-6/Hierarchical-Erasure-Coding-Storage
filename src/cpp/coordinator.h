#pragma once

#include "common.h"
#include <unordered_map>

struct CoordinatorConfig {
  const std::unordered_map<std::string, ChunkLocation>* chunk_map = nullptr;
  const std::unordered_map<int, StripeMeta>* stripe_map = nullptr;
};

void coordinator_actor(CoordinatorConfig cfg);