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

struct ChunkLocation {
  std::string chunk_id;
  std::string tier;
  std::string scheme;
  int stripe_id = -1;
  int data_node = -1;
  long size = 0;
  std::vector<int> rs_nodes;
  std::vector<int> parity_nodes;
  std::vector<int> cache_nodes;
  std::vector<int> replica_nodes;
};

struct StorageState {
  std::unordered_set<std::string> failed_nodes;
  std::unordered_map<std::string, ChunkLocation> chunk_map;
};

static StorageState g_state;
static std::string g_layout_path = "../outputs/simgrid_layout_v1.jsonl";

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
  std::ifstream fin(g_layout_path);
  if (!fin) {
    XBT_ERROR("Cannot open layout file: %s", g_layout_path.c_str());
    return;
  }

  std::string line;
  size_t loaded = 0;

  while (std::getline(fin, line)) {
    if (line.empty())
      continue;

    ChunkLocation loc;
    loc.chunk_id      = extract_string(line, "chunk_id");
    loc.tier          = extract_string(line, "tier");
    loc.scheme        = extract_string(line, "scheme");
    loc.stripe_id     = static_cast<int>(extract_long(line, "stripe_id", -1));
    loc.data_node     = static_cast<int>(extract_long(line, "data_node", -1));
    loc.size          = extract_long(line, "size", 0);
    loc.rs_nodes      = extract_int_array(line, "rs_nodes");
    loc.parity_nodes  = extract_int_array(line, "parity_nodes");
    loc.cache_nodes   = extract_int_array(line, "cache_nodes");
    loc.replica_nodes = extract_int_array(line, "replica_nodes");

    if (loc.chunk_id.empty())
      continue;

    g_state.chunk_map[loc.chunk_id] = loc;
    loaded++;
  }

  XBT_INFO("Loaded %zu chunks from layout file %s", loaded, g_layout_path.c_str());
}

static std::string decide_read_path(const ChunkLocation& loc)
{
  if (loc.scheme == "replica3") {
    for (int n : loc.replica_nodes) {
      if (!is_failed_node(n))
        return "replica_direct";
    }
    return "unrecoverable";
  }

  // 主方案先看 hot cache
  for (int cache_node : loc.cache_nodes) {
    if (!is_failed_node(cache_node))
      return "hot_cache";
  }

  // data node 直接可读
  if (loc.data_node >= 0 && !is_failed_node(loc.data_node))
    return "rs_direct";

  // 修 bug：只统计“唯一失效节点”，避免 parity 被重复计数
  std::unordered_set<int> unique_failed;
  for (int n : loc.rs_nodes) {
    if (is_failed_node(n))
      unique_failed.insert(n);
  }
  for (int n : loc.parity_nodes) {
    if (is_failed_node(n))
      unique_failed.insert(n);
  }

  // RS(8,2): 失效唯一节点数 <= 2，则可重构
  if (static_cast<int>(unique_failed.size()) <= 2)
    return "rs_reconstruct";

  return "unrecoverable";
}

static double compute_read_cost(const ChunkLocation& loc, const std::string& path)
{
  double base = static_cast<double>(loc.size) / 1000000.0;

  if (path == "hot_cache")
    return base * 0.85;
  if (path == "replica_direct")
    return base * 0.95;
  if (path == "rs_direct")
    return base * 1.00;
  if (path == "rs_reconstruct")
    return base * 2.50;

  return base * 5.00;
}

static bool hotter_or_more_recent(const std::string& a_id, const std::string& b_id)
{
  const auto& a = g_state.chunk_map.at(a_id);
  const auto& b = g_state.chunk_map.at(b_id);

  // 先按 hot/cold
  int a_hot = (a.tier == "hot") ? 1 : 0;
  int b_hot = (b.tier == "hot") ? 1 : 0;
  if (a_hot != b_hot)
    return a_hot > b_hot;

  // 再按 stripe_id 降序，近似 recent 优先
  if (a.stripe_id != b.stripe_id)
    return a.stripe_id > b.stripe_id;

  // 最后按 chunk_id 保持稳定
  return a_id < b_id;
}

static void run_sample_reads(const std::string& tag)
{
  std::vector<std::string> chunk_ids;
  chunk_ids.reserve(g_state.chunk_map.size());
  for (const auto& kv : g_state.chunk_map)
    chunk_ids.push_back(kv.first);

  // 改成 hot / recent 优先
  std::sort(chunk_ids.begin(), chunk_ids.end(), hotter_or_more_recent);

  int shown = 0;
  int hot_cache_reads = 0;
  int replica_direct_reads = 0;
  int rs_direct_reads = 0;
  int rs_reconstruct_reads = 0;
  int unrecoverable_reads = 0;
  double total_latency = 0.0;

  for (const auto& chunk_id : chunk_ids) {
    const auto& loc = g_state.chunk_map.at(chunk_id);
    std::string path = decide_read_path(loc);

    if (path == "hot_cache")
      hot_cache_reads++;
    else if (path == "replica_direct")
      replica_direct_reads++;
    else if (path == "rs_direct")
      rs_direct_reads++;
    else if (path == "rs_reconstruct")
      rs_reconstruct_reads++;
    else
      unrecoverable_reads++;

    double cost = compute_read_cost(loc, path);
    total_latency += cost;

    XBT_INFO("%s READ chunk=%s size=%ld scheme=%s tier=%s stripe=%d data_node=node%d path=%s",
             tag.c_str(), loc.chunk_id.c_str(), loc.size, loc.scheme.c_str(),
             loc.tier.c_str(), loc.stripe_id, loc.data_node, path.c_str());

    sg4::this_actor::sleep_for(cost);

    shown++;
    if (shown >= 200)
      break;
  }

  double avg_latency = shown > 0 ? total_latency / shown : 0.0;

  XBT_INFO("%s SUMMARY total_reads=%d avg_latency=%.8f replica_direct=%d hot_cache=%d rs_direct=%d rs_reconstruct=%d unrecoverable=%d",
           tag.c_str(), shown, avg_latency, replica_direct_reads, hot_cache_reads,
           rs_direct_reads, rs_reconstruct_reads, unrecoverable_reads);
}

static void client_actor_before_failure()
{
  sg4::this_actor::sleep_for(1.0);
  run_sample_reads("BEFORE_FAIL");
}

static void client_actor_after_failure()
{
  sg4::this_actor::sleep_for(2.2);
  run_sample_reads("AFTER_FAIL");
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

  if (argc >= 2)
    g_layout_path = argv[1];

  e.load_platform("../platform/platform.xml");
  load_layout();

  auto* client = e.host_by_name("client");
  auto* coord  = e.host_by_name("coord");

  sg4::Actor::create("client_actor_before_failure", client, client_actor_before_failure);
  sg4::Actor::create("failure_injector", coord, failure_injector);
  sg4::Actor::create("client_actor_after_failure", client, client_actor_after_failure);

  e.run();
  return 0;
}