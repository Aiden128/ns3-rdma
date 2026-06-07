/*
 * rdma-fct.cc
 *
 * RDMA flow-completion-time (FCT) / throughput measurement for the ns3-rdma fork.
 *
 * FCT is THE metric for RDMA congestion control: how long each flow takes from
 * its first transmit to its last delivered packet. This program builds an incast
 * (N senders -> 1 receiver through a Broadcom switch, all QbbNetDevice links,
 * DCQCN/PFC enabled) entirely in code, attaches an ns-3 FlowMonitor, and reports
 * per-flow FCT, throughput, mean delay and loss -- no external topology files.
 *
 * Run:  ./waf --run rdma-fct
 *       ./waf --run "rdma-fct --senders=8 --qcn=false"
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

NS_LOG_COMPONENT_DEFINE ("RdmaFct");

int
main (int argc, char *argv[])
{
  uint32_t    senders     = 4;
  bool        enableQcn   = true;
  bool        dynamicTh   = true;
  std::string lineRate    = "10Gbps";
  std::string linkDelay   = "2us";
  uint32_t    pktsPerFlow = 5000;
  uint32_t    packetSize  = 1000;
  uint32_t    kmin = 20, kmax = 60;
  double      pmax = 0.1;

  CommandLine cmd;
  cmd.AddValue ("senders",     "Number of incast senders", senders);
  cmd.AddValue ("qcn",         "Enable DCQCN/QCN rate control", enableQcn);
  cmd.AddValue ("lineRate",    "Per-link data rate", lineRate);
  cmd.AddValue ("pktsPerFlow", "Packets sent per flow", pktsPerFlow);
  cmd.Parse (argc, argv);

  NS_ABORT_MSG_IF (senders < 1 || senders > 32, "senders must be 1..32");

  Config::SetDefault ("ns3::QbbNetDevice::PauseTime",        UintegerValue (5));
  Config::SetDefault ("ns3::QbbNetDevice::QcnEnabled",       BooleanValue (enableQcn));
  Config::SetDefault ("ns3::QbbNetDevice::DynamicThreshold", BooleanValue (dynamicTh));
  Config::SetDefault ("ns3::QbbNetDevice::ClampTargetRate",  BooleanValue (true));
  Config::SetDefault ("ns3::QbbNetDevice::RPTimer",          DoubleValue (1.5));
  Config::SetDefault ("ns3::QbbNetDevice::RateAI",           DataRateValue (DataRate ("50Mb/s")));
  Config::SetDefault ("ns3::QbbNetDevice::RateHAI",          DataRateValue (DataRate ("100Mb/s")));

  // ---- topology: N senders + receiver + switch ----------------------------
  NodeContainer hosts;
  hosts.Create (senders + 1);
  Ptr<Node> receiver = hosts.Get (senders);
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
        {
          receiverAddr = ifc.GetAddress (0);
        }
    }
  Ipv4GlobalRoutingHelper::PopulateRoutingTables ();

  const uint16_t basePort = 5000;
  for (uint32_t i = 0; i < senders; i++)
    {
      uint16_t port = basePort + i;
      UdpServerHelper server (port);
      ApplicationContainer sApp = server.Install (receiver);
      sApp.Start (Seconds (0.0));
      sApp.Stop (Seconds (3.0));

      UdpClientHelper client (receiverAddr, port);
      client.SetAttribute ("MaxPackets", UintegerValue (pktsPerFlow));
      client.SetAttribute ("Interval", TimeValue (Seconds (0.0000005)));
      client.SetAttribute ("PacketSize", UintegerValue (packetSize));
      ApplicationContainer cApp = client.Install (hosts.Get (i));
      cApp.Start (Seconds (0.1));
      cApp.Stop (Seconds (3.0));
    }

  // ---- attach FlowMonitor -------------------------------------------------
  FlowMonitorHelper flowmon;
  Ptr<FlowMonitor> monitor = flowmon.InstallAll ();

  Simulator::Stop (Seconds (3.5));
  Simulator::Run ();

  // ---- per-flow FCT / throughput report -----------------------------------
  monitor->CheckForLostPackets ();
  Ptr<Ipv4FlowClassifier> classifier =
    DynamicCast<Ipv4FlowClassifier> (flowmon.GetClassifier ());
  std::map<FlowId, FlowMonitor::FlowStats> stats = monitor->GetFlowStats ();

  std::cout << "\n==== RDMA FCT (" << senders << " senders -> 1 receiver) ====\n"
            << "  QCN (DCQCN) ......... " << (enableQcn ? "enabled" : "disabled")
            << ",  link rate " << lineRate << "\n";
  std::cout << std::left
            << "  " << std::setw (26) << "flow (sender -> rx :dport)"
            << std::setw (8)  << "tx"
            << std::setw (8)  << "rx"
            << std::setw (12) << "FCT(ms)"
            << std::setw (14) << "thrpt(Mbps)"
            << std::setw (12) << "delay(us)" << "\n";

  double maxFct = 0.0;
  for (std::map<FlowId, FlowMonitor::FlowStats>::const_iterator it = stats.begin ();
       it != stats.end (); ++it)
    {
      Ipv4FlowClassifier::FiveTuple t = classifier->FindFlow (it->first);
      const FlowMonitor::FlowStats &s = it->second;
      double fctMs = (s.timeLastRxPacket - s.timeFirstTxPacket).GetSeconds () * 1000.0;
      double durS  = (s.timeLastRxPacket - s.timeFirstTxPacket).GetSeconds ();
      double thrptMbps = durS > 0 ? s.rxBytes * 8.0 / durS / 1e6 : 0.0;
      double meanDelayUs = s.rxPackets > 0
                           ? s.delaySum.GetSeconds () / s.rxPackets * 1e6 : 0.0;
      if (fctMs > maxFct) maxFct = fctMs;

      // The destination port (5000+i) reliably identifies the incast sender;
      // FiveTuple addresses render oddly on this custom qbb/broadcom fabric.
      std::ostringstream tag;
      if (t.destinationPort >= basePort && t.destinationPort < basePort + senders)
        {
          tag << "sender " << (t.destinationPort - basePort) << " -> rx :" << t.destinationPort;
        }
      else
        {
          tag << t.sourceAddress << "->" << t.destinationAddress << ":" << t.destinationPort;
        }
      std::cout << "  " << std::left << std::setw (26) << tag.str ()
                << std::setw (8)  << s.txPackets
                << std::setw (8)  << s.rxPackets
                << std::setw (12) << std::fixed << std::setprecision (3) << fctMs
                << std::setw (14) << std::setprecision (2) << thrptMbps
                << std::setw (12) << std::setprecision (1) << meanDelayUs << "\n";
    }
  std::cout << "  ---------------------------------------------------------------\n"
            << "  slowest-flow FCT (incast tail) ... " << std::fixed
            << std::setprecision (3) << maxFct << " ms\n"
            << "================================================================\n";

  Simulator::Destroy ();
  return 0;
}
