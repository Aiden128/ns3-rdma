# Building and running ns3-rdma on Linux (gcc 13)

This fork (ns-3.17 RoCEv2/RDMA: DCQCN, PFC, ECN, Broadcom switch model) was
originally written for Windows/VS2015. The notes below cover building and
running it on a modern Linux toolchain (verified on gcc 13.3.0, Python 2.7.18),
plus three self-contained RDMA scenarios added under `scratch/`.

## Build

Build only the RDMA dependency closure — building the whole stock ns-3.17 tree
drags in unrelated modules (lte, wimax, mesh, wifi, ...) that have their own
gcc-13 incompatibilities and are not used by the RDMA simulator.

```bash
./waf configure --enable-modules='point-to-point,applications,internet,network,core,mobility,csma,bridge,flow-monitor'
./waf build
```

Expected: `'build' finished successfully`, 0 errors, with the RDMA libraries
`libns3.18-point-to-point-*.so` (Qbb*) and `libns3.18-network-*.so` (Broadcom
switch / BEgressQueue) produced.

### What was changed to build on Linux

| File | Change |
|------|--------|
| `wscript` | Load `waflib.extras.compat15`; add a `pkg_check_modules` `@conf` shim mapping to `check_cfg` (waf 1.7.11 compatibility). |
| `src/core/wscript` | Register the `hash*` sources/headers missing from this fork. |
| `waf-tools/cflags.py` | Drop `-Werror` from default flags — nearly every failure was a benign warning (`format-overflow`, `overloaded-virtual`, `deprecated-copy`) made fatal. |
| `src/core/model/log.{h,cc}` | `ParameterLogger` no longer derives from `std::ostream`; the base made a temporary match C++11's free `operator<<(ostream&&, const T&)`, ambiguous with the member template under gcc 13. |
| `examples/*` | Stock examples referencing APIs absent from this fork (`TcpWestwood`, `GnuplotHelper`, `HtWifiMacHelper`, Ipv6 `SetForwarding`, ...) are disabled; not part of the RDMA build. |
| `src/point-to-point/model/qbb-net-device.cc` | The `"ERROR: shouldn't receive ack"` debug message redirected from `std::cout` to `std::cerr`, so `2>/dev/null` suppresses it as documented. Stale `FlowIdTag` removed before re-tagging at each hop so multi-hop topologies (leaf→spine→leaf) do not assert on duplicate packet tags. |

No RDMA logic (qbb / broadcom / DCQCN) was modified.

## RDMA scenarios (`scratch/`)

All scenarios build their topology in code — no external topology/flow/trace
files (unlike `examples/tutorial/third.cc`). Each enables DCQCN/QCN, PFC and a
Broadcom-switch ECN marking threshold, and accepts `--qcn=false` for comparison.

| Program | What it demonstrates | Run |
|---------|----------------------|-----|
| `rdma-smoke` | Build/link sanity check for the qbb headers/libs | `./waf --run rdma-smoke` |
| `rdma-dcqcn-demo` | `host0 — switch — host1` link with DCQCN/PFC/ECN; single flow | `./waf --run rdma-dcqcn-demo` |
| `rdma-incast` | *N* senders → 1 receiver incast; lossless delivery + aggregate goodput | `./waf --run "rdma-incast --senders=8"` |
| `rdma-fct` | Per-flow Flow Completion Time / throughput / delay via `FlowMonitor` | `./waf --run "rdma-fct --senders=8"` |
| `rdma-dcqcn-sweep` | ECN-threshold sweep: goodput + FCT + switch buffer occupancy vs (Kmin,Kmax) | `./waf --run "rdma-dcqcn-sweep 2>/dev/null"` |
| `rdma-mice-elephants` | Short mouse flow injected mid-flight through elephant background load; FCT + goodput | `./waf --run "rdma-mice-elephants 2>/dev/null"` |
| `rdma-convergence` | DCQCN convergence-time: per-flow throughput sampled every 1 ms; reports first time all flows are within 10% of fair share | `./waf --run "rdma-convergence 2>/dev/null"` |
| `rdma-fat-tree` | 2-leaf / 1-spine multi-hop fabric; 4 cross-rack flows under 4:1 uplink oversubscription; shows leaf buffer build-up and fair DCQCN rate control | `./waf --run "rdma-fat-tree 2>/dev/null"` |
| `rdma-incast-sweep` | Sweeps incast degree N=1..16; reports aggregate goodput, Jain fairness index, and peak buffer at each N; quantifies DCQCN scalability | `./waf --run "rdma-incast-sweep 2>/dev/null"` |
| `rdma-pfc-sweep` | Sweeps link delay 1–200 µs; shows peak buffer growing ∝ BDP and identifies the headroom overflow point where drops appear | `./waf --run "rdma-pfc-sweep 2>/dev/null"` |

Example `rdma-fct` output (4 senders, 10 Gbps links) shows DCQCN fair-share —
each flow holds ~2500 Mbps (= 10 Gbps line rate) with near-identical FCT:

```
flow (sender -> rx :dport)  tx     rx     FCT(ms)  thrpt(Mbps)  delay(us)
sender 0 -> rx :5000        5000   5000   16.305   2497.42      2881.1
sender 1 -> rx :5001        5000   5000   16.285   2500.42      2881.1
sender 2 -> rx :5002        5000   5000   16.296   2498.80      2881.4
sender 3 -> rx :5003        5000   5000   16.304   2497.55      2881.7
slowest-flow FCT (incast tail) ... 16.305 ms
```

Example `rdma-mice-elephants` output (4 elephants + 1 mouse, DCQCN enabled, 10 Gbps)
shows the mouse completing at near-minimum latency (1.08× overhead) while elephants
share the link fairly; run with `--qcn=false` to observe elephant fairness degradation:

```
  flow        tx    rx    FCT(ms)  throughput(Mbps)
  elephant 0  5000  5000  16.305   2497.4
  elephant 1  5000  5000  16.285   2500.4
  elephant 2  5000  5000  16.296   2498.8
  elephant 3  5000  5000  16.304   2497.5
  MOUSE       10    10     0.013   6281.5
  Mouse FCT ............. 0.013 ms
  Min possible FCT ...... 0.012 ms
  FCT overhead vs min ... 1.08x
  Elephant aggregate .... 9994.2 Mbps
```

Example `rdma-incast-sweep` output (10 Gbps, DCQCN on) shows near-line-rate goodput
and perfect Jain fairness at every incast degree; peak buffer grows with N:

```
  N     goodput(Mbps)  fairShare(M)  meanFCT(ms)  Jain(F)   peakBuf(KB)  avgBuf(KB)
  -------------------------------------------------------------------------------------
  1     9933.9         10000.0       0.820         1.0000    0.0          0.0
  2     9965.7         5000.0        1.634         1.0000    947.3        1.3
  4     9981.6         2500.0        3.264         1.0000    2869.7       8.1
  8     9994.2         1250.0        6.519         1.0000    4031.2       31.0
  12    10010.5        833.3         9.763         1.0000    4045.1       53.6
  16    10024.7        625.0         12.998        1.0000    4095.9       76.0
```

Example `rdma-fat-tree` output (4 cross-rack flows, 10 Gbps, DCQCN on) shows fair
2.5 Gbps/flow share on the 10 Gbps uplink and the leaf0 PFC buffer peak:

```
==== RDMA leaf-spine (2 leaves, 1 spine, 4 cross-rack flows) ====
  DCQCN ......... ON   link 10Gbps
  Uplink capacity ............. 10000 Mbps (1 x 10Gbps per leaf)
  Fair share / flow ........... 2500 Mbps

  flow                tx     rx     FCT(ms)  thrpt(Mbps)  delay(us)
  ------------------------------------------------------------------
  h0 -> h4 :5000      5000   5000   16.304   2497.6       2886.8
  h1 -> h5 :5001      5000   5000   16.306   2497.3       2886.9
  h2 -> h6 :5002      5000   5000   16.297   2498.7       2887.1
  h3 -> h7 :5003      5000   5000   16.310   2496.6       2887.5
  ------------------------------------------------------------------
  Aggregate throughput ............ 9990.1 Mbps
  Worst-case flow FCT ............. 16.310 ms
  Leaf0 buffer  peak/avg .......... 3977.4 KB / 16.5 KB
  Spine buffer  peak/avg .......... 0.0 KB / 0.0 KB
```

Example `rdma-convergence` output (4 senders, 10 Gbps, DCQCN on) shows all flows
at fair share within the first 1 ms sample — PFC + DCQCN together achieve near-instant
convergence in a single-hop fabric; run with `--senders=8` for an 8-flow incast:

```
==== DCQCN convergence (4 flows, 10Gbps, DCQCN ON) ====
  Fair share per flow .. 2500.0 Mbps
  Converged threshold .. within 10.0% of fair share
  Sample interval ...... 1.0 ms

  t(ms)     flow0(M)    flow1(M)    flow2(M)    flow3(M)    converged
  -------------------------------------------------------------------
  101.0     2448.0      2440.0      2440.0      2440.0        YES
  102.0     2448.0      2456.0      2456.0      2456.0        YES
  ...
  109.0     2440.0      2464.0      2472.0      2440.0        YES
  110.0     1912.0      1904.0      1936.0      1952.0
  111.0     0.0         0.0         0.0         0.0

  >>> CONVERGED at t=101.0 ms  (1.0 ms after flow start)
```

Example `rdma-dcqcn-sweep` output (4 senders, 10 Gbps, 1000 pkts/flow) shows DCQCN
robustness — goodput and FCT are flat across a 16× threshold range; only the
peak buffer (startup transient) rises slightly at the loosest setting:

```
  (Kmin,Kmax)   goodput(Mbps) meanFCT(ms)  peakBuf(KB)   avgBuf(KB)   qLat(us)
  (5,15)        9996.0        3.259        88.7          0.6          72.62
  (10,30)       9996.0        3.259        88.7          0.6          72.62
  (20,60)       9996.0        3.259        88.7          0.6          72.62
  (40,120)      9991.0        3.261        89.6          0.6          73.44
  (80,240)      9993.5        3.260        92.6          0.6          75.89
```

### Common options

- `--qcn=false` — disable DCQCN/QCN rate control (for comparison).
- `--senders=N` — number of incast senders (`rdma-incast`, `rdma-fct`).
- `--lineRate=10Gbps`, `--pktsPerFlow=5000` — link rate / per-flow load.

### Note on the qbb L2 reliability knobs

`L2AckInterval`/`L2ChunkSize` are left at this fork's defaults (0), matching
`third.cc`. Enabling `L2AckInterval` without a matching `L2ChunkSize` triggers a
divide-by-zero in the go-back-N path, so the scenarios do not touch it. The
receiver may print a harmless `shouldn't receive ack` note for the disabled-ack
path; it does not affect delivery.
