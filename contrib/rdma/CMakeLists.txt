# contrib/rdma — ns-3.47 port of the ns3-rdma RoCEv2/DCQCN/PFC module
# Phase 1 skeleton: SeqTsHeader only (compilable).
# Remaining files (QbbNetDevice, BroadcomNode, etc.) require API fixes
# documented in PORTING-REPORT.md before they will compile.

build_lib(
  LIBNAME rdma
  SOURCE_FILES
    model/seq-ts-header.cc
    model/broadcom-node.cc
    model/broadcom-egress-queue.cc
    model/qbb-channel.cc
    model/pause-header.cc
    model/qbb-header.cc
    model/cn-header.cc
    model/qbb-net-device.cc
    helper/qbb-helper.cc
    helper/rdma-node-helper.cc
  HEADER_FILES
    model/seq-ts-header.h
    model/broadcom-node.h
    model/broadcom-egress-queue.h
    model/qbb-channel.h
    model/pause-header.h
    model/qbb-header.h
    model/cn-header.h
    model/qbb-net-device.h
    helper/qbb-helper.h
    helper/rdma-node-helper.h
  LIBRARIES_TO_LINK
    ${libcore}
    ${libnetwork}
    ${libinternet}
    ${libpoint-to-point}
    ${libapplications}
)
