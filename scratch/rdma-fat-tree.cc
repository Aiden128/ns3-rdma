/*
 * rdma-fat-tree.cc
 *
 * 2-leaf / 1-spine leaf-spine RDMA scenario for the ns3-rdma fork.
 *
 * Topology (all QbbNetDevice / RoCEv2 links, 10 Gbps):
 *
 *   h0 ─┐             ┌─ h4
 *   h1 ─┤─ leaf0 ─────┤─ h5
 *   h2 ─┤    └─ spine ─┘ ├─ h6
 *   h3 ─┘    ┌─────────┘ └─ h7
 *            leaf1
 *
 * Four simultaneous cross-rack flows: h0→h4, h1→h5, h2→h6, h3→h7.
 * Each leaf has 4 × 10 Gbps host downlinks but only 1 × 10 Gbps spine
 * uplink → 4:1 oversubscription; fair share = 2.5 Gbps/flow.
 *
 * Demonstrates: multi-hop RoCEv2 (3 hops: host→leaf→spine→leaf→host),
 * PFC propagation across two switch hops, DCQCN rate regulation under
 * uplink congestion, and leaf switch buffer dynamics.
 *
 * Run:  ./waf --run "rdma-fat-tree 2>/dev/null"
 *       ./waf --run "rdma-fat-tree --qcn=false 2>/dev/null"
 */

#include "ns3/core-module.h"
#include "ns3/network-module.h"
#include "ns3/internet-module.h"
#include "ns3/applications-module.h"
#include "ns3/point-to-point-module.h"
#include "ns3/flow-monitor-module.h"
#include "ns3/qbb-helper.h"
#include "ns3/rdma-node-helper.h"
#include "ns3/broadcom-node.h"

#include <iomanip>
#include <sstream>

using namespace ns3;

NS_LOG_COMPONENT_DEFINE ("RdmaFatTree");

// Buffer sampling state for each leaf switch
static uint32_t g_peak[2]  = {0, 0};
static double   g_accum[2] = {0.0, 0.0};
static uint64_t g_count[2] = {0, 0};

static void
SampleBuffer (Ptr<Node> sw, uint32_t idx)
{
  uint32_t b = sw->GetObject<BroadcomNode>()->GetUsedBufferTotal ();
  if (b > g_peak[idx])  g_peak[idx] = b;
  g_accum[idx] += b;
  g_count[idx]++;
  Simulator::Schedule (MicroSeconds (200), &SampleBuffer, sw, idx);
}

int
main (int argc, char *argv[])
{
  bool        enableQcn   = true;
  bool        dynamicTh   = true;
  std::string lineRate    = "10Gbps";
  std::string linkDelay   = "2us";
  uint32_t    pktsPerFlow = 5000;
  uint32_t    packetSize  = 1000;
  uint32_t    kmin = 20, kmax = 60;
  double      pmax = 0.1;

  CommandLine cmd;
  cmd.AddValue ("qcn",         "Enable DCQCN/QCN rate control", enableQcn);
  cmd.AddValue ("lineRate",    "Per-link data rate",            lineRate);
  cmd.AddValue ("pktsPerFlow", "Packets per cross-rack flow",   pktsPerFlow);
  cmd.Parse (argc, argv);

  Config::SetDefault ("ns3::QbbNetDevice::PauseTime",        UintegerValue (5));
  Config::SetDefault ("ns3::QbbNetDevice::QcnEnabled",       BooleanValue (enableQcn));
  Config::SetDefault ("ns3::QbbNetDevice::DynamicThreshold", BooleanValue (dynamicTh));
  Config::SetDefault ("ns3::QbbNetDevice::ClampTargetRate",  BooleanValue (true));
  Config::SetDefault ("ns3::QbbNetDevice::RPTimer",          DoubleValue (1.5));
  Config::SetDefault ("ns3::QbbNetDevice::RateAI",           DataRateValue (DataRate ("50Mb/s")));
  Config::SetDefault ("ns3::QbbNetDevice::RateHAI",          DataRateValue (DataRate ("100Mb/s")));

  // ---- nodes ----------------------------------------------------------------
  // hosts 0-3 attach to leaf0; hosts 4-7 attach to leaf1
  NodeContainer hosts;
  hosts.Create (8);

  NodeContainer swcs;
  swcs.Create (3);   // index: 0=leaf0, 1=leaf1, 2=spine
  Ptr<Node> leaf0 = swcs.Get (0);
  Ptr<Node> leaf1 = swcs.Get (1);
  Ptr<Node> spine = swcs.Get (2);

  InternetStackHelper internet;
  internet.Install (hosts);
  internet.Install (swcs);

  for (uint32_t i = 0; i < swcs.GetN (); i++)
    {
RdmaNodeHelper::InstallSwitch (      swcs.Get (i), dynamicTh);
      swcs.Get (i)->GetObject<BroadcomNode>()->SetMarkingThreshold (kmin, kmax, pmax);
    }

  QbbHelper qbb;
  qbb.SetDeviceAttribute  ("DataRate", StringValue (lineRate));
  qbb.SetChannelAttribute ("Delay",    StringValue (linkDelay));

  Ipv4AddressHelper ipv4;
  Ipv4Address hostAddr[8];

  // host-leaf downlinks
  for (uint32_t i = 0; i < 4; i++)
    {
      NetDeviceContainer d = qbb.Install (hosts.Get (i), leaf0);
      std::ostringstream sub;
      sub << "10.1." << (i + 1) << ".0";
      ipv4.SetBase (sub.str ().c_str (), "255.255.255.0");
      hostAddr[i] = ipv4.Assign (d).GetAddress (0);
    }
  for (uint32_t i = 0; i < 4; i++)
    {
      NetDeviceContainer d = qbb.Install (hosts.Get (4 + i), leaf1);
      std::ostringstream sub;
      sub << "10.2." << (i + 1) << ".0";
      ipv4.SetBase (sub.str ().c_str (), "255.255.255.0");
      hostAddr[4 + i] = ipv4.Assign (d).GetAddress (0);
    }

  // leaf-spine uplinks
  { NetDeviceContainer d = qbb.Install (leaf0, spine); ipv4.SetBase ("10.3.1.0", "255.255.255.0"); ipv4.Assign (d); }
  { NetDeviceContainer d = qbb.Install (leaf1, spine); ipv4.SetBase ("10.4.1.0", "255.255.255.0"); ipv4.Assign (d); }

  Ipv4GlobalRoutingHelper::PopulateRoutingTables ();

  // ---- applications: 4 simultaneous cross-rack flows -----------------------
  const uint16_t basePort = 5000;
  for (uint32_t i = 0; i < 4; i++)
    {
      uint16_t port = basePort + i;

      UdpServerHelper server (port);
      ApplicationContainer sa = server.Install (hosts.Get (4 + i));
      sa.Start (Seconds (0.0));
      sa.Stop  (Seconds (3.0));

      UdpClientHelper client (hostAddr[4 + i], port);
      client.SetAttribute ("MaxPackets", UintegerValue (pktsPerFlow));
      client.SetAttribute ("Interval",   TimeValue (Seconds (0.0000005)));
      client.SetAttribute ("PacketSize", UintegerValue (packetSize));
      ApplicationContainer ca = client.Install (hosts.Get (i));
      ca.Start (Seconds (0.1));
      ca.Stop  (Seconds (3.0));
    }

  // ---- FlowMonitor ----------------------------------------------------------
  FlowMonitorHelper flowmon;
  Ptr<FlowMonitor> monitor = flowmon.InstallAll ();

  // ---- buffer sampling: leaf0 (uplink congestion) and spine (transit) ------
  Simulator::Schedule (MicroSeconds (100200), &SampleBuffer, leaf0, 0);
  Simulator::Schedule (MicroSeconds (100200), &SampleBuffer, spine, 1);

  Simulator::Stop (Seconds (3.5));
  Simulator::Run ();

  // ---- report ---------------------------------------------------------------
  monitor->CheckForLostPackets ();
  Ptr<Ipv4FlowClassifier> classifier =
    DynamicCast<Ipv4FlowClassifier> (flowmon.GetClassifier ());
  std::map<FlowId, FlowMonitor::FlowStats> stats = monitor->GetFlowStats ();

  uint64_t lineRateBps  = DataRate (lineRate).GetBitRate ();
  double   uplinkMbps   = lineRateBps / 1e6;   // 1 uplink per leaf
  double   fairShare    = uplinkMbps / 4.0;    // 4 flows share the single uplink

  std::cout << "\n==== RDMA leaf-spine (2 leaves, 1 spine, 4 cross-rack flows) ====\n"
            << "  DCQCN ......... " << (enableQcn ? "ON" : "OFF")
            << "   link " << lineRate << "\n"
            << "  Uplink capacity ............. "
            << std::fixed << std::setprecision (0)
            << uplinkMbps << " Mbps (1 x " << lineRate << " per leaf)\n"
            << "  Fair share / flow ........... " << fairShare << " Mbps\n\n";

  std::cout << std::left
            << "  " << std::setw (20) << "flow"
            << std::setw (8)  << "tx"
            << std::setw (8)  << "rx"
            << std::setw (12) << "FCT(ms)"
            << std::setw (14) << "thrpt(Mbps)"
            << std::setw (12) << "delay(us)" << "\n";
  std::cout << "  " << std::string (74, '-') << "\n";

  double totalThrpt = 0.0, maxFct = 0.0;
  for (std::map<FlowId, FlowMonitor::FlowStats>::const_iterator it = stats.begin ();
       it != stats.end (); ++it)
    {
      Ipv4FlowClassifier::FiveTuple t = classifier->FindFlow (it->first);
      const FlowMonitor::FlowStats &s  = it->second;
      double fctMs = (s.timeLastRxPacket - s.timeFirstTxPacket).GetSeconds () * 1000.0;
      double durS  = (s.timeLastRxPacket - s.timeFirstTxPacket).GetSeconds ();
      double thrpt = durS > 0 ? s.rxBytes * 8.0 / durS / 1e6 : 0.0;
      double delay = s.rxPackets > 0
                     ? s.delaySum.GetSeconds () / s.rxPackets * 1e6 : 0.0;
      if (fctMs > maxFct)  maxFct  = fctMs;
      totalThrpt += thrpt;

      std::ostringstream tag;
      if (t.destinationPort >= basePort && t.destinationPort < basePort + 4)
        {
          uint32_t fi = t.destinationPort - basePort;
          tag << "h" << fi << " -> h" << (4 + fi) << " :" << t.destinationPort;
        }
      else
        {
          tag << t.sourceAddress << "->" << t.destinationAddress;
        }

      std::cout << "  " << std::left << std::setw (20) << tag.str ()
                << std::setw (8)  << s.txPackets
                << std::setw (8)  << s.rxPackets
                << std::setw (12) << std::fixed << std::setprecision (3) << fctMs
                << std::setw (14) << std::setprecision (1) << thrpt
                << std::setw (12) << std::setprecision (1) << delay << "\n";
    }

  auto bufKB = [](uint32_t bytes) { return bytes / 1024.0; };
  double avgLeaf0 = g_count[0] ? g_accum[0] / g_count[0] : 0.0;
  double avgLeaf1 = g_count[1] ? g_accum[1] / g_count[1] : 0.0;

  std::cout << "  " << std::string (74, '-') << "\n"
            << "  Aggregate throughput ............ "
            << std::fixed << std::setprecision (1) << totalThrpt << " Mbps\n"
            << "  Worst-case flow FCT ............. "
            << std::setprecision (3) << maxFct << " ms\n"
            << "  Leaf0 buffer  peak/avg .......... "
            << std::setprecision (1) << bufKB (g_peak[0]) << " KB / "
            << bufKB (avgLeaf0) << " KB\n"
            << "  Spine buffer  peak/avg .......... "
            << std::setprecision (1) << bufKB (g_peak[1]) << " KB / "
            << bufKB (avgLeaf1) << " KB\n"
            << "=================================================================\n";

  Simulator::Destroy ();
  return 0;
}
