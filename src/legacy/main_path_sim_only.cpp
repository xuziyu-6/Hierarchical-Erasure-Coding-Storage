#include <simgrid/s4u.hpp>

XBT_LOG_NEW_DEFAULT_CATEGORY(agent_memory_ec, "Logs for agent memory EC simulator");

#include <fstream>
#include <regex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <algorithm>

namespace sg4 = simgrid::s4u;

static const std::string LAYOUT_PATH = "../outputs/simgrid_layout_v1.jsonl";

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

struct StorageState {
  std::unordered_set<std::string> failed_nodes;
  std::unordered_map<std::string, ChunkLocation> chunk_map;
};

static StorageState g_state;

static std::string node_name(int node_id)
{
  return "node" + std::to_string(node_id);
}

static bool is_failed_node(int node_id)
{
  return g_state.failed_nodes.count(node_name(node_id)) > 0;
}

static std::string extract_string(const std::string& line, const std::string& key)
{
  std::regex re("\"" + key + "\"\\s*:\\s*\"([^\"]*)\"");
  std::smatch m;
  if (std::regex_search(line, m, re))
    return m[1];
  return "";
}

static long extract_long(const std::string& line, const std::string& key, long default_val = -1)
{
  std::regex re("\"" + key + "\"\\s*:\\s*(-?\\d+)");
  std::smatch m;
  if (std::regex_search(line, m, re))
    return std::stol(m[1]);
  return default_val;
}

static std::vector<int> extract_int_array(const std::string& line, const std::string& key)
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

static void load_layout()
{
  std::ifstream fin(LAYOUT_PATH);
  if (!fin) {
    XBT_ERROR("Cannot open layout file: %s", LAYOUT_PATH.c_str());
    return;
  }

  std::string line;
  size_t loaded = 0;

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

    if (loc.chunk_id.empty()) {
      XBT_WARN("Skipping malformed line without chunk_id");
      continue;
    }

    g_state.chunk_map[loc.chunk_id] = loc;
    loaded++;
  }

  XBT_INFO("Loaded %zu chunks from layout file %s", loaded, LAYOUT_PATH.c_str());
}

static std::string decide_read_path(const ChunkLocation& loc)
{
  // 1) hot cache 优先
  for (int cache_node : loc.cache_nodes) {
    if (!is_failed_node(cache_node))
      return "hot_cache";
  }

  // 2) 原始 data block 直接可读
  if (loc.data_node >= 0 && !is_failed_node(loc.data_node))
    return "rs_direct";

  // 3) 否则走 RS 重构
  int failed_blocks = 0;

  for (int n : loc.rs_nodes) {
    if (is_failed_node(n))
      failed_blocks++;
  }
  for (int n : loc.parity_nodes) {
    if (is_failed_node(n))
      failed_blocks++;
  }

  // RS(8,2) 最多容忍 2 块丢失
  if (failed_blocks <= 2)
    return "rs_reconstruct";

  return "unrecoverable";
}

static double compute_read_cost(const ChunkLocation& loc, const std::string& path)
{
  // 用 MB 级近似缩放成仿真时间
  double base = static_cast<double>(loc.size) / 1000000.0;

  if (path == "hot_cache")
    return base * 0.85;
  if (path == "rs_direct")
    return base * 1.00;
  if (path == "rs_reconstruct")
    return base * 2.50;

  return base * 5.00;
}

static void client_actor()
{
  sg4::this_actor::sleep_for(1.0);

  std::vector<std::string> chunk_ids;
  chunk_ids.reserve(g_state.chunk_map.size());
  for (const auto& kv : g_state.chunk_map)
    chunk_ids.push_back(kv.first);

  std::sort(chunk_ids.begin(), chunk_ids.end());

  int shown = 0;
  int hot_cache_reads = 0;
  int rs_direct_reads = 0;
  int rs_reconstruct_reads = 0;
  int unrecoverable_reads = 0;

  for (const auto& chunk_id : chunk_ids) {
    const auto& loc = g_state.chunk_map.at(chunk_id);
    std::string path = decide_read_path(loc);

    if (path == "hot_cache")
      hot_cache_reads++;
    else if (path == "rs_direct")
      rs_direct_reads++;
    else if (path == "rs_reconstruct")
      rs_reconstruct_reads++;
    else
      unrecoverable_reads++;

    XBT_INFO("READ chunk=%s size=%ld tier=%s stripe=%d data_node=node%d path=%s",
             loc.chunk_id.c_str(), loc.size, loc.tier.c_str(), loc.stripe_id,
             loc.data_node, path.c_str());

    sg4::this_actor::sleep_for(compute_read_cost(loc, path));

    shown++;
    if (shown >= 30)
      break;
  }

  XBT_INFO("READ SUMMARY before/without later failures effect in this sampled run:");
  XBT_INFO("hot_cache_reads=%d rs_direct_reads=%d rs_reconstruct_reads=%d unrecoverable_reads=%d",
           hot_cache_reads, rs_direct_reads, rs_reconstruct_reads, unrecoverable_reads);
}

static void client_actor_after_failure()
{
  sg4::this_actor::sleep_for(2.2);

  std::vector<std::string> chunk_ids;
  chunk_ids.reserve(g_state.chunk_map.size());
  for (const auto& kv : g_state.chunk_map)
    chunk_ids.push_back(kv.first);

  std::sort(chunk_ids.begin(), chunk_ids.end(), std::greater<>());

  int shown = 0;
  int hot_cache_reads = 0;
  int rs_direct_reads = 0;
  int rs_reconstruct_reads = 0;
  int unrecoverable_reads = 0;

  for (const auto& chunk_id : chunk_ids) {
    const auto& loc = g_state.chunk_map.at(chunk_id);
    std::string path = decide_read_path(loc);

    if (path == "hot_cache")
      hot_cache_reads++;
    else if (path == "rs_direct")
      rs_direct_reads++;
    else if (path == "rs_reconstruct")
      rs_reconstruct_reads++;
    else
      unrecoverable_reads++;

    XBT_INFO("POST-FAIL READ chunk=%s size=%ld tier=%s stripe=%d data_node=node%d path=%s",
             loc.chunk_id.c_str(), loc.size, loc.tier.c_str(), loc.stripe_id,
             loc.data_node, path.c_str());

    sg4::this_actor::sleep_for(compute_read_cost(loc, path));

    shown++;
    if (shown >= 30)
      break;
  }

  XBT_INFO("POST-FAIL READ SUMMARY:");
  XBT_INFO("hot_cache_reads=%d rs_direct_reads=%d rs_reconstruct_reads=%d unrecoverable_reads=%d",
           hot_cache_reads, rs_direct_reads, rs_reconstruct_reads, unrecoverable_reads);
}

static void failure_injector()
{
  sg4::this_actor::sleep_for(2.0);
  g_state.failed_nodes.insert("node0");
  g_state.failed_nodes.insert("node1");
  XBT_INFO("Injected failures: node0, node1");
}

int main(int argc, char** argv)
{
  sg4::Engine e(&argc, argv);

  e.load_platform("../platform/platform.xml");
  load_layout();

  auto* client = e.host_by_name("client");
  auto* coord  = e.host_by_name("coord");

  sg4::Actor::create("client_actor_before_failure", client, client_actor);
  sg4::Actor::create("failure_injector", coord, failure_injector);
  sg4::Actor::create("client_actor_after_failure", client, client_actor_after_failure);

  e.run();
  return 0;
}