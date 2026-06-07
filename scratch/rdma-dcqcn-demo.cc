/*
 * rdma-dcqcn-demo.cc
 *
 * Self-contained RoCEv2 / RDMA congestion-control demo for the ns3-rdma fork.
 *
 * Unlike examples/tutorial/third.cc (which reads topology/flow/trace files), this
 * program builds a tiny dumbbell entirely in code so it can be run with no inputs:
 *
 *      host0 ===(QbbNetDevice link)=== switch ===(QbbNetDevice link)=== host1
 *
 * It exercises the RDMA-specific machinery of this fork:
 *   - QbbNetDevice lossless links with PFC (PauseTime),
 *   - DCQCN / QCN rate control (QcnEnabled, ClampTargetRate, RPTimer, RateAI/HAI),
 *   - the Broadcom switch model with ECN marking thresholds (kmin/kmax/pmax).
 *
 * A single UDP flow (priority group 3) is sent host0 -> host1 through the switch;
 * the program prints how many packets the receiver got.
 *
 * Run:  ./waf --run rdma-dcqcn-demo
 *       ./waf --run "rdma-dcqcn-demo --qcn=false"   # compare with QCN off
 */

#include "ns3/core-module.h"
#include "ns3/network-module.h"
#include "ns3/internet-module.h"
#include "ns3/applications-module.h"
#include "ns3/point-to-point-module.h"
#include "ns3/qbb-helper.h"
#include "ns3/rdma-node-helper.h"
#include "ns3/broadcom-node.h"

using namespace ns3;

NS_LOG_COMPONENT_DEFINE ("RdmaDcqcnDemo");

int
main (int argc, char *argv[])
{
  // ---- tunables -----------------------------------------------------------
  bool        enableQcn   = true;     // DCQCN/QCN rate control on the NICs
  bool        dynamicTh   = true;     // dynamic PFC threshold on the switch
  uint32_t    pauseTime   = 5;        // PFC pause quanta (us-ish)
  double      rpTimer     = 1.5;      // DCQCN rate-increase timer
  std::string lineRate    = "10Gbps"; // per-link rate
  std::string linkDelay   = "1us";
  uint32_t    kmin        = 20;       // ECN marking: low threshold  (x1030 bytes)
  uint32_t    kmax        = 60;       // ECN marking: high threshold (x1030 bytes)
  double      pmax        = 0.1;      // ECN marking: max marking probability
  uint32_t    packetSize  = 1000;
  uint32_t    maxPackets  = 20000;

  CommandLine cmd;
  cmd.AddValue ("qcn",        "Enable DCQCN/QCN rate control", enableQcn);
  cmd.AddValue ("dynamicTh",  "Dynamic PFC threshold on switch", dynamicTh);
  cmd.AddValue ("lineRate",   "Per-link data rate", lineRate);
  cmd.AddValue ("maxPackets", "Number of packets to send", maxPackets);
  cmd.Parse (argc, argv);

  // ---- DCQCN / QbbNetDevice defaults (subset of third.cc) -----------------
  Config::SetDefault ("ns3::QbbNetDevice::PauseTime",        UintegerValue (pauseTime));
  Config::SetDefault ("ns3::QbbNetDevice::QcnEnabled",       BooleanValue (enableQcn));
  Config::SetDefault ("ns3::QbbNetDevice::DynamicThreshold", BooleanValue (dynamicTh));
  Config::SetDefault ("ns3::QbbNetDevice::ClampTargetRate",  BooleanValue (true));
  Config::SetDefault ("ns3::QbbNetDevice::RPTimer",          DoubleValue (rpTimer));
  Config::SetDefault ("ns3::QbbNetDevice::RateAI",           DataRateValue (DataRate ("50Mb/s")));
  Config::SetDefault ("ns3::QbbNetDevice::RateHAI",          DataRateValue (DataRate ("100Mb/s")));
  // NOTE: this fork's qbb L2 go-back-N reliability path (L2AckInterval/L2ChunkSize)
  // is left at its defaults, matching examples/tutorial/third.cc. The receiver still
  // emits a harmless "shouldn't receive ack" note on stdout for the disabled-ack path;
  // it does not affect delivery and is intentionally not worked around here.

  // ---- topology -----------------------------------------------------------
  NodeContainer nodes;
  nodes.Create (3);                       // 0 = host0, 1 = switch, 2 = host1
  Ptr<Node> host0  = nodes.Get (0);
  Ptr<Node> swNode = nodes.Get (1);
  Ptr<Node> host1  = nodes.Get (2);

  InternetStackHelper internet;
  internet.Install (nodes);

  // Mark the middle node as a Broadcom switch and set its ECN marking range.
RdmaNodeHelper::InstallSwitch (  swNode, dynamicTh);
  swNode->GetObject<BroadcomNode>()->SetMarkingThreshold (kmin, kmax, pmax);

  QbbHelper qbb;
  qbb.SetDeviceAttribute ("DataRate", StringValue (lineRate));
  qbb.SetChannelAttribute ("Delay", StringValue (linkDelay));

  NetDeviceContainer d0 = qbb.Install (host0, swNode);   // host0 <-> switch
  NetDeviceContainer d1 = qbb.Install (swNode, host1);   // switch <-> host1

  Ipv4AddressHelper ipv4;
  ipv4.SetBase ("10.1.1.0", "255.255.255.0");
  ipv4.Assign (d0);
  ipv4.SetBase ("10.1.2.0", "255.255.255.0");
  Ipv4InterfaceContainer if1 = ipv4.Assign (d1);

  Ipv4GlobalRoutingHelper::PopulateRoutingTables ();

  // ---- one RDMA UDP flow: host0 -> host1, priority group 3 ----------------
  uint16_t port = 5000;
  Ipv4Address dstAddr = host1->GetObject<Ipv4> ()->GetAddress (1, 0).GetLocal ();

  UdpServerHelper server (port);
  ApplicationContainer serverApp = server.Install (host1);
  serverApp.Start (Seconds (0.0));
  serverApp.Stop (Seconds (2.0));

  UdpClientHelper client (dstAddr, port);
  client.SetAttribute ("MaxPackets", UintegerValue (maxPackets));
  client.SetAttribute ("Interval", TimeValue (Seconds (0.0000005)));
  client.SetAttribute ("PacketSize", UintegerValue (packetSize));
  ApplicationContainer clientApp = client.Install (host0);
  clientApp.Start (Seconds (0.1));
  clientApp.Stop (Seconds (2.0));

  Simulator::Stop (Seconds (2.5));
  Simulator::Run ();

  uint64_t received = DynamicCast<UdpServer> (serverApp.Get (0))->GetReceived ();
  std::cout << "\n==== RDMA DCQCN demo ====\n"
            << "  QCN (DCQCN) ......... " << (enableQcn ? "enabled" : "disabled") << "\n"
            << "  link rate ........... " << lineRate << "\n"
            << "  ECN kmin/kmax/pmax .. " << kmin << "/" << kmax << "/" << pmax << "\n"
            << "  packets sent ........ " << maxPackets << "\n"
            << "  packets received .... " << received << "\n"
            << "=========================\n";

  Simulator::Destroy ();
  return 0;
}
