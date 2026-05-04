#include "failure_manager.h"
#include "common.h"
#include "messages.h"

#include <simgrid/s4u.hpp>

XBT_LOG_EXTERNAL_DEFAULT_CATEGORY(agent_memory_ec);

namespace sg4 = simgrid::s4u;

void failure_manager_actor(FailurePlan plan)
{
  sg4::this_actor::sleep_for(plan.fail_at);

  for (int node_id : plan.fail_nodes) {
    auto* msg = new Message{};
    msg->type = MsgType::FAIL_NODE;
    msg->node_id = node_id;
    msg->src = "failure_manager";
    msg->dst = node_mailbox(node_id);

    auto* mbox = sg4::Mailbox::by_name(node_mailbox(node_id));
    mbox->put(msg, 1);

    XBT_INFO("Injected failure to node%d", node_id);
  }
}