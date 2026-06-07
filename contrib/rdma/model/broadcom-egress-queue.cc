/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
/*
* Copyright (c) 2006 Georgia Tech Research Corporation, INRIA
*
* ns-3.47 port: Queue<Packet> API changes applied.
* See broadcom-egress-queue.h for change summary.
*/
#include <iostream>
#include <stdio.h>
#include "ns3/log.h"
#include "ns3/enum.h"
#include "ns3/uinteger.h"
#include "ns3/double.h"
#include "ns3/simulator.h"
#include "ns3/drop-tail-queue.h"
#include "broadcom-egress-queue.h"

NS_LOG_COMPONENT_DEFINE("BEgressQueue");

namespace ns3 {

	NS_OBJECT_ENSURE_REGISTERED(BEgressQueue);

	TypeId BEgressQueue::GetTypeId(void)
	{
		static TypeId tid = TypeId("ns3::BEgressQueue")
			.SetParent<Object>()
			.AddConstructor<BEgressQueue>()
			.AddAttribute("MaxBytes",
				"The maximum number of bytes accepted by this BEgressQueue.",
				DoubleValue(1000.0 * 1024 * 1024),
				MakeDoubleAccessor(&BEgressQueue::m_maxBytes),
				MakeDoubleChecker<double>())
			;

		return tid;
	}

	BEgressQueue::BEgressQueue()
	{
		NS_LOG_FUNCTION_NOARGS();
		m_bytesInQueueTotal = 0;
		m_shareused = 0;
		m_rrlast = 0;
		m_nBytes = 0;
		m_nPackets = 0;
		for (uint32_t i = 0; i < fCnt; i++)
		{
			m_bytesInQueue[i] = 0;
			m_queues.push_back(CreateObject<DropTailQueue<Packet>>());
		}
		m_fcount = 1; //reserved for highest priority
		for (uint32_t i = 0; i < qCnt; i++)
		{
			m_bwsatisfied[i] = Time(0);
			m_minBW[i] = DataRate("10Gb/s");
		}
		m_minBW[3] = DataRate("10Gb/s");
	}

	BEgressQueue::~BEgressQueue()
	{
		NS_LOG_FUNCTION_NOARGS();
	}

	bool
		BEgressQueue::DoEnqueue(Ptr<Packet> p, uint32_t qIndex)
	{
		NS_LOG_FUNCTION(this << p);

		if (m_bytesInQueueTotal + p->GetSize() < m_maxBytes)
		{
			m_queues[qIndex]->Enqueue(p);
			m_bytesInQueueTotal += p->GetSize();
			m_bytesInQueue[qIndex] += p->GetSize();
		}
		else
		{
			return false;
		}
		return true;
	}

	Ptr<Packet>
		BEgressQueue::DoDequeue(bool paused[])
	{
		NS_LOG_FUNCTION(this);

		if (m_bytesInQueueTotal == 0)
		{
			NS_LOG_LOGIC("Queue empty");
			return nullptr;
		}

		bool found = false;
		uint32_t qIndex;
		for (qIndex = 1; qIndex <= qCnt; qIndex++)
		{
			if (!paused[(qCnt - qIndex) % qCnt] && m_queues[(qCnt - qIndex) % qCnt]->GetNPackets() > 0)
			{
				found = true;
				break;
			}
		}
		qIndex = (qCnt - qIndex) % qCnt;
		if (found)
		{
			Ptr<Packet> p = m_queues[qIndex]->Dequeue();
			m_bytesInQueueTotal -= p->GetSize();
			m_bytesInQueue[qIndex] -= p->GetSize();
			m_rrlast = qIndex;
			NS_LOG_LOGIC("Popped " << p);
			NS_LOG_LOGIC("Number bytes " << m_bytesInQueueTotal);
			return p;
		}
		NS_LOG_LOGIC("Nothing can be sent");
		return nullptr;
	}


	Ptr<Packet>
		BEgressQueue::DoDequeueNIC(bool paused[])
	{
		NS_LOG_FUNCTION(this);
		if (m_bytesInQueueTotal == 0)
		{
			NS_LOG_LOGIC("Queue empty");
			return nullptr;
		}
		bool found = false;
		uint32_t qIndex;
		for (qIndex = 1; qIndex <= qCnt; qIndex++)
		{
			if (!paused[(qIndex + m_rrlast) % qCnt] && m_queues[(qIndex + m_rrlast) % qCnt]->GetNPackets() > 0)
			{
				found = true;
				break;
			}
		}
		qIndex = (qIndex + m_rrlast) % qCnt;
		if (found)
		{
			Ptr<Packet> p = m_queues[qIndex]->Dequeue();
			m_bytesInQueueTotal -= p->GetSize();
			m_bytesInQueue[qIndex] -= p->GetSize();
			m_rrlast = qIndex;
			NS_LOG_LOGIC("Popped " << p);
			NS_LOG_LOGIC("Number bytes " << m_bytesInQueueTotal);
			m_qlast = qIndex;
			return p;
		}
		NS_LOG_LOGIC("Nothing can be sent");
		return nullptr;
	}


	Ptr<Packet>
		BEgressQueue::DoDequeueRR(bool paused[])
	{
		NS_LOG_FUNCTION(this);

		if (m_bytesInQueueTotal == 0)
		{
			NS_LOG_LOGIC("Queue empty");
			return nullptr;
		}
		bool found = false;
		uint32_t qIndex;

		if (m_queues[qCnt - 1]->GetNPackets() > 0)
		{
			found = true;
			qIndex = qCnt - 1;
		}
		else
		{
			for (qIndex = qCnt - 2; qIndex < qCnt; qIndex--)
			{
				if (m_bwsatisfied[qIndex].GetTimeStep() < Simulator::Now().GetTimeStep() && m_queues[qIndex]->GetNPackets() > 0)
				{
					found = true;
					break;
				}
			}
			if (!found)
			{
				for (qIndex = 1; qIndex <= qCnt; qIndex++)
				{
					if (!paused[(qIndex + m_rrlast) % qCnt] && m_queues[(qIndex + m_rrlast) % qCnt]->GetNPackets() > 0)
					{
						found = true;
						break;
					}
				}
				qIndex = (qIndex + m_rrlast) % qCnt;
			}
		}
		if (found)
		{
			Ptr<Packet> p = m_queues[qIndex]->Dequeue();
			m_bytesInQueueTotal -= p->GetSize();
			m_bytesInQueue[qIndex] -= p->GetSize();
			// ns-3.47: CalculateTxTime removed; use CalculateBitsTxTime(bits) -> Time
			m_bwsatisfied[qIndex] = m_bwsatisfied[qIndex] + m_minBW[qIndex].CalculateBitsTxTime(p->GetSize() * 8);
			if (Simulator::Now() > m_bwsatisfied[qIndex])
				m_bwsatisfied[qIndex] = Simulator::Now();
			if (qIndex != qCnt - 1)
			{
				m_rrlast = qIndex;
			}
			m_qlast = qIndex;
			NS_LOG_LOGIC("Popped " << p);
			NS_LOG_LOGIC("Number bytes " << m_bytesInQueueTotal);
			return p;
		}
		NS_LOG_LOGIC("Nothing can be sent");
		return nullptr;
	}

	Ptr<Packet>
		BEgressQueue::DoDequeueQCN(bool paused[], Time avail[], uint32_t m_findex_qindex_map[])
	{
		NS_LOG_FUNCTION(this);
		if (m_bytesInQueueTotal == 0)
		{
			NS_LOG_LOGIC("Queue empty");
			return nullptr;
		}
		bool found = false;
		uint32_t qIndex;
		if (m_queues[0]->GetNPackets() > 0)
		{
			found = true;
			qIndex = 0;
		}
		else
		{
			for (qIndex = 1; qIndex <= m_fcount; qIndex++)
			{
				if (!paused[m_findex_qindex_map[(qIndex + m_rrlast) % m_fcount]] && m_queues[(qIndex + m_rrlast) % m_fcount]->GetNPackets() > 0)
				{
					if (avail[(qIndex + m_rrlast) % m_fcount].GetTimeStep() > Simulator::Now().GetTimeStep())
						continue;
					found = true;
					break;
				}
			}
			qIndex = (qIndex + m_rrlast) % m_fcount;
		}
		if (found)
		{
			Ptr<Packet> p = m_queues[qIndex]->Dequeue();
			m_bytesInQueueTotal -= p->GetSize();
			m_bytesInQueue[qIndex] -= p->GetSize();
			if (qIndex != 0)
			{
				m_rrlast = qIndex;
			}
			m_qlast = qIndex;
			NS_LOG_LOGIC("Popped " << p);
			NS_LOG_LOGIC("Number bytes " << m_bytesInQueueTotal);
			return p;
		}
		NS_LOG_LOGIC("Nothing can be sent");
		return nullptr;
	}


	bool
		BEgressQueue::Enqueue(Ptr<Packet> p, uint32_t qIndex)
	{
		NS_LOG_FUNCTION(this << p);
		bool retval = DoEnqueue(p, qIndex);
		if (retval)
		{
			NS_LOG_LOGIC("m_traceEnqueue (p)");
			m_traceEnqueue(p);
			uint32_t size = p->GetSize();
			m_nBytes += size;
			m_nPackets++;
		}
		return retval;
	}

	Ptr<Packet>
		BEgressQueue::Dequeue(bool paused[])
	{
		NS_LOG_FUNCTION(this);
		Ptr<Packet> packet = DoDequeue(paused);
		if (packet != nullptr)
		{
			NS_ASSERT(m_nBytes >= packet->GetSize());
			NS_ASSERT(m_nPackets > 0);
			m_nBytes -= packet->GetSize();
			m_nPackets--;
			NS_LOG_LOGIC("m_traceDequeue (packet)");
			m_traceDequeue(packet);
		}
		return packet;
	}


	Ptr<Packet>
		BEgressQueue::DequeueNIC(bool paused[])
	{
		NS_LOG_FUNCTION(this);
		Ptr<Packet> packet = DoDequeueNIC(paused);
		if (packet != nullptr)
		{
			NS_ASSERT(m_nBytes >= packet->GetSize());
			NS_ASSERT(m_nPackets > 0);
			m_nBytes -= packet->GetSize();
			m_nPackets--;
			NS_LOG_LOGIC("m_traceDequeue (packet)");
			m_traceDequeue(packet);
		}
		return packet;
	}

	Ptr<Packet>
		BEgressQueue::DequeueRR(bool paused[])
	{
		NS_LOG_FUNCTION(this);
		Ptr<Packet> packet = DoDequeueRR(paused);
		if (packet != nullptr)
		{
			NS_ASSERT(m_nBytes >= packet->GetSize());
			NS_ASSERT(m_nPackets > 0);
			m_nBytes -= packet->GetSize();
			m_nPackets--;
			NS_LOG_LOGIC("m_traceDequeue (packet)");
			m_traceDequeue(packet);
		}
		return packet;
	}

	Ptr<Packet>
		BEgressQueue::DequeueQCN(bool paused[], Time avail[], uint32_t m_findex_qindex_map[])
	{
		NS_LOG_FUNCTION(this);
		Ptr<Packet> packet = DoDequeueQCN(paused, avail, m_findex_qindex_map);
		if (packet != nullptr)
		{
			NS_ASSERT(m_nBytes >= packet->GetSize());
			NS_ASSERT(m_nPackets > 0);
			m_nBytes -= packet->GetSize();
			m_nPackets--;
			NS_LOG_LOGIC("m_traceDequeue (packet)");
			m_traceDequeue(packet);
		}
		return packet;
	}

	uint32_t
		BEgressQueue::GetNBytes(uint32_t qIndex) const
	{
		return m_bytesInQueue[qIndex];
	}

	uint32_t
		BEgressQueue::GetNBytesTotal() const
	{
		return m_bytesInQueueTotal;
	}

	uint32_t
		BEgressQueue::GetLastQueue()
	{
		return m_qlast;
	}

	void
		BEgressQueue::RecoverQueue(Ptr<DropTailQueue<Packet>> buffer, uint32_t i)
	{
		Ptr<Packet> packet;
		Ptr<DropTailQueue<Packet>> tmp = CreateObject<DropTailQueue<Packet>>();
		while (!m_queues[i]->IsEmpty())
		{
			packet = m_queues[i]->Dequeue();
			m_bytesInQueue[i] -= packet->GetSize();
			m_bytesInQueueTotal -= packet->GetSize();
		}
		while (!buffer->IsEmpty())
		{
			packet = buffer->Dequeue();
			tmp->Enqueue(packet->Copy());
			m_queues[i]->Enqueue(packet->Copy());
			m_bytesInQueue[i] += packet->GetSize();
			m_bytesInQueueTotal += packet->GetSize();
		}
		while (!tmp->IsEmpty())
		{
			buffer->Enqueue(tmp->Dequeue()->Copy());
		}
	}

} // namespace ns3
