/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
/*
 * Copyright (c) 2009 INRIA
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation;
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 *
 * Author: Mathieu Lacage <mathieu.lacage@sophia.inria.fr>
 */

#include "ns3/assert.h"
#include "ns3/log.h"
#include "ns3/header.h"
#include "ns3/simulator.h"
#include "seq-ts-header.h"

NS_LOG_COMPONENT_DEFINE ("RdmaSeqTsHeader");

namespace ns3 {

NS_OBJECT_ENSURE_REGISTERED (RdmaSeqTsHeader);

RdmaSeqTsHeader::RdmaSeqTsHeader ()
  : m_seq (0),
    m_ts (Simulator::Now ().GetTimeStep ())
{
}

void
RdmaSeqTsHeader::SetSeq (uint32_t seq)
{
  m_seq = seq;
}
uint32_t
RdmaSeqTsHeader::GetSeq (void) const
{
  return m_seq;
}

void
RdmaSeqTsHeader::SetPG (uint16_t pg)
{
  m_pg = pg;
}
uint16_t
RdmaSeqTsHeader::GetPG (void) const
{
  return m_pg;
}

Time
RdmaSeqTsHeader::GetTs (void) const
{
  return TimeStep (m_ts);
}

TypeId
RdmaSeqTsHeader::GetTypeId (void)
{
  static TypeId tid = TypeId ("ns3::RdmaSeqTsHeader")
    .SetParent<Header> ()
    .AddConstructor<RdmaSeqTsHeader> ()
  ;
  return tid;
}
TypeId
RdmaSeqTsHeader::GetInstanceTypeId (void) const
{
  return GetTypeId ();
}
void
RdmaSeqTsHeader::Print (std::ostream &os) const
{
  os << m_seq << " " << m_pg;
}
uint32_t
RdmaSeqTsHeader::GetSerializedSize (void) const
{
  return 14;
}

void
RdmaSeqTsHeader::Serialize (Buffer::Iterator start) const
{
  Buffer::Iterator i = start;
  i.WriteHtonU32 (m_seq);
  i.WriteHtonU64 (m_ts);
  i.WriteHtonU16 (m_pg);
}
uint32_t
RdmaSeqTsHeader::Deserialize (Buffer::Iterator start)
{
  Buffer::Iterator i = start;
  m_seq = i.ReadNtohU32 ();
  m_ts =  i.ReadNtohU64 ();
  m_pg =  i.ReadNtohU16 ();
  return GetSerializedSize ();
}

} // namespace ns3
