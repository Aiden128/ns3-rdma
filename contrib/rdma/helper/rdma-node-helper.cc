/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
#include "rdma-node-helper.h"
#include "ns3/broadcom-node.h"
#include "ns3/log.h"

NS_LOG_COMPONENT_DEFINE ("RdmaNodeHelper");

namespace ns3 {

void
RdmaNodeHelper::InstallSwitch (Ptr<Node> node, bool dynamicTh)
{
  NS_LOG_FUNCTION (node << dynamicTh);
  Ptr<BroadcomNode> bc = CreateObject<BroadcomNode> ();
  if (dynamicTh)
    {
      bc->SetDynamicThreshold ();
    }
  node->AggregateObject (bc);
}

void
RdmaNodeHelper::InstallSwitch (NodeContainer nodes, bool dynamicTh)
{
  for (uint32_t i = 0; i < nodes.GetN (); ++i)
    {
      InstallSwitch (nodes.Get (i), dynamicTh);
    }
}

} // namespace ns3
