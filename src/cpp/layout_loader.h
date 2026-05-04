#pragma once

#include "common.h"
#include <string>
#include <unordered_map>

std::unordered_map<std::string, ChunkLocation>
load_chunk_layout(const std::string& path);

std::unordered_map<int, StripeMeta>
load_stripe_layout(const std::string& path);