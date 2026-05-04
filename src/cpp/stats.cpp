#include "stats.h"

#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <unordered_map>

namespace {

struct StageStats {
  long total_requests = 0;
  long success_requests = 0;
  long failed_requests = 0;

  long hot_cache_reads = 0;
  long rs_direct_reads = 0;
  long rs_reconstruct_reads = 0;

  long total_bytes = 0;
  double total_latency = 0.0;
};

std::unordered_map<std::string, StageStats> g_stats;

StageStats& stats_of(const std::string& stage)
{
  return g_stats[stage];
}

} // namespace

void init_stats()
{
  g_stats.clear();
}

void record_read(const std::string& stage,
                 const std::string& path,
                 long bytes,
                 double latency,
                 bool ok)
{
  auto& s = stats_of(stage);
  s.total_requests++;
  s.total_bytes += bytes;
  s.total_latency += latency;

  if (ok)
    s.success_requests++;
  else
    s.failed_requests++;

  if (path == "hot_cache")
    s.hot_cache_reads++;
  else if (path == "rs_direct")
    s.rs_direct_reads++;
  else if (path == "rs_reconstruct")
    s.rs_reconstruct_reads++;
}

void dump_stats_to_stdout()
{
  std::cout << "\n===== SimGrid Run Stats =====\n";
  for (const auto& kv : g_stats) {
    const auto& name = kv.first;
    const auto& s = kv.second;
    double avg_lat = (s.total_requests > 0) ? (s.total_latency / s.total_requests) : 0.0;

    std::cout << "[" << name << "] "
              << "total=" << s.total_requests
              << " success=" << s.success_requests
              << " failed=" << s.failed_requests
              << " cache=" << s.hot_cache_reads
              << " direct=" << s.rs_direct_reads
              << " reconstruct=" << s.rs_reconstruct_reads
              << " avg_latency=" << std::fixed << std::setprecision(6) << avg_lat
              << "\n";
  }
  std::cout << "=============================\n";
}

void dump_stats_to_json(const std::string& path)
{
  std::ofstream fout(path);
  fout << "{\n";
  int idx = 0;
  for (const auto& kv : g_stats) {
    const auto& name = kv.first;
    const auto& s = kv.second;
    double avg_lat = (s.total_requests > 0) ? (s.total_latency / s.total_requests) : 0.0;

    fout << "  \"" << name << "\": {\n";
    fout << "    \"total_requests\": " << s.total_requests << ",\n";
    fout << "    \"success_requests\": " << s.success_requests << ",\n";
    fout << "    \"failed_requests\": " << s.failed_requests << ",\n";
    fout << "    \"hot_cache_reads\": " << s.hot_cache_reads << ",\n";
    fout << "    \"rs_direct_reads\": " << s.rs_direct_reads << ",\n";
    fout << "    \"rs_reconstruct_reads\": " << s.rs_reconstruct_reads << ",\n";
    fout << "    \"total_bytes\": " << s.total_bytes << ",\n";
    fout << "    \"avg_latency\": " << std::fixed << std::setprecision(6) << avg_lat << "\n";
    fout << "  }";
    idx++;
    if (idx < static_cast<int>(g_stats.size()))
      fout << ",";
    fout << "\n";
  }
  fout << "}\n";
}