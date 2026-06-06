// Minimal smoke test: confirm qbb/RDMA headers + libs compile and link.
#include "ns3/core-module.h"
#include "ns3/network-module.h"
#include "ns3/internet-module.h"
#include "ns3/qbb-helper.h"
#include "ns3/qbb-net-device.h"
#include "ns3/broadcom-node.h"
using namespace ns3;
int main (int argc, char *argv[])
{
  NodeContainer nodes;
  nodes.Create (2);
  QbbHelper qbb;
  Ptr<QbbNetDevice> dev = CreateObject<QbbNetDevice> ();
  std::cout << "RDMA smoke OK: QbbNetDevice TypeId = "
            << dev->GetInstanceTypeId ().GetName () << std::endl;
  Simulator::Stop (Seconds (0.001));
  Simulator::Run ();
  Simulator::Destroy ();
  return 0;
}
