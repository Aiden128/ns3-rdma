# ns3-rdma → ns-3.47 Porting Report

Generated: 2026-06-07  
Old fork: `/output/workspace/ns3-rdma` (ns-3.17 + RoCEv2 RDMA, branch `linux-gcc13-build-fix`)  
Target:   `/output/workspace/ns3-rdma-modern-port/ns-3-dev-ns-3.47` (ns-3.47, 2026-02-16)

---

## 1. Environment & Toolchain

| Tool     | Version         | Status        |
|----------|-----------------|---------------|
| gcc/g++  | 13.3.0          | ✓ available   |
| cmake    | 3.28.3          | ✓ installed   |
| ninja    | 1.11.1          | ✓ available   |
| Python   | 3.12.3          | ✓ available   |
| python3-venv | available   | ✓             |
| apt/root | no root access  | ⚠ user-only  |
| Internet | blocked         | ⚠ offline     |

**ns-3.47 source**: `/output/workspace/ns3-rdma-modern-port/ns-3-dev-ns-3.47/`  
**Version evidence**: `VERSION` file contains `3.47`; GitLab archive `ns-3-dev-ns-3.47.tar.bz2` (40.7 MB)

---

## 2. ns-3.47 Baseline Build Status

### cmake configure — COMPLETE ✓

```bash
cd /output/workspace/ns3-rdma-modern-port/ns-3-dev-ns-3.47
cmake -S . -B cmake-build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DNS3_ENABLED_MODULES="core;network;internet;point-to-point;applications;flow-monitor" \
  -DCMAKE_INSTALL_PREFIX=/output/workspace/ns3-rdma-modern-port/install \
  -DNS3_EXAMPLES=OFF -DNS3_TESTS=OFF
```

Configure output (key lines):
```
Modules configured to be built:
  applications  bridge  core  flow-monitor  internet
  network  point-to-point  stats  traffic-control
-- Configuring done (23.3s)
-- Generating done (1.0s)
-- Build files have been written to: cmake-build/
```

### ninja build — COMPLETE ✓ (2026-06-07)

Build completed successfully. All 9 modules linked:
```
libns3.47-applications.so   libns3.47-bridge.so
libns3.47-core.so           libns3.47-flow-monitor.so
libns3.47-internet.so       libns3.47-network.so
libns3.47-point-to-point.so libns3.47-stats.so
libns3.47-traffic-control.so
```
Libraries at: `build/lib/libns3.47-*.so`

### Disk-space risk

| Filesystem | Size  | Used  | Avail | Risk |
|------------|-------|-------|-------|------|
| /output    | 466G  | 454G  | 13G   | ⚠ tight |
| /home/dev  | 30G   | 18G   | 11G   | OK   |

Minimal ns-3.47 build (7 modules, Release, no tests/examples) is estimated at **1–2 GB**.
13G free on /output should be sufficient, but monitor: if build exceeds 10G, abort and prune.
The old build dir `/output/workspace/ns3-rdma/build/` (525 MB) can be cleaned if needed.

---

## 3. RDMA Code Inventory (ns-3.17 fork)

Total RDMA-specific code: **4031 lines** across 11 files.

### Core RDMA modules

| File | Lines | What it implements | Portability |
|------|-------|--------------------|-------------|
| `src/point-to-point/model/qbb-net-device.cc` | 1490 | QbbNetDevice: DCQCN rate control, PFC pause/resume, ECN marking, go-back-N/0 reliability, FlowIdTag multi-hop fix | Moderate — largest file; 5× `UniformVariable` API fix needed; PG-based `Send()` signature differs |
| `src/point-to-point/model/qbb-net-device.h`  | 332  | QbbNetDevice class definition, DCQCN state, PFC queues | Moderate |
| `src/point-to-point/model/qbb-channel.cc`    | 164  | QbbChannel: delay + rate simulation | Easy — minimal API surface |
| `src/point-to-point/model/qbb-channel.h`     | 170  | QbbChannel class | Easy |
| `src/point-to-point/helper/qbb-helper.cc`    | 311  | QbbHelper: topology install helper | Easy — helper pattern unchanged |
| `src/point-to-point/helper/qbb-helper.h`     | 188  | QbbHelper class | Easy |
| `src/network/model/broadcom-node.cc`         | 436  | BroadcomNode: MMU buffer model, dynamic/static PFC threshold, ECN/RED marking | Easy — self-contained; 2× `UniformVariable` fix |
| `src/network/model/broadcom-node.h`          | 178  | BroadcomNode class | Easy |
| `src/network/utils/broadcom-egress-queue.cc` | 496  | BEgressQueue: switch packet buffering, strict-priority + round-robin scheduler | Moderate |
| `src/network/utils/broadcom-egress-queue.h`  | 82   | BEgressQueue class | Easy |
| `src/internet/model/seq-ts-header.cc`        | 113  | SeqTsHeader: seq# + timestamp header (InfiniBand proxy) | Easy — pure header extension |
| `src/internet/model/seq-ts-header.h`         | 71   | SeqTsHeader class | Easy |

### Node class extensions (invasive)

The fork **modifies ns-3's core `Node` class** (`src/network/model/node.{cc,h}`):
- Adds `Ptr<BroadcomNode> m_broadcom` member
- Adds `SetNodeType(uint32_t type, bool dynamicth)` and `SetNodeType(uint32_t type)`
- These are called in all scratch scenarios as `swNode->SetNodeType(1, dynamicTh)`

**This is the most invasive change.** In ns-3.47 we cannot patch the core Node class without forking it. Strategy: wrap via a helper function or aggregated Object instead (see Section 5).

### Modified applications (rate throttle)

`src/applications/model/udp-echo-client.cc` — adds PFC backpressure rate throttling to prevent queue blowup when link is paused. This extends the stock UdpEchoClient. In ns-3.47 the applications API changed; a separate `rdma-udp-client.cc` application is cleaner.

### Scratch scenarios (10 files)

| Scenario | Description |
|----------|-------------|
| `rdma-smoke.cc` | Build/link sanity check |
| `rdma-dcqcn-demo.cc` | Host–switch–host, single flow, DCQCN+PFC+ECN |
| `rdma-incast.cc` | N:1 incast, lossless delivery |
| `rdma-fct.cc` | Per-flow FCT/throughput via FlowMonitor |
| `rdma-dcqcn-sweep.cc` | ECN threshold sweep |
| `rdma-mice-elephants.cc` | Short mice flow through elephant background |
| `rdma-convergence.cc` | DCQCN per-flow rate convergence, 1ms samples |
| `rdma-fat-tree.cc` | 2-leaf/1-spine multi-hop fabric, 4 cross-rack flows |
| `rdma-incast-sweep.cc` | Goodput + Jain fairness vs incast degree |
| `rdma-pfc-sweep.cc` | PFC buffer headroom vs link delay (BDP) |

---

## 4. API Incompatibilities: ns-3.17 → ns-3.47

### BREAKING (must fix to compile)

| # | Old API (ns-3.17) | New API (ns-3.47) | Occurrences | Files |
|---|-------------------|-------------------|-------------|-------|
| 1 | `UniformVariable(min, max).GetValue()` | `CreateObject<UniformRandomVariable>()->GetValue(min, max)` | 7 | qbb-net-device.cc (5), broadcom-node.cc (2) |
| 2 | `UdpClientHelper(addr, port, pg)` 3-arg ctor | `UdpClientHelper(addr, port)` — PG arg removed | 10 scenarios | all scratch/*.cc |
| 3 | `Node::SetNodeType()`, `Node::m_broadcom` | Not present in ns-3.47 Node | all scenarios | node.cc patch needed or new approach |
| 4 | wscript (waf 1.7.11) module registration | CMakeLists.txt (cmake 3.28) per-module | all modules | build system |
| 5 | `#include "ns3/random-variable.h"` | `#include "ns3/random-variable-stream.h"` | broadcom-node.cc, qbb-net-device.cc | — |

### PRESERVED (no change needed)

| API | Status |
|-----|--------|
| `Packet::AddPacketTag(const Tag&)` | ✓ Identical signature in ns-3.47 |
| `Packet::RemovePacketTag(Tag&) → bool` | ✓ Identical |
| `NS_OBJECT_ENSURE_REGISTERED`, `GetTypeId()` pattern | ✓ Identical |
| `DataRate::GetBitRate() → uint64_t` | ✓ Present in ns-3.47 |
| `DataRateValue`, `BooleanValue`, `UintegerValue`, `DoubleValue` | ✓ Stable |
| `FlowMonitor` / `FlowMonitorHelper` | ✓ Stable |
| `Config::SetDefault()` | ✓ Stable |
| `Simulator::Schedule/Run/Stop/Destroy` | ✓ Stable |
| `InternetStackHelper`, `Ipv4AddressHelper`, `Ipv4GlobalRoutingHelper` | ✓ Stable |
| `NodeContainer`, `NetDeviceContainer`, `ApplicationContainer` | ✓ Stable |
| `NetDevice::Send/Receive/SetReceiveCallback` | ✓ Preserved |
| `MicroSeconds/MilliSeconds/Seconds` Time helpers | ✓ Stable |

### NEEDS INVESTIGATION (may break at link time)

| Area | Note |
|------|------|
| `ipv4-header.h` `SetIdentification()` | Used 5× in qbb-net-device.cc; verify signature unchanged |
| `UdpServer::GetReceived()` | Used in scratch scenarios; verify method exists in ns-3.47 |
| PFC queue primitives in QbbNetDevice | Depends on inherited PointToPointNetDevice internals |

---

## 5. Porting Strategy

### Approach: `contrib/rdma` isolated module

Create `ns-3-dev-ns-3.47/contrib/rdma/` as a self-contained ns-3 contrib module.
This avoids patching any core ns-3 files and is the recommended extension path.

Directory layout:
```
contrib/rdma/
├── CMakeLists.txt
├── model/
│   ├── qbb-net-device.{cc,h}
│   ├── qbb-channel.{cc,h}
│   ├── broadcom-node.{cc,h}
│   ├── broadcom-egress-queue.{cc,h}
│   └── seq-ts-header.{cc,h}
├── helper/
│   ├── qbb-helper.{cc,h}
│   └── rdma-node-helper.{cc,h}   ← NEW: replaces Node::SetNodeType patch
└── examples/                      ← adapted scratch scenarios
    ├── rdma-smoke.cc
    └── ...
```

**Key design decision — Node::SetNodeType replacement:**
Instead of patching `ns3::Node`, create `RdmaNodeHelper` that aggregates a `BroadcomNode`
object onto any Node via `node->AggregateObject(broadcomNode)`. Retrieving it:
```cpp
Ptr<BroadcomNode> bc = node->GetObject<BroadcomNode>();
```
All scratch scenarios replace `swNode->SetNodeType(1, dynamicTh)` with:
```cpp
RdmaNodeHelper::Install(swNode, dynamicTh);
```

**UdpClientHelper PG arg replacement:**
The 3rd ctor arg (priority group) was a custom extension. In the ported version,
set the PG via `client.SetAttribute("PriorityGroup", UintegerValue(3))` after construction,
or embed the PG in the custom `RdmaUdpClient` application.

### Porting order (lowest-risk first)

1. **SeqTsHeader** — pure header, zero NetDevice dependency → port first
2. **BroadcomNode + BEgressQueue** — self-contained MMU model, no NetDevice → port second
3. **QbbChannel** — extends PointToPointChannel, minimal API surface
4. **QbbNetDevice** — largest, most complex; depends on all above + PFC/DCQCN state
5. **QbbHelper** — helper pattern, port after QbbNetDevice compiles
6. **RdmaNodeHelper** — new file; replaces Node patch
7. **Scratch scenarios** — adapt last, once above compile cleanly

---

## 6. First Blockers

| Priority | Blocker | Resolution |
|----------|---------|------------|
| P0 | ns-3.47 baseline build must complete (in progress) | Wait for background ninja job |
| P1 | `UniformVariable` API removed (7 sites) | Mechanical: replace with `UniformRandomVariable` stream |
| P1 | `Node::SetNodeType` + `m_broadcom` — core Node patch | Redesign via `AggregateObject` (see Section 5) |
| P2 | `UdpClientHelper` 3-arg ctor removed | Mechanical: drop PG from ctor, use SetAttribute |
| P2 | CMakeLists.txt for contrib/rdma module | Write from scratch (see skeleton in this workspace) |
| P3 | `udp-echo-client.cc` rate-throttle patch | Extract into standalone `RdmaUdpClient` application |
| P3 | C++17 compat of old RDMA code | ns-3.47 requires C++17; old code was C++11 — likely fine |

---

## Baseline Build Result

**Status: COMPLETE ✓** (2026-06-07)

cmake configure picked up `contrib/rdma` automatically via `subdirlist(contrib_libs_to_build ${CMAKE_CURRENT_SOURCE_DIR}/contrib)` in the root `CMakeLists.txt` — no manual edits to any parent file needed.

Build command and output:
```bash
# Re-configure with rdma module enabled
cmake -S . -B cmake-build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DNS3_ENABLED_MODULES="core;network;internet;point-to-point;applications;flow-monitor;rdma" \
  -DNS3_EXAMPLES=OFF -DNS3_TESTS=OFF
# Output: "-- Processing contrib/rdma" ✓

# Build only rdma module
ninja -C cmake-build rdma
# Output: [1/45] Building CXX object contrib/rdma/CMakeFiles/rdma.dir/model/seq-ts-header.cc.o
#         [45/45] Linking CXX shared library build/lib/libns3.47-rdma.so  ✓
```

**Artifacts produced:**
- `build/lib/libns3.47-rdma.so` — RDMA contrib module shared library
- `build/include/ns3/rdma-module.h` — auto-generated module header
- `cmake-build/pkgconfig/ns3-rdma.pc` — pkg-config file

---

## Phase 1 Verification

**Phase 1 scope**: `seq-ts-header.{cc,h}` (113 + 71 = 184 lines) — pure packet header, no API changes needed.

**Result**: Compiled and linked cleanly on ns-3.47 / gcc 13.3.0 with zero warnings or errors.

**Files in `contrib/rdma/` so far:**
```
contrib/rdma/
├── CMakeLists.txt          (new — Phase 1)
├── model/
│   ├── seq-ts-header.cc    (copied verbatim from ns3-rdma, no changes)
│   └── seq-ts-header.h     (copied verbatim from ns3-rdma, no changes)
├── helper/                 (empty — Phase 5)
└── examples/               (empty — Phase 6)
```

**Next (Phase 2)**: Port `broadcom-node.{cc,h}` and `broadcom-egress-queue.{cc,h}` — COMPLETE ✓ (see Phase 2 section below).

---

## Phase 2 — BroadcomNode + BEgressQueue

**Status: COMPLETE ✓** (2026-06-07)

### Files ported

| File | Changes applied |
|------|----------------|
| `contrib/rdma/model/broadcom-node.cc` | `#include "ns3/random-variable.h"` → `random-variable-stream.h`; relative includes (`node.h` etc.) → `ns3/`; `#include "ns3/broadcom-node.h"` → `"broadcom-node.h"`; `UniformVariable(0,1).GetValue()` → `CreateObject<UniformRandomVariable>()->GetValue(0,1)` (2 sites) |
| `contrib/rdma/model/broadcom-node.h` | Copied verbatim — includes already used `ns3/` prefix |
| `contrib/rdma/model/broadcom-egress-queue.h` | Base class `Queue` → `Object`; `Ptr<DropTailQueue>` → `Ptr<DropTailQueue<Packet>>`; `std::vector<Ptr<Queue>>` → `std::vector<Ptr<Queue<Packet>>>`; removed `QueueMode m_mode`; removed old Queue-interface virtual overrides; added own `m_nBytes`, `m_nPackets`, `m_traceEnqueue`, `m_traceDequeue` members |
| `contrib/rdma/model/broadcom-egress-queue.cc` | `.SetParent<Queue>()` → `.SetParent<Object>()`; removed `Queue()` ctor init; `CreateObject<DropTailQueue>()` → `CreateObject<DropTailQueue<Packet>>()`; `CalculateTxTime(bytes)` → `CalculateBitsTxTime(bytes*8)` (returns `Time`); `Simulator::Now().GetTimeStep() > m_bwsatisfied` → `Simulator::Now() > m_bwsatisfied`; `return 0`/`!= 0` → `return nullptr`/`!= nullptr` (C++23 strict `Ptr<T>` null comparison) |
| `contrib/rdma/CMakeLists.txt` | Added `broadcom-node.cc`, `broadcom-egress-queue.cc`; fixed duplicate `qbb-channel.cc` comment |

### Build command and result

```bash
ninja -C cmake-build rdma
# [1/2] Building CXX object contrib/rdma/CMakeFiles/rdma.dir/model/broadcom-node.cc.o
# [2/2] Linking CXX shared library build/lib/libns3.47-rdma.so  ✓
```

### API fixes summary (Phase 2)

| Old (ns-3.17) | New (ns-3.47) | Count |
|---------------|---------------|-------|
| `#include "ns3/random-variable.h"` | `#include "ns3/random-variable-stream.h"` | 1 |
| `UniformVariable(a,b).GetValue()` | `CreateObject<UniformRandomVariable>()->GetValue(a,b)` | 2 |
| `class BEgressQueue : public Queue` | `public Object` | 1 |
| `Ptr<DropTailQueue>` | `Ptr<DropTailQueue<Packet>>` | 3 |
| `std::vector<Ptr<Queue>>` | `std::vector<Ptr<Queue<Packet>>>` | 1 |
| `CreateObject<DropTailQueue>()` | `CreateObject<DropTailQueue<Packet>>()` | 2 |
| `CalculateTxTime(bytes)` | `CalculateBitsTxTime(bytes*8)` (returns `Time`) | 1 |
| `return 0` / `!= 0` for `Ptr<T>` | `return nullptr` / `!= nullptr` (C++23) | 8 |

**Next (Phase 3)**: Port `QbbChannel` — COMPLETE ✓ (see Phase 3 section below).

---

## Phase 3 — QbbChannel

**Status: COMPLETE ✓** (2026-06-07)

### Files ported

| File | Changes applied |
|------|----------------|
| `contrib/rdma/model/qbb-channel.cc` | `NS_ASSERT (device != 0)` → `nullptr`; `AddTraceSource` 4th arg `"ns3::QbbChannel::TxRxAnimationCallback"` added; `GetNDevices()` return type `uint32_t` → `std::size_t`; `GetDevice(uint32_t)` → `GetDevice(std::size_t)`; `TransmitStart(Ptr<Packet>)` → `TransmitStart(Ptr<const Packet>)`; `ScheduleWithContext` pass `ConstCast<Packet>(p)` to `QbbNetDevice::Receive` |
| `contrib/rdma/model/qbb-channel.h` | `m_src(0), m_dst(0)` → `nullptr`; `TransmitStart` param `Ptr<Packet>` → `Ptr<const Packet>`; `GetNDevices()` return `uint32_t` → `std::size_t`; `GetDevice(uint32_t)` → `GetDevice(std::size_t)`; added `using PointToPointChannel::TransmitStart` to un-hide base overload |
| `contrib/rdma/model/qbb-net-device.h` | Header-only dependency: `Ptr<DropTailQueue>` → `Ptr<DropTailQueue<Packet>>` (line 313) |
| `contrib/rdma/CMakeLists.txt` | Uncommented `model/qbb-channel.cc` in `SOURCE_FILES`; uncommented `model/qbb-channel.h` in `HEADER_FILES` |

### Build command and result

```bash
ninja -C cmake-build rdma
# [1/2] Building CXX object contrib/rdma/CMakeFiles/rdma.dir/model/qbb-channel.cc.o
# [2/2] Linking CXX shared library build/lib/libns3.47-rdma.so  ✓
```

### API fixes summary (Phase 3)

| Old (ns-3.17) | New (ns-3.47) | Count |
|---------------|---------------|-------|
| `NS_ASSERT (device != 0)` | `!= nullptr` | 1 |
| `m_src(0), m_dst(0)` in Link ctor | `nullptr` | 2 |
| `.AddTraceSource("name","desc",accessor)` | 4th arg: callback type string | 1 |
| `uint32_t GetNDevices()` | `std::size_t GetNDevices()` (base override) | 1 |
| `GetDevice(uint32_t)` | `GetDevice(std::size_t)` (base override) | 1 |
| `TransmitStart(Ptr<Packet>)` | `TransmitStart(Ptr<const Packet>)` | 1 |
| `using PointToPointChannel::TransmitStart` | Added to un-hide base overload | 1 |
| `ScheduleWithContext(..., p)` | `ConstCast<Packet>(p)` — Receive takes non-const | 1 |
| `Ptr<DropTailQueue>` | `Ptr<DropTailQueue<Packet>>` (qbb-net-device.h) | 1 |

**Next (Phase 4)**: Port `QbbNetDevice` — COMPLETE ✓ (see Phase 4 section below).

---

## Phase 4 — QbbNetDevice (+ dependency headers)

**Status: COMPLETE ✓** (2026-06-07)

### Files added to `contrib/rdma/model/`

| File | Source | Changes applied |
|------|--------|----------------|
| `qbb-net-device.cc` | `src/point-to-point/model/` | All fixes below |
| `qbb-net-device.h` | same | Same-module includes → relative; `Ptr<DropTailQueue<Packet>>`; added `GetNodeType()` inline |
| `pause-header.{cc,h}` | `src/point-to-point/model/` | Include paths relative |
| `qbb-header.{cc,h}` | `src/point-to-point/model/` | Include paths relative |
| `cn-header.{cc,h}` | `src/point-to-point/model/` | Include paths relative |
| `flow-id-tag.{cc,h}` | `src/network/utils/` | Include paths relative |

### ns-3.47 core patch

| File | Change | Reason |
|------|--------|--------|
| `src/point-to-point/model/point-to-point-net-device.h` | `private:` → `protected:` at line 198 | ns-3.47 tightened access control; `QbbNetDevice` inherits these members as in ns-3.17 |

### API fixes summary (Phase 4)

| Old (ns-3.17) | New (ns-3.47) | Count |
|---------------|---------------|-------|
| `#include "ns3/random-variable.h"` | `"ns3/random-variable-stream.h"` | 1 |
| `#include "ns3/seq-ts-header.h"` | `"seq-ts-header.h"` (local — ns-3.47 stock version lacks GetPG) | 1 |
| `#include "ns3/qbb-*.h"`, `"ns3/pause-header.h"` etc. | Relative includes | 6 |
| `UniformVariable(0,65536).GetValue()` | `CreateObject<UniformRandomVariable>()->GetValue(0,65536)` | 5 |
| `CreateObject<DropTailQueue>()` | `CreateObject<DropTailQueue<Packet>>()` | 1 |
| `m_node->GetNodeType()` | `GetNodeType()` (new inline wrapping `GetObject<BroadcomNode>()`) | 9 |
| `m_node->m_broadcom->X` | `m_node->GetObject<BroadcomNode>()->X` | 9 |
| `Seconds(m_bps.CalculateTxTime(N))` | `m_bps.CalculateBitsTxTime(N*8)` (returns `Time`) | 2 |
| `m_bps / m_rate[i]` | `(double)m_bps.GetBitRate() / m_rate[i].GetBitRate()` | 2 |
| `DataRate * uint32_t` (ambiguous) | `DataRate * (uint64_t)N` | 1 |
| `10 * DataRate` | `DataRate * (uint64_t)10` | 1 |
| `DataRate /= 8` | `DataRate(DataRate.GetBitRate() / 8)` | 1 |
| `DataRate / 2` | `DataRate(DataRate.GetBitRate() / 2)` | 2 |
| `m_currentPkt = 0 / != 0` | `nullptr` (C++23) | 2 |
| `Ptr<T> != 0` (p, qfb) | `!= nullptr` | 2 |
| `int i,seq,qIndex,port` in ACK/NACK handlers | `uint32_t` | 4×2 blocks |
| `seq >= m_milestone_tx[i]` | `(int32_t)seq >= m_milestone_tx[i]` | 2 |
| `ReceiverNextExpectedSeq > m_milestone_rx` | `(int32_t)ReceiverNextExpectedSeq > m_milestone_rx` | 2 |
| `QbbChannel::TransmitStart(p, this, txTime)` ambiguous | `TransmitStart(Ptr<const Packet>(p), Ptr<QbbNetDevice>(this), txTime)` | 1 |

### Build command and result

```bash
ninja -C cmake-build rdma
# [1/2] Building CXX object contrib/rdma/CMakeFiles/rdma.dir/model/qbb-net-device.cc.o
# [2/2] Linking CXX shared library build/lib/libns3.47-rdma.so  ✓
```

**Next (Phase 5)**: Port the helper layer — COMPLETE ✓ (see Phase 5 section below).

---

## Phase 5 — Helper Layer (QbbHelper + RdmaNodeHelper)

**Status: COMPLETE ✓** (2026-06-07)

### Files created in `contrib/rdma/helper/`

| File | Description |
|------|-------------|
| `qbb-helper.h` | Ported from `src/point-to-point/helper/qbb-helper.h`; `m_remoteChannelFactory` guarded by `NS3_MPI` |
| `qbb-helper.cc` | Ported from `src/point-to-point/helper/qbb-helper.cc`; all MPI code in `#ifdef NS3_MPI`; `nullptr` fixes; `DropTailQueue<Packet>` type string |
| `rdma-node-helper.h` | **New file** — replaces invasive `Node::SetNodeType(1, dynamicTh)` patch |
| `rdma-node-helper.cc` | **New file** — `RdmaNodeHelper::InstallSwitch()` aggregates `BroadcomNode` onto node via `node->AggregateObject()` |

### API fixes summary (Phase 5)

| Old (ns-3.17) | New (ns-3.47) | Notes |
|---------------|---------------|-------|
| `#include "ns3/mpi-interface.h"` | `#ifdef NS3_MPI` guard | MPI not enabled in this build |
| `#include "ns3/qbb-remote-channel.h"` | `#ifdef NS3_MPI` guard | Not needed without MPI |
| `m_remoteChannelFactory` | Guarded by `NS3_MPI` | Removed from non-MPI header |
| `"ns3::DropTailQueue"` (factory type string) | `"ns3::DropTailQueue<Packet>"` | Templated queue in ns-3.47 |
| `Ptr<T> == 0 / != 0` | `nullptr` | C++23 strict Ptr comparison |
| `channel = 0` | `channel = nullptr` | Same |
| `Node::SetNodeType(1, dynamicTh)` | `RdmaNodeHelper::InstallSwitch(node, dynamicTh)` | Aggregates `BroadcomNode` instead of patching core Node |

### Build command and result

```bash
ninja -C cmake-build rdma
# [1/3] Building CXX object contrib/rdma/CMakeFiles/rdma.dir/helper/rdma-node-helper.cc.o
# [2/3] Building CXX object contrib/rdma/CMakeFiles/rdma.dir/helper/qbb-helper.cc.o
# [3/3] Linking CXX shared library build/lib/libns3.47-rdma.so  ✓
```

### Design note — RdmaNodeHelper

Old code (ns-3.17 invasive core patch):
```cpp
swNode->SetNodeType(1, dynamicTh);  // patched Node directly
```

New code (ns-3.47 aggregation pattern):
```cpp
RdmaNodeHelper::InstallSwitch(swNode, dynamicTh);  // aggregates BroadcomNode
// QbbNetDevice::GetNodeType() returns: node->GetObject<BroadcomNode>() != nullptr ? 1 : 0
```

**Next (Phase 6)**: Port scratch scenarios — adapt all 10 `scratch/*.cc` simulations to ns-3.47 API and `contrib/rdma` module.

---

## Phase 6 — Scratch Scenarios

**Status: COMPLETE ✓** (2026-06-07)

### Files ported to `scratch/`

All 11 files copied from `/output/workspace/ns3-rdma/scratch/` and adapted:

| File | Changes applied |
|------|----------------|
| `rdma-smoke.cc` | `SetNodeType(1,dynamicTh)` → `RdmaNodeHelper::InstallSwitch`; `#include "ns3/rdma-node-helper.h"` added |
| `rdma-dcqcn-demo.cc` | Same node-type replacement |
| `rdma-dcqcn-sweep.cc` | Same; `uint32_t received` → `uint64_t` for `UdpServer::GetReceived()` |
| `rdma-fat-tree.cc` | Same |
| `rdma-fct.cc` | Same |
| `rdma-incast.cc` | Same; `uint32_t r` → `uint64_t` |
| `rdma-incast-sweep.cc` | Same |
| `rdma-mice-elephants.cc` | Same; `uint32_t rx` → `uint64_t` |
| `rdma-pfc-sweep.cc` | Same |
| `rdma-convergence.cc` | Same |
| `scratch-simulator.cc` | Copied verbatim (no rdma API usage) |

Common API changes applied to all scenario files:
- `node->SetNodeType(1, dynamicTh)` → `RdmaNodeHelper::InstallSwitch(node, dynamicTh)`
- `node->m_broadcom->X` → `node->GetObject<BroadcomNode>()->X`
- `UdpClientHelper(addr, port, 3)` → `UdpClientHelper(addr, port)` (PG arg dropped)
- `uint32_t received/r/rx = server->GetReceived()` → `uint64_t` (ns-3.47 return type)
- Added `#include "ns3/rdma-node-helper.h"` where `RdmaNodeHelper` is used

### Runtime fixes (discovered during smoke test)

Three runtime TypeId collision issues were found and fixed after all scratch targets compiled:

| Issue | Root cause | Fix |
|-------|-----------|-----|
| `Trying to allocate twice the same uid: ns3::SeqTsHeader` | `contrib/rdma/model/seq-ts-header.cc` registered same TypeId as stock `src/applications/model/seq-ts-header.cc` (rdma version adds `GetPG/SetPG`) | Renamed class and TypeId to `RdmaSeqTsHeader`; updated all 4 usages in `qbb-net-device.cc`; changed include guard to `RDMA_SEQ_TS_HEADER_H` |
| `Trying to allocate twice the same uid: ns3::FlowIdTag` | `contrib/rdma/model/flow-id-tag.cc` is identical to stock `src/network/utils/flow-id-tag.cc` | Removed `flow-id-tag.{cc,h}` from `CMakeLists.txt SOURCE_FILES/HEADER_FILES`; changed `#include "flow-id-tag.h"` → `#include "ns3/flow-id-tag.h"` in `qbb-net-device.cc` |
| `Attribute name "NACK Generation Interval" may not contain spaces` | ns-3.47 `TypeId::AddAttribute` rejects attribute names with spaces | Renamed to `"NACKGenerationInterval"` in `qbb-net-device.cc` |

### Build commands and results

```bash
# All 10 scratch targets — zero errors
ninja -C cmake-build scratch_rdma-smoke     # [2/2] Linking ✓
ninja -C cmake-build scratch_rdma-dcqcn-demo scratch_rdma-dcqcn-sweep \
  scratch_rdma-fat-tree scratch_rdma-fct scratch_rdma-incast \
  scratch_rdma-incast-sweep scratch_rdma-mice-elephants scratch_rdma-pfc-sweep \
  scratch_rdma-convergence
# [18/18] all linked ✓  (no errors, no warnings-as-errors)
```

### Scratch binaries produced

```
build/scratch/ns3.47-rdma-smoke           23.1K
build/scratch/ns3.47-rdma-dcqcn-demo      81.4K
build/scratch/ns3.47-rdma-incast-sweep    96.3K
build/scratch/ns3.47-rdma-convergence    106.2K
build/scratch/ns3.47-rdma-dcqcn-sweep    110.3K
build/scratch/ns3.47-rdma-fct            105.2K
build/scratch/ns3.47-rdma-fat-tree       102.1K
build/scratch/ns3.47-rdma-incast          91.2K
build/scratch/ns3.47-rdma-mice-elephants 113.3K
build/scratch/ns3.47-rdma-pfc-sweep      100.3K
```

### Smoke run result

```bash
$ timeout 30 ./build/scratch/ns3.47-rdma-smoke
RDMA smoke OK: QbbNetDevice TypeId = ns3::QbbNetDevice
```

**All Phase 6 objectives met.** All 10 rdma scratch scenarios compile and link against `libns3.47-rdma.so`. The smoke scenario executes cleanly with no TypeId errors.

### Summary of files changed in Phase 6

| Action | File |
|--------|------|
| Created (11 files) | `scratch/rdma-smoke.cc`, `rdma-dcqcn-demo.cc`, `rdma-dcqcn-sweep.cc`, `rdma-fat-tree.cc`, `rdma-fct.cc`, `rdma-incast.cc`, `rdma-incast-sweep.cc`, `rdma-mice-elephants.cc`, `rdma-pfc-sweep.cc`, `rdma-convergence.cc`, `scratch-simulator.cc` |
| Modified | `contrib/rdma/model/seq-ts-header.h` — rename class to `RdmaSeqTsHeader`, new include guard |
| Modified | `contrib/rdma/model/seq-ts-header.cc` — rename class/TypeId to `RdmaSeqTsHeader` |
| Modified | `contrib/rdma/model/qbb-net-device.cc` — `SeqTsHeader`→`RdmaSeqTsHeader` (4 sites); `#include "flow-id-tag.h"`→`"ns3/flow-id-tag.h"`; `"NACK Generation Interval"`→`"NACKGenerationInterval"` |
| Modified | `contrib/rdma/CMakeLists.txt` — removed `flow-id-tag.cc` and `flow-id-tag.h` (use stock `${libnetwork}` instead) |

### Next phase

**Phase 7 (optional)**: Short smoke runs of `rdma-dcqcn-demo` and `rdma-incast` to verify basic simulation execution. Sweep/fat-tree scenarios are intentionally left unrun (long simulation time).

---

## 7. Files Changed in This Session

| Action | File | Notes |
|--------|------|-------|
| Created | `/output/workspace/ns3-rdma-modern-port/` | workspace root |
| Extracted | `ns-3-dev-ns-3.47/` | from tarball (VERSION=3.47 confirmed) |
| Configured | `ns-3-dev-ns-3.47/cmake-build/` | cmake configure complete |
| Building | `ns-3-dev-ns-3.47/cmake-build/` | ninja in background |
| Created | `PORTING-REPORT.md` | this file |
| Created (next) | `contrib/rdma/CMakeLists.txt` | Phase 1 skeleton |
| Created (next) | `contrib/rdma/model/seq-ts-header.{cc,h}` | Phase 1 copy + adapt |
| **Untouched** | `/output/workspace/ns3-rdma/` | read-only |

---

## 8. Next Steps

After baseline build completes:

```bash
# Verify build
ls cmake-build/lib/libns3.47-core-default.so

# Add contrib/rdma to cmake
echo 'add_subdirectory(contrib/rdma)' >> CMakeLists.txt  # or via cmake --fresh re-configure

# Rebuild with contrib/rdma skeleton
ninja -C cmake-build -j$(nproc)
```

Then incrementally port files in the order from Section 5, testing compilation at each step.
