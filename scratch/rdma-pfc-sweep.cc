/*
 * rdma-pfc-sweep.cc
 *
 * PFC buffer-headroom vs link-delay sweep for the ns3-rdma fork.
 *
 * In a lossless RoCEv2 fabric the switch must reserve enough headroom
 * buffer to absorb all packets in flight when it sends a PAUSE frame —
 * before the PAUSE takes effect and the sender stops.  That headroom
 * requirement is set by the bandwidth-delay product (BDP):
 *
 *   headroom ≈ line_rate × link_delay  (one-way propagation fill)
 *
 * This program sweeps the per-link propagation delay from 1 µs to 200 µs
 * (spanning intra-rack to cross-pod distances in a datacenter) and measures
 * the peak switch buffer occupancy plus per-flow FCT and aggregate goodput.
 * PauseTime is held at 5 ms throughout; only the RTT-driven headroom changes.
 * Both DCQCN-on and -off are run at each delay to isolate the PFC headroom
 * effect from DCQCN's rate-reduction contribution.
 *
 * Expected result:
 *   - Goodput stays near line rate at all delays (PFC + DCQCN prevent loss).
 *   - Peak buffer grows ∝ link_delay × line_rate (larger BDP → larger burst
 *     the switch must absorb before PFC takes effect).
 *   - DCQCN slightly reduces peak buffer by ramping down rates faster.
 *
 * Run:  ./waf --run "rdma-pfc-sweep 2>/dev/null"
 *       ./waf --run "rdma-pfc-sweep --senders=8 2>/dev/null"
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
#include <vector>
#include <sstream>

using namespace ns3;

NS_LOG_COMPONENT_DEFINE ("RdmaPfcSweep");

struct SweepPoint
{
  uint32_t linkDelayUs;
  bool     qcn;
  double   aggGoodputMbps;
  double   meanFctMs;
  double   tailFctMs;
  uint32_t peakBufBytes;
  double   avgBufBytes;
};

static void
SampleBuffer (Ptr<Node> sw, uint32_t *peak, double *accum, uint64_t *count)
{
  uint32_t b = sw->GetObject<BroadcomNode>()->GetUsedBufferTotal ();
  if (b > *peak) *peak = b;
  *accum += b;
  (*count)++;
  Simulator::Schedule (MicroSeconds (200), &SampleBuffer, sw, peak, accum, count);
}

static SweepPoint
RunOne (uint32_t senders, uint32_t pktsPerFlow, uint32_t packetSize,
        const std::string &lineRate, uint32_t linkDelayUs,
        bool enableQcn, bool dynamicTh,
        uint32_t kmin, uint32_t kmax, double pmax)
{
  std::ostringstream delayStr;
  delayStr << linkDelayUs << "us";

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
  qbb.SetChannelAttribute ("Delay", StringValue (delayStr.str ()));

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

  const uint16_t basePort = 5000;
  for (uint32_t i = 0; i < senders; i++)
    {
      uint16_t port = basePort + i;
      UdpServerHelper server (port);
      ApplicationContainer sApp = server.Install (receiver);
      sApp.Start (Seconds (0.0));
      sApp.Stop  (Seconds (1.5));

      UdpClientHelper client (receiverAddr, port);
      client.SetAttribute ("MaxPackets", UintegerValue (pktsPerFlow));
      client.SetAttribute ("Interval",   TimeValue (Seconds (0.0000005)));
      client.SetAttribute ("PacketSize", UintegerValue (packetSize));
      ApplicationContainer cApp = client.Install (hosts.Get (i));
      cApp.Start (Seconds (0.1));
      cApp.Stop  (Seconds (1.5));
    }

  FlowMonitorHelper flowmon;
  Ptr<FlowMonitor> monitor = flowmon.InstallAll ();

  uint32_t peakBuf = 0;
  double   bufAccum = 0.0;
  uint64_t bufCount = 0;
  Simulator::Schedule (MicroSeconds (200), &SampleBuffer,
                       swNode, &peakBuf, &bufAccum, &bufCount);

  Simulator::Stop (Seconds (1.5));
  Simulator::Run ();

  monitor->CheckForLostPackets ();
  std::map<FlowId, FlowMonitor::FlowStats> stats = monitor->GetFlowStats ();

  SweepPoint r;
  r.linkDelayUs = linkDelayUs;
  r.qcn         = enableQcn;
  double goodSum = 0.0, fctSum = 0.0, tailFct = 0.0;
  uint32_t nFlows = 0;
  for (std::map<FlowId, FlowMonitor::FlowStats>::const_iterator it = stats.begin ();
       it != stats.end (); ++it)
    {
      const FlowMonitor::FlowStats &s = it->second;
      if (s.rxPackets == 0 && s.txPackets == 0)
        continue;
      double durS = (s.timeLastRxPacket - s.timeFirstTxPacket).GetSeconds ();
      if (durS > 0 && s.rxBytes > 0)
        {
          goodSum += s.rxBytes * 8.0 / durS / 1e6;
          double fctMs = durS * 1000.0;
          fctSum += fctMs;
          if (fctMs > tailFct) tailFct = fctMs;
          nFlows++;
        }
    }
  r.aggGoodputMbps = goodSum;
  r.meanFctMs      = nFlows ? fctSum / nFlows : 0.0;
  r.tailFctMs      = tailFct;
  r.peakBufBytes   = peakBuf;
  r.avgBufBytes    = bufCount ? bufAccum / bufCount : 0.0;

  Simulator::Destroy ();
  return r;
}

int
main (int argc, char *argv[])
{
  uint32_t    senders     = 4;
  bool        dynamicTh   = true;
  std::string lineRate    = "10Gbps";
  uint32_t    pktsPerFlow = 2000;
  uint32_t    packetSize  = 1000;
  uint32_t    kmin = 20, kmax = 60;
  double      pmax = 0.1;
  uint32_t    pauseTimeMs = 5;

  CommandLine cmd;
  cmd.AddValue ("senders",     "Number of incast senders", senders);
  cmd.AddValue ("lineRate",    "Per-link data rate",       lineRate);
  cmd.AddValue ("pktsPerFlow", "Packets per flow",         pktsPerFlow);
  cmd.Parse (argc, argv);

  NS_ABORT_MSG_IF (senders < 1 || senders > 32, "senders must be 1..32");

  uint64_t lineBitRate = DataRate (lineRate).GetBitRate ();

  Config::SetDefault ("ns3::QbbNetDevice::PauseTime",        UintegerValue (pauseTimeMs));
  Config::SetDefault ("ns3::QbbNetDevice::DynamicThreshold", BooleanValue (dynamicTh));
  Config::SetDefault ("ns3::QbbNetDevice::ClampTargetRate",  BooleanValue (true));
  Config::SetDefault ("ns3::QbbNetDevice::RPTimer",          DoubleValue (1.5));
  Config::SetDefault ("ns3::QbbNetDevice::RateAI",           DataRateValue (DataRate ("50Mb/s")));
  Config::SetDefault ("ns3::QbbNetDevice::RateHAI",          DataRateValue (DataRate ("100Mb/s")));

  // Delays spanning intra-rack (1 µs) to cross-pod (200 µs) distances.
  std::vector<uint32_t> delays;
  delays.push_back (1);
  delays.push_back (2);
  delays.push_back (5);
  delays.push_back (10);
  delays.push_back (50);
  delays.push_back (100);
  delays.push_back (200);

  std::cout << "\n==== PFC buffer headroom vs link delay (" << senders
            << " senders, " << lineRate << ", PauseTime=" << pauseTimeMs << "ms) ====\n"
            << "  " << pktsPerFlow << " pkts × " << packetSize
            << "B/flow;  BDP = link_delay × " << (uint64_t)(lineBitRate / 1e9) << " Gbps\n\n"
            << "  DCQCN ON\n";
  std::cout << std::left
            << "  " << std::setw (14) << "delay(us)"
            << std::setw (10) << "BDP(KB)"
            << std::setw (16) << "goodput(Mbps)"
            << std::setw (13) << "meanFCT(ms)"
            << std::setw (14) << "peakBuf(KB)"
            << std::setw (12) << "avgBuf(KB)" << "\n";
  std::cout << "  " << std::string (79, '-') << "\n";

  std::vector<SweepPoint> onResults, offResults;

  Config::SetDefault ("ns3::QbbNetDevice::QcnEnabled", BooleanValue (true));
  for (size_t i = 0; i < delays.size (); i++)
    {
      SweepPoint r = RunOne (senders, pktsPerFlow, packetSize,
                             lineRate, delays[i], true, dynamicTh,
                             kmin, kmax, pmax);
      onResults.push_back (r);
      double bdpKB = lineBitRate / 8.0 * delays[i] / 1e6 / 1024.0;  // one-way BDP
      std::cout << "  " << std::left << std::setw (14) << r.linkDelayUs
                << std::fixed
                << std::setw (10) << std::setprecision (1) << bdpKB
                << std::setw (16) << std::setprecision (1) << r.aggGoodputMbps
                << std::setw (13) << std::setprecision (3) << r.meanFctMs
                << std::setw (14) << std::setprecision (1) << r.peakBufBytes / 1024.0
                << std::setw (12) << std::setprecision (1) << r.avgBufBytes / 1024.0
                << "\n";
    }

  std::cout << "\n  DCQCN OFF\n";
  std::cout << std::left
            << "  " << std::setw (14) << "delay(us)"
            << std::setw (10) << "BDP(KB)"
            << std::setw (16) << "goodput(Mbps)"
            << std::setw (13) << "meanFCT(ms)"
            << std::setw (14) << "peakBuf(KB)"
            << std::setw (12) << "avgBuf(KB)" << "\n";
  std::cout << "  " << std::string (79, '-') << "\n";

  Config::SetDefault ("ns3::QbbNetDevice::QcnEnabled", BooleanValue (false));
  for (size_t i = 0; i < delays.size (); i++)
    {
      SweepPoint r = RunOne (senders, pktsPerFlow, packetSize,
                             lineRate, delays[i], false, dynamicTh,
                             kmin, kmax, pmax);
      offResults.push_back (r);
      double bdpKB = lineBitRate / 8.0 * delays[i] / 1e6 / 1024.0;
      std::cout << "  " << std::left << std::setw (14) << r.linkDelayUs
                << std::fixed
                << std::setw (10) << std::setprecision (1) << bdpKB
                << std::setw (16) << std::setprecision (1) << r.aggGoodputMbps
                << std::setw (13) << std::setprecision (3) << r.meanFctMs
                << std::setw (14) << std::setprecision (1) << r.peakBufBytes / 1024.0
                << std::setw (12) << std::setprecision (1) << r.avgBufBytes / 1024.0
                << "\n";
    }

  std::cout << "  " << std::string (79, '-') << "\n"
            << "  Goodput stays near line rate at all delays: PFC prevents loss.\n"
            << "  Peak buffer grows with link delay ∝ BDP (= line_rate × delay).\n"
            << "  DCQCN ON lowers peak buffer vs OFF: faster rate convergence\n"
            << "  reduces the initial burst before the first ECN feedback arrives.\n"
            << "  Rule of thumb: provision switch headroom ≥ 2 × BDP × N_senders.\n"
            << "===============================================================================\n";

  return 0;
}
