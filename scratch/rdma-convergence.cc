/*
 * rdma-convergence.cc
 *
 * DCQCN convergence-time measurement for the ns3-rdma fork.
 *
 * Convergence time -- how quickly all flows reach their fair share of
 * bandwidth after a simultaneous start -- is the primary DCQCN performance
 * metric in the original SIGCOMM'15 paper.  This program measures it by
 * sampling each flow's delivered throughput every SAMPLE_MS milliseconds
 * and recording the first time all flows are within FAIR_BAND_PCT % of
 * their theoretical fair share (line_rate / N).
 *
 * Topology: N senders → Broadcom switch → 1 receiver, all QbbNetDevice links.
 * All flows start simultaneously at t=0.1s (the worst case for convergence:
 * everyone bursts at line rate before DCQCN has any feedback).
 *
 * Run:  ./waf --run "rdma-convergence 2>/dev/null"
 *       ./waf --run "rdma-convergence --senders=8 --qcn=false 2>/dev/null"
 */

#include "ns3/core-module.h"
#include "ns3/network-module.h"
#include "ns3/internet-module.h"
#include "ns3/applications-module.h"
#include "ns3/point-to-point-module.h"
#include "ns3/qbb-helper.h"
#include "ns3/rdma-node-helper.h"
#include "ns3/broadcom-node.h"

#include <iomanip>
#include <vector>
#include <cmath>

using namespace ns3;

NS_LOG_COMPONENT_DEFINE ("RdmaConvergence");

// ---- per-sample state -------------------------------------------------------
static const double SAMPLE_MS    = 1.0;    // throughput sampling interval (ms)
static const double FAIR_BAND_PCT = 10.0;  // "converged" = all flows within this % of fair share

struct Sample
{
  double   timeMs;
  std::vector<double> thrptMbps;   // per-flow instantaneous throughput this interval
  bool     converged;              // all flows within FAIR_BAND_PCT of fair share
};

static std::vector<Sample>           g_samples;
static std::vector<uint32_t>         g_prevRx;   // cumulative rx at last sample
static std::vector<Ptr<UdpServer> >  g_servers;
static double                        g_fairShareMbps = 0.0;
static uint32_t                      g_packetSize    = 0;
static double                        g_convergedAtMs = -1.0;

static void
TakeSample (void)
{
  double nowMs = Simulator::Now ().GetSeconds () * 1000.0;
  Sample s;
  s.timeMs    = nowMs;
  s.converged = true;

  for (uint32_t i = 0; i < g_servers.size (); i++)
    {
      uint64_t rx   = g_servers[i]->GetReceived ();
      uint32_t diff = rx - g_prevRx[i];
      g_prevRx[i]   = rx;
      // bits delivered in this interval at the sample period
      double mbps = diff * g_packetSize * 8.0 / (SAMPLE_MS / 1000.0) / 1e6;
      s.thrptMbps.push_back (mbps);
      double pct = std::fabs (mbps - g_fairShareMbps) / g_fairShareMbps * 100.0;
      if (pct > FAIR_BAND_PCT)
        s.converged = false;
    }
  if (s.converged && g_convergedAtMs < 0.0)
    g_convergedAtMs = nowMs;

  g_samples.push_back (s);

  // Stop sampling once all flows have drained (all zero for one interval).
  bool allZero = true;
  for (uint32_t i = 0; i < s.thrptMbps.size (); i++)
    if (s.thrptMbps[i] > 0.0) { allZero = false; break; }
  if (!allZero)
    Simulator::Schedule (MilliSeconds (SAMPLE_MS), &TakeSample);
}

int
main (int argc, char *argv[])
{
  uint32_t    senders     = 4;
  bool        enableQcn   = true;
  bool        dynamicTh   = true;
  std::string lineRate    = "10Gbps";
  std::string linkDelay   = "2us";
  uint32_t    pktsPerFlow = 3000;
  uint32_t    packetSize  = 1000;
  uint32_t    kmin = 20, kmax = 60;
  double      pmax = 0.1;

  CommandLine cmd;
  cmd.AddValue ("senders",     "Number of flows (senders)", senders);
  cmd.AddValue ("qcn",         "Enable DCQCN/QCN rate control", enableQcn);
  cmd.AddValue ("lineRate",    "Per-link data rate", lineRate);
  cmd.AddValue ("pktsPerFlow", "Max packets per flow", pktsPerFlow);
  cmd.Parse (argc, argv);

  NS_ABORT_MSG_IF (senders < 1 || senders > 32, "senders must be 1..32");

  g_packetSize     = packetSize;
  uint64_t lineBps = DataRate (lineRate).GetBitRate ();
  g_fairShareMbps  = (double) lineBps / senders / 1e6;

  Config::SetDefault ("ns3::QbbNetDevice::PauseTime",        UintegerValue (5));
  Config::SetDefault ("ns3::QbbNetDevice::QcnEnabled",       BooleanValue (enableQcn));
  Config::SetDefault ("ns3::QbbNetDevice::DynamicThreshold", BooleanValue (dynamicTh));
  Config::SetDefault ("ns3::QbbNetDevice::ClampTargetRate",  BooleanValue (true));
  Config::SetDefault ("ns3::QbbNetDevice::RPTimer",          DoubleValue (1.5));
  Config::SetDefault ("ns3::QbbNetDevice::RateAI",           DataRateValue (DataRate ("50Mb/s")));
  Config::SetDefault ("ns3::QbbNetDevice::RateHAI",          DataRateValue (DataRate ("100Mb/s")));

  // ---- topology -------------------------------------------------------------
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
        receiverAddr = ifc.GetAddress (0);
    }
  Ipv4GlobalRoutingHelper::PopulateRoutingTables ();

  const uint16_t basePort = 5000;
  for (uint32_t i = 0; i < senders; i++)
    {
      uint16_t port = basePort + i;
      UdpServerHelper srv (port);
      ApplicationContainer sa = srv.Install (receiver);
      sa.Start (Seconds (0.0));
      sa.Stop (Seconds (0.3));
      g_servers.push_back (DynamicCast<UdpServer> (sa.Get (0)));
      g_prevRx.push_back (0);

      UdpClientHelper cli (receiverAddr, port);
      cli.SetAttribute ("MaxPackets", UintegerValue (pktsPerFlow));
      cli.SetAttribute ("Interval",   TimeValue (Seconds (0.0000005)));
      cli.SetAttribute ("PacketSize", UintegerValue (packetSize));
      ApplicationContainer ca = cli.Install (hosts.Get (i));
      ca.Start (Seconds (0.1));   // all flows start together
      ca.Stop (Seconds (0.3));
    }

  // First sample at t=101ms (1ms after flows start) to catch the burst transient.
  Simulator::Schedule (MilliSeconds (101), &TakeSample);

  Simulator::Stop (Seconds (0.3));
  Simulator::Run ();

  // ---- report ---------------------------------------------------------------
  std::cout << "\n==== DCQCN convergence (" << senders
            << " flows, " << lineRate << ", DCQCN "
            << (enableQcn ? "ON" : "OFF") << ") ====\n"
            << "  Fair share per flow .. " << std::fixed << std::setprecision (1)
            << g_fairShareMbps << " Mbps\n"
            << "  Converged threshold .. within " << FAIR_BAND_PCT
            << "% of fair share\n"
            << "  Sample interval ...... " << SAMPLE_MS << " ms\n\n";

  // Print throughput time series (first 20 samples for readability).
  std::cout << std::left << "  " << std::setw (10) << "t(ms)";
  for (uint32_t i = 0; i < senders; i++)
    {
      std::ostringstream h;
      h << "flow" << i << "(M)";
      std::cout << std::setw (12) << h.str ();
    }
  std::cout << "converged\n";
  std::cout << "  " << std::string (10 + senders * 12 + 9, '-') << "\n";

  uint32_t printed = 0;
  for (size_t si = 0; si < g_samples.size () && printed < 30; si++, printed++)
    {
      const Sample &s = g_samples[si];
      std::cout << "  " << std::setw (10) << std::setprecision (1) << s.timeMs;
      for (uint32_t i = 0; i < senders; i++)
        std::cout << std::setw (12) << std::setprecision (1) << s.thrptMbps[i];
      std::cout << (s.converged ? "  YES" : "") << "\n";
    }
  if (g_samples.size () > 20)
    std::cout << "  ... (" << g_samples.size () - 20 << " more samples omitted)\n";

  std::cout << "\n";
  if (g_convergedAtMs >= 0.0)
    std::cout << "  >>> CONVERGED at t=" << std::setprecision (1)
              << g_convergedAtMs << " ms  ("
              << std::setprecision (1) << (g_convergedAtMs - 100.0)
              << " ms after flow start)\n";
  else
    std::cout << "  >>> DID NOT CONVERGE within simulation time\n";
  std::cout << "==============================================\n";

  Simulator::Destroy ();
  return 0;
}
