#pragma once

#include <vector>

struct FailurePlan {
  double fail_at = 0.0;
  std::vector<int> fail_nodes;
};

void failure_manager_actor(FailurePlan plan);