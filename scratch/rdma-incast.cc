/*
 * rdma-incast.cc
 *
 * RDMA incast stress test for the ns3-rdma fork.
 *
 * Incast is the canonical scenario RDMA congestion control (DCQCN + PFC) is
 * designed to survive: many senders burst to a single receiver at once, so the
 * switch -> receiver link becomes a lossless bottleneck. This program builds a
 * star entirely in code (no external topology files):
 *
 *        sender0 \
 *        sender1  \                      (QbbNetDevice links)
 *           ...    >====== switch ========== receiver
 *        senderN-1/
 *
 * Each sender drives one UDP flow (distinct priority group) to the receiver.
 * On a lossless RoCEv2 fabric every flow should still be fully delivered; the
 * program reports per-flow delivery and aggregate goodput.
 *
 * Run:  ./waf --run rdma-incast
 *       ./waf --run "rdma-incast --senders=8 --qcn=false"
 */

#include "ns3/core-module.h"
#include "ns3/network-module.h"
#include "ns3/internet-module.h"
#include "ns3/applications-module.h"
#include "ns3/point-to-point-module.h"
#include "ns3/qbb-helper.h"
#include "ns3/rdma-node-helper.h"
#include "ns3/broadcom-node.h"

#include <vector>
#include <iomanip>

using namespace ns3;

NS_LOG_COMPONENT_DEFINE ("RdmaIncast");

int
main (int argc, char *argv[])
{
  // ---- tunables -----------------------------------------------------------
  uint32_t    senders     = 4;        // number of incast senders
  bool        enableQcn   = true;     // DCQCN/QCN rate control
  bool        dynamicTh   = true;     // dynamic PFC threshold on switch
  std::string lineRate    = "10Gbps";
  std::string linkDelay   = "2us";
  uint32_t    pauseTime   = 5;
  uint32_t    kmin        = 20;       // ECN marking thresholds (x1030 bytes)
  uint32_t    kmax        = 60;
  double      pmax        = 0.1;
  uint32_t    packetSize  = 1000;
  uint32_t    pktsPerFlow = 5000;     // packets each sender bursts

  CommandLine cmd;
  cmd.AddValue ("senders",     "Number of incast senders", senders);
  cmd.AddValue ("qcn",         "Enable DCQCN/QCN rate control", enableQcn);
  cmd.AddValue ("dynamicTh",   "Dynamic PFC threshold on switch", dynamicTh);
  cmd.AddValue ("lineRate",    "Per-link data rate", lineRate);
  cmd.AddValue ("pktsPerFlow", "Packets sent per flow", pktsPerFlow);
  cmd.Parse (argc, argv);

  NS_ABORT_MSG_IF (senders < 1 || senders > 32, "senders must be 1..32");

  // ---- DCQCN / QbbNetDevice defaults (subset of third.cc) -----------------
  Config::SetDefault ("ns3::QbbNetDevice::PauseTime",        UintegerValue (pauseTime));
  Config::SetDefault ("ns3::QbbNetDevice::QcnEnabled",       BooleanValue (enableQcn));
  Config::SetDefault ("ns3::QbbNetDevice::DynamicThreshold", BooleanValue (dynamicTh));
  Config::SetDefault ("ns3::QbbNetDevice::ClampTargetRate",  BooleanValue (true));
  Config::SetDefault ("ns3::QbbNetDevice::RPTimer",          DoubleValue (1.5));
  Config::SetDefault ("ns3::QbbNetDevice::RateAI",           DataRateValue (DataRate ("50Mb/s")));
  Config::SetDefault ("ns3::QbbNetDevice::RateHAI",          DataRateValue (DataRate ("100Mb/s")));
  // qbb L2 go-back-N knobs left at defaults (see rdma-dcqcn-demo.cc note).

  // ---- topology: senders + switch + receiver ------------------------------
  NodeContainer hosts;
  hosts.Create (senders + 1);            // [0..senders-1] = senders, [senders] = receiver
  Ptr<Node> receiver = hosts.Get (senders);

  NodeContainer swc;
  swc.Create (1);
  Ptr<Node> swNode = swc.Get (0);

  InternetStackHelper internet;
  internet.Install (hosts);
  internet.Install (swc);

RdmaNodeHelper::InstallSwitch (  swNode, dynamicTh);                          // Broadcom switch
  swNode->GetObject<BroadcomNode>()->SetMarkingThreshold (kmin, kmax, pmax);  // ECN marking

  QbbHelper qbb;
  qbb.SetDeviceAttribute ("DataRate", StringValue (lineRate));
  qbb.SetChannelAttribute ("Delay", StringValue (linkDelay));

  Ipv4AddressHelper ipv4;
  Ipv4Address receiverAddr;
  // Connect every host (senders + receiver) to the switch on its own /24.
  for (uint32_t i = 0; i < hosts.GetN (); i++)
    {
      NetDeviceContainer d = qbb.Install (hosts.Get (i), swNode);
      std::ostringstream subnet;
      subnet << "10.1." << (i + 1) << ".0";
      ipv4.SetBase (subnet.str ().c_str (), "255.255.255.0");
      Ipv4InterfaceContainer ifc = ipv4.Assign (d);
      if (hosts.Get (i) == receiver)
        {
          receiverAddr = ifc.GetAddress (0); // host side of the receiver link
        }
    }

  Ipv4GlobalRoutingHelper::PopulateRoutingTables ();

  // ---- one UDP flow per sender, all targeting the receiver (incast) -------
  std::vector<Ptr<UdpServer> > servers;
  const uint16_t basePort = 5000;
  for (uint32_t i = 0; i < senders; i++)
    {
      uint16_t port = basePort + i;

      UdpServerHelper server (port);
      ApplicationContainer sApp = server.Install (receiver);
      sApp.Start (Seconds (0.0));
      sApp.Stop (Seconds (3.0));
      servers.push_back (DynamicCast<UdpServer> (sApp.Get (0)));

      UdpClientHelper client (receiverAddr, port);
      client.SetAttribute ("MaxPackets", UintegerValue (pktsPerFlow));
      client.SetAttribute ("Interval", TimeValue (Seconds (0.0000005)));
      client.SetAttribute ("PacketSize", UintegerValue (packetSize));
      ApplicationContainer cApp = client.Install (hosts.Get (i));
      cApp.Start (Seconds (0.1));        // all senders start together -> incast
      cApp.Stop (Seconds (3.0));
    }

  Simulator::Stop (Seconds (3.5));
  Simulator::Run ();

  // ---- report -------------------------------------------------------------
  uint32_t totalRecv = 0;
  uint32_t expected  = senders * pktsPerFlow;
  std::cout << "\n==== RDMA incast (" << senders << " senders -> 1 receiver) ====\n"
            << "  QCN (DCQCN) ......... " << (enableQcn ? "enabled" : "disabled") << "\n"
            << "  link rate ........... " << lineRate << "\n"
            << "  ECN kmin/kmax/pmax .. " << kmin << "/" << kmax << "/" << pmax << "\n";
  for (uint32_t i = 0; i < senders; i++)
    {
      uint64_t r = servers[i]->GetReceived ();
      totalRecv += r;
      std::cout << "  flow " << i << " ............. " << r << "/" << pktsPerFlow
                << (r == pktsPerFlow ? "  (complete)" : "  (INCOMPLETE)") << "\n";
    }
  double goodputGbps = (double) totalRecv * packetSize * 8.0 / 1e9 / 3.0; // over ~3s window
  std::cout << "  total received ...... " << totalRecv << "/" << expected << "\n"
            << "  aggregate goodput ... " << std::fixed << std::setprecision (3)
            << goodputGbps << " Gbps\n"
            << "  lossless delivery ... " << (totalRecv == expected ? "YES" : "NO") << "\n"
            << "=====================================================\n";

  Simulator::Destroy ();
  return 0;
}
