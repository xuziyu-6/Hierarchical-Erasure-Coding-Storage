#pragma once

#include <string>

void init_stats();
void record_read(const std::string& stage,
                 const std::string& path,
                 long bytes,
                 double latency,
                 bool ok);
void dump_stats_to_stdout();
void dump_stats_to_json(const std::string& path);