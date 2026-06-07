/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
/*
* Copyright (c) 2006 Georgia Tech Research Corporation, INRIA
*
* This program is free software; you can redistribute it and/or modify
* it under the terms of the GNU General Public License version 2 as
* published by the Free Software Foundation;
*
* ns-3.47 port notes:
* - Queue is now Queue<T> (templated, ns-3.31+). BEgressQueue inherits Object.
* - DropTailQueue -> DropTailQueue<Packet>
* - m_queues changed from vector<Ptr<Queue>> to vector<Ptr<Queue<Packet>>>
* - QueueMode removed; m_nBytes/m_nPackets/trace members now owned here
*/

#ifndef BROADCOM_EGRESS_H
#define BROADCOM_EGRESS_H

#include <queue>
#include <vector>
#include "ns3/packet.h"
#include "ns3/object.h"
#include "ns3/queue.h"
#include "ns3/drop-tail-queue.h"
#include "ns3/point-to-point-net-device.h"
#include "ns3/event-id.h"
#include "ns3/data-rate.h"
#include "ns3/nstime.h"
#include "ns3/traced-callback.h"

namespace ns3 {

	class TraceContainer;

	class BEgressQueue : public Object {
	public:
		static TypeId GetTypeId(void);
		static const unsigned fCnt = 128; //max number of queues, 128 for NICs
		static const unsigned qCnt = 8; //max number of queues, 8 for switches
		BEgressQueue();
		virtual ~BEgressQueue();
		bool Enqueue(Ptr<Packet> p, uint32_t qIndex);
		Ptr<Packet> Dequeue(bool paused[]);
		Ptr<Packet> DequeueRR(bool paused[]);
		Ptr<Packet> DequeueNIC(bool paused[]);
		Ptr<Packet> DequeueQCN(bool paused[], Time avail[], uint32_t m_findex_qindex_map[]);
		uint32_t GetNBytes(uint32_t qIndex) const;
		uint32_t GetNBytesTotal() const;
		uint32_t GetLastQueue();
		uint32_t m_fcount;
		void RecoverQueue(Ptr<DropTailQueue<Packet>> buffer, uint32_t i);

	private:
		bool DoEnqueue(Ptr<Packet> p, uint32_t qIndex);
		Ptr<Packet> DoDequeue(bool paused[]);
		Ptr<Packet> DoDequeueNIC(bool paused[]);
		Ptr<Packet> DoDequeueRR(bool paused[]);
		Ptr<Packet> DoDequeueQCN(bool paused[], Time avail[], uint32_t m_findex_qindex_map[]);
		std::queue<Ptr<Packet> > m_packets;
		uint32_t m_maxPackets;
		double m_maxBytes;
		uint32_t m_qmincell;
		uint32_t m_queuelimit;
		uint32_t m_shareused;
		uint32_t m_bytesInQueue[fCnt];
		uint32_t m_bytesInQueueTotal;
		uint32_t m_rrlast;
		uint32_t m_qlast;
		// Own tracking (previously inherited from Queue base class)
		uint32_t m_nBytes;
		uint32_t m_nPackets;
		TracedCallback<Ptr<const Packet>> m_traceEnqueue;
		TracedCallback<Ptr<const Packet>> m_traceDequeue;
		std::vector<Ptr<Queue<Packet>>> m_queues;
		// Strict priority bandwidth
		Time m_bwsatisfied[qCnt];
		DataRate m_minBW[qCnt];
	};

} // namespace ns3

#endif /* BROADCOM_EGRESS_H */
