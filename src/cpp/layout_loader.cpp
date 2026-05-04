#include "layout_loader.h"

#include <fstream>
#include <regex>
#include <stdexcept>

namespace {

std::string extract_string(const std::string& line, const std::string& key)
{
  std::regex re("\"" + key + "\"\\s*:\\s*\"([^\"]*)\"");
  std::smatch m;
  if (std::regex_search(line, m, re))
    return m[1];
  return "";
}

long extract_long(const std::string& line, const std::string& key, long default_val = -1)
{
  std::regex re("\"" + key + "\"\\s*:\\s*(-?\\d+)");
  std::smatch m;
  if (std::regex_search(line, m, re))
    return std::stol(m[1]);
  return default_val;
}

bool extract_bool(const std::string& line, const std::string& key, bool default_val = false)
{
  std::regex re("\"" + key + "\"\\s*:\\s*(true|false)");
  std::smatch m;
  if (std::regex_search(line, m, re))
    return m[1] == "true";
  return default_val;
}

std::vector<int> extract_int_array(const std::string& line, const std::string& key)
{
  std::vector<int> result;
  std::regex re("\"" + key + "\"\\s*:\\s*\\[([^\\]]*)\\]");
  std::smatch m;
  if (std::regex_search(line, m, re)) {
    std::string content = m[1];
    std::regex num_re("(\\d+)");
    auto begin = std::sregex_iterator(content.begin(), content.end(), num_re);
    auto end   = std::sregex_iterator();
    for (auto it = begin; it != end; ++it)
      result.push_back(std::stoi((*it)[1]));
  }
  return result;
}

std::string extract_array_segment(const std::string& line, const std::string& key)
{
  std::string token = "\"" + key + "\"";
  auto pos = line.find(token);
  if (pos == std::string::npos)
    return "";

  auto lb = line.find('[', pos);
  if (lb == std::string::npos)
    return "";

  int depth = 0;
  for (size_t i = lb; i < line.size(); ++i) {
    if (line[i] == '[')
      depth++;
    else if (line[i] == ']') {
      depth--;
      if (depth == 0)
        return line.substr(lb + 1, i - lb - 1);
    }
  }
  return "";
}

std::vector<std::string> split_object_array(const std::string& content)
{
  std::vector<std::string> result;
  int depth = 0;
  size_t obj_start = std::string::npos;

  for (size_t i = 0; i < content.size(); ++i) {
    if (content[i] == '{') {
      if (depth == 0)
        obj_start = i;
      depth++;
    } else if (content[i] == '}') {
      depth--;
      if (depth == 0 && obj_start != std::string::npos) {
        result.push_back(content.substr(obj_start, i - obj_start + 1));
        obj_start = std::string::npos;
      }
    }
  }
  return result;
}

} // namespace

std::unordered_map<std::string, ChunkLocation>
load_chunk_layout(const std::string& path)
{
  std::unordered_map<std::string, ChunkLocation> chunk_map;

  std::ifstream fin(path);
  if (!fin)
    throw std::runtime_error("Cannot open chunk layout: " + path);

  std::string line;
  while (std::getline(fin, line)) {
    if (line.empty())
      continue;

    ChunkLocation loc;
    loc.chunk_id     = extract_string(line, "chunk_id");
    loc.tier         = extract_string(line, "tier");
    loc.stripe_id    = static_cast<int>(extract_long(line, "stripe_id", -1));
    loc.data_node    = static_cast<int>(extract_long(line, "data_node", -1));
    loc.size         = extract_long(line, "size", 0);
    loc.rs_nodes     = extract_int_array(line, "rs_nodes");
    loc.parity_nodes = extract_int_array(line, "parity_nodes");
    loc.cache_nodes  = extract_int_array(line, "cache_nodes");

    if (!loc.chunk_id.empty())
      chunk_map[loc.chunk_id] = loc;
  }

  return chunk_map;
}

std::unordered_map<int, StripeMeta>
load_stripe_layout(const std::string& path)
{
  std::unordered_map<int, StripeMeta> stripe_map;

  std::ifstream fin(path);
  if (!fin)
    throw std::runtime_error("Cannot open stripe layout: " + path);

  std::string line;
  while (std::getline(fin, line)) {
    if (line.empty())
      continue;

    std::string record_type = extract_string(line, "record_type");
    if (record_type != "rs_stripe")
      continue;

    StripeMeta stripe;
    stripe.stripe_id = static_cast<int>(extract_long(line, "stripe_id", -1));
    stripe.k = static_cast<int>(extract_long(line, "k", RS_K));
    stripe.m = static_cast<int>(extract_long(line, "m", RS_M));
    stripe.nodes = extract_int_array(line, "nodes");

    {
      std::string seg = extract_array_segment(line, "data_chunks");
      auto objs = split_object_array(seg);

      for (const auto& obj : objs) {
        DataBlockMeta blk;
        blk.chunk_id = extract_string(obj, "chunk_id");
        blk.block_idx = static_cast<int>(extract_long(obj, "block_idx", -1));
        blk.node = static_cast<int>(extract_long(obj, "node", -1));
        blk.size = extract_long(obj, "size", 0);
        blk.is_padding = extract_bool(obj, "is_padding", false);
        blk.tier = extract_string(obj, "tier");
        stripe.data_blocks.push_back(blk);
      }
    }

    {
      std::string seg = extract_array_segment(line, "parity_blocks");
      auto objs = split_object_array(seg);

      for (const auto& obj : objs) {
        ParityBlockMeta p;
        p.block_idx = static_cast<int>(extract_long(obj, "block_idx", -1));
        p.node = static_cast<int>(extract_long(obj, "node", -1));
        stripe.parity_blocks.push_back(p);
      }
    }

    if (stripe.stripe_id >= 0)
      stripe_map[stripe.stripe_id] = stripe;
  }

  return stripe_map;
}