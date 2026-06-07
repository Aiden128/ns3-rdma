/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
/*
 * RdmaNodeHelper: replaces the invasive Node::SetNodeType(1, dynamicTh)
 * patch from ns-3.17. Aggregates BroadcomNode onto switch nodes via
 * node->AggregateObject() instead of patching core Node.
 *
 * Usage (scratch scenarios):
 *   RdmaNodeHelper::InstallSwitch(swNode, dynamicTh);
 *
 * QbbNetDevice::GetNodeType() already checks for aggregated BroadcomNode.
 */
#ifndef RDMA_NODE_HELPER_H
#define RDMA_NODE_HELPER_H

#include "ns3/node.h"
#include "ns3/node-container.h"
#include "ns3/broadcom-node.h"

namespace ns3 {

class RdmaNodeHelper
{
public:
  // Aggregate a BroadcomNode onto a single switch node.
  static void InstallSwitch (Ptr<Node> node, bool dynamicTh = false);

  // Aggregate BroadcomNode onto every node in a container.
  static void InstallSwitch (NodeContainer nodes, bool dynamicTh = false);
};

} // namespace ns3

#endif /* RDMA_NODE_HELPER_H */
