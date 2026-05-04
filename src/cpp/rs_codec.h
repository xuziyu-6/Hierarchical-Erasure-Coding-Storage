#pragma once

#include <vector>

namespace rs {

void init_tables();

std::vector<std::vector<unsigned char>> recover_data_shards(
    const std::vector<int>& available_rows,
    const std::vector<std::vector<unsigned char>>& available_shards,
    int k,
    int m);

}