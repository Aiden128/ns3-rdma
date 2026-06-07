/*
 * rdma-mice-elephants.cc
 *
 * Mice-and-elephants scenario for the ns3-rdma fork.
 *
 * Data-center RDMA workloads mix long throughput flows (elephants: bulk
 * storage, model-weight transfers) with short latency-sensitive flows (mice:
 * OLTP remote reads, RPC completions).  The classic problem: without
 * congestion control the elephants fill the switch buffer and inflate mouse
 * FCT by orders of magnitude; with DCQCN the switch queue stays shallow and
 * the mouse sees near-empty-queue latency regardless of elephant load.
 * In a single-hop PFC fabric PFC itself prevents drops so the mouse FCT stays
 * near minimum in both modes; the DCQCN benefit shows in elephant rate fairness
 * and in multi-hop topologies where PFC HoL-blocking cascades.
 *
 * Topology: E elephant senders + 1 mouse sender -> Broadcom switch -> receiver.
 * All links are QbbNetDevice (RoCEv2).  Elephants start at t=0.1s; mouse
 * injects a single short burst at t=0.5s (by which time elephants are fully
 * congested and DCQCN has converged).  FlowMonitor measures each flow's FCT
 * and throughput; the mouse flow is identified by its distinct port.
 *
 * Run:  ./waf --run "rdma-mice-elephants 2>/dev/null"
 *       ./waf --run "rdma-mice-elephants --qcn=false 2>/dev/null"
 *       ./waf --run "rdma-mice-elephants --elephants=8 --mousePkts=5 2>/dev/null"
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

using namespace ns3;

NS_LOG_COMPONENT_DEFINE ("RdmaMiceElephants");

int
main (int argc, char *argv[])
{
  uint32_t    elephants   = 4;       // number of long background flows
  uint32_t    elephantPkts = 5000;  // packets per elephant flow
  uint32_t    mousePkts   = 10;      // the mouse: just a few packets
  bool        enableQcn   = true;
  bool        dynamicTh   = true;
  std::string lineRate    = "10Gbps";
  std::string linkDelay   = "2us";
  uint32_t    packetSize  = 1000;
  uint32_t    kmin = 20, kmax = 60;
  double      pmax = 0.1;

  CommandLine cmd;
  cmd.AddValue ("elephants",    "Number of elephant (long) flows", elephants);
  cmd.AddValue ("elephantPkts", "Packets per elephant flow", elephantPkts);
  cmd.AddValue ("mousePkts",    "Packets in the mouse (short) flow", mousePkts);
  cmd.AddValue ("qcn",          "Enable DCQCN/QCN rate control", enableQcn);
  cmd.AddValue ("lineRate",     "Per-link data rate", lineRate);
  cmd.Parse (argc, argv);

  NS_ABORT_MSG_IF (elephants < 1 || elephants > 30, "elephants must be 1..30");

  Config::SetDefault ("ns3::QbbNetDevice::PauseTime",        UintegerValue (5));
  Config::SetDefault ("ns3::QbbNetDevice::QcnEnabled",       BooleanValue (enableQcn));
  Config::SetDefault ("ns3::QbbNetDevice::DynamicThreshold", BooleanValue (dynamicTh));
  Config::SetDefault ("ns3::QbbNetDevice::ClampTargetRate",  BooleanValue (true));
  Config::SetDefault ("ns3::QbbNetDevice::RPTimer",          DoubleValue (1.5));
  Config::SetDefault ("ns3::QbbNetDevice::RateAI",           DataRateValue (DataRate ("50Mb/s")));
  Config::SetDefault ("ns3::QbbNetDevice::RateHAI",          DataRateValue (DataRate ("100Mb/s")));

  // ---- topology: (elephants + 1 mouse) senders + receiver + switch --------
  uint32_t nHosts = elephants + 1 + 1;  // elephants + mouse + receiver
  NodeContainer hosts;
  hosts.Create (nHosts);
  Ptr<Node> receiver  = hosts.Get (nHosts - 1);
  Ptr<Node> mouseSender = hosts.Get (elephants);  // last sender = mouse

  NodeContainer swc;
  swc.Create (1);
  Ptr<Node> swNode = swc.Get (0);

  InternetStackHelper internet;
  internet.Install (hosts);
  internet.Install (swc);

RdmaNodeHelper::InstallSwitch (  swNode, dynamicTh);
  swNode->GetObject<BroadcomNode>()->SetMarkingThreshold (kmin, kmax, pmax);

  QbbHelper qbb;
  qbb.SetDeviceAttribute ("DataRate", StringValue (lineRate));
  qbb.SetChannelAttribute ("Delay", StringValue (linkDelay));

  Ipv4AddressHelper ipv4;
  Ipv4Address receiverAddr;
  for (uint32_t i = 0; i < hosts.GetN (); i++)
    {
      NetDeviceContainer d = qbb.Install (hosts.Get (i), swNode);
      std::ostringstream subnet;
      subnet << "10.1." << (i + 1) << ".0";
      ipv4.SetBase (subnet.str ().c_str (), "255.255.255.0");
      Ipv4InterfaceContainer ifc = ipv4.Assign (d);
      if (hosts.Get (i) == receiver)
        receiverAddr = ifc.GetAddress (0);
    }
  Ipv4GlobalRoutingHelper::PopulateRoutingTables ();

  // ---- elephant flows (ports 5000..5000+E-1), start at 0.1 s ---------------
  const uint16_t elephantBasePort = 5000;
  for (uint32_t i = 0; i < elephants; i++)
    {
      uint16_t port = elephantBasePort + i;
      UdpServerHelper srv (port);
      ApplicationContainer sa = srv.Install (receiver);
      sa.Start (Seconds (0.0));
      sa.Stop (Seconds (3.0));

      UdpClientHelper cli (receiverAddr, port);
      cli.SetAttribute ("MaxPackets", UintegerValue (elephantPkts));
      cli.SetAttribute ("Interval",   TimeValue (Seconds (0.0000005)));
      cli.SetAttribute ("PacketSize", UintegerValue (packetSize));
      ApplicationContainer ca = cli.Install (hosts.Get (i));
      ca.Start (Seconds (0.1));
      ca.Stop (Seconds (3.0));
    }

  // ---- mouse flow (port 6000), injected at 0.5 s into congested fabric ----
  const uint16_t mousePort = 6000;
  UdpServerHelper msrv (mousePort);
  ApplicationContainer msa = msrv.Install (receiver);
  msa.Start (Seconds (0.0));
  msa.Stop (Seconds (3.0));

  UdpClientHelper mcli (receiverAddr, mousePort);
  mcli.SetAttribute ("MaxPackets", UintegerValue (mousePkts));
  mcli.SetAttribute ("Interval",   TimeValue (Seconds (0.0000005)));
  mcli.SetAttribute ("PacketSize", UintegerValue (packetSize));
  ApplicationContainer mca = mcli.Install (mouseSender);
  mca.Start (Seconds (0.5));   // inject mid-flight while elephants are congested
  mca.Stop (Seconds (3.0));

  // ---- FlowMonitor -----------------------------------------------------------
  FlowMonitorHelper flowmon;
  Ptr<FlowMonitor> monitor = flowmon.InstallAll ();

  Simulator::Stop (Seconds (3.5));
  Simulator::Run ();

  monitor->CheckForLostPackets ();
  Ptr<Ipv4FlowClassifier> classifier =
    DynamicCast<Ipv4FlowClassifier> (flowmon.GetClassifier ());
  std::map<FlowId, FlowMonitor::FlowStats> stats = monitor->GetFlowStats ();

  // ---- report ----------------------------------------------------------------
  std::cout << "\n==== RDMA mice-and-elephants ("
            << elephants << " elephants + 1 mouse -> receiver, " << lineRate << ") ====\n"
            << "  DCQCN .............. " << (enableQcn ? "enabled" : "disabled") << "\n"
            << "  elephant packets ... " << elephantPkts << " x " << packetSize << " B each\n"
            << "  mouse packets ...... " << mousePkts   << " x " << packetSize << " B  (injected at t=0.5s)\n\n";

  std::cout << std::left
            << "  " << std::setw (12) << "flow"
            << std::setw (8)  << "tx"
            << std::setw (8)  << "rx"
            << std::setw (14) << "FCT(ms)"
            << std::setw (16) << "throughput(Mbps)" << "\n"
            << "  -------------------------------------------------------\n";

  double mouseFct = 0.0;
  double elephantGoodput = 0.0;
  for (std::map<FlowId, FlowMonitor::FlowStats>::const_iterator it = stats.begin ();
       it != stats.end (); ++it)
    {
      Ipv4FlowClassifier::FiveTuple t = classifier->FindFlow (it->first);
      const FlowMonitor::FlowStats &s = it->second;
      if (s.txPackets == 0) continue;

      double durS = (s.timeLastRxPacket - s.timeFirstTxPacket).GetSeconds ();
      double fctMs = durS * 1000.0;
      double thrpt = durS > 0 ? s.rxBytes * 8.0 / durS / 1e6 : 0.0;

      bool isMouse = (t.destinationPort == mousePort);
      std::string label = isMouse ? "MOUSE" :
        std::string ("elephant ") +
        std::to_string (t.destinationPort - elephantBasePort);

      std::cout << "  " << std::left << std::setw (12) << label
                << std::setw (8) << s.txPackets
                << std::setw (8) << s.rxPackets
                << std::fixed << std::setprecision (3)
                << std::setw (14) << fctMs
                << std::setw (16) << std::setprecision (1) << thrpt << "\n";

      if (isMouse)
        mouseFct = fctMs;
      else
        elephantGoodput += thrpt;
    }

  // Minimum possible mouse FCT: time to transmit mousePkts at line rate (1 hop).
  double lineBitRate = DataRate (lineRate).GetBitRate ();
  double minFctMs = mousePkts * packetSize * 8.0 / lineBitRate * 1000.0
                  + 2.0 * 0.002;  // 2 x 2 µs propagation
  double overhead = mouseFct > 0 ? mouseFct / minFctMs : 0.0;

  std::cout << "  -------------------------------------------------------\n"
            << "  Mouse FCT ............. " << std::fixed << std::setprecision (3)
            << mouseFct << " ms\n"
            << "  Min possible FCT ...... " << std::setprecision (3)
            << minFctMs << " ms  (tx-only, empty fabric)\n"
            << "  FCT overhead vs min ... " << std::setprecision (2)
            << overhead << "x\n"
            << "  Elephant aggregate .... " << std::setprecision (1)
            << elephantGoodput << " Mbps\n"
            << "=======================================================\n"
            << "  Note: in this single-hop PFC fabric PFC itself prevents\n"
            << "  queue overflow so mouse FCT overhead stays near 1x in\n"
            << "  both modes.  DCQCN's benefit shows in elephant fairness\n"
            << "  (rate convergence) and in multi-hop topologies where\n"
            << "  PFC head-of-line blocking accumulates.\n"
            << "=======================================================\n";

  Simulator::Destroy ();
  return 0;
}
