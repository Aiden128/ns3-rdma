/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
/*
 * ns-3.47 port of qbb-helper.h
 * MPI/remote-channel path guarded with NS3_MPI.
 */
#ifndef QBB_HELPER_H
#define QBB_HELPER_H

#include <string>
#include "ns3/object-factory.h"
#include "ns3/net-device-container.h"
#include "ns3/node-container.h"
#include "ns3/trace-helper.h"

namespace ns3 {

class NetDevice;
class Node;

class QbbHelper : public PcapHelperForDevice, public AsciiTraceHelperForDevice
{
public:
  QbbHelper ();
  virtual ~QbbHelper () {}

  void SetQueue (std::string type,
                 std::string n1 = "", const AttributeValue &v1 = EmptyAttributeValue (),
                 std::string n2 = "", const AttributeValue &v2 = EmptyAttributeValue (),
                 std::string n3 = "", const AttributeValue &v3 = EmptyAttributeValue (),
                 std::string n4 = "", const AttributeValue &v4 = EmptyAttributeValue ());

  void SetDeviceAttribute (std::string name, const AttributeValue &value);
  void SetChannelAttribute (std::string name, const AttributeValue &value);

  NetDeviceContainer Install (NodeContainer c);
  NetDeviceContainer Install (Ptr<Node> a, Ptr<Node> b);
  NetDeviceContainer Install (Ptr<Node> a, std::string bName);
  NetDeviceContainer Install (std::string aName, Ptr<Node> b);
  NetDeviceContainer Install (std::string aName, std::string bName);

private:
  virtual void EnablePcapInternal (std::string prefix, Ptr<NetDevice> nd, bool promiscuous, bool explicitFilename);
  virtual void EnableAsciiInternal (Ptr<OutputStreamWrapper> stream, std::string prefix,
                                    Ptr<NetDevice> nd, bool explicitFilename);

  ObjectFactory m_queueFactory;
  ObjectFactory m_channelFactory;
  ObjectFactory m_deviceFactory;
#ifdef NS3_MPI
  ObjectFactory m_remoteChannelFactory;
#endif
};

} // namespace ns3

#endif /* QBB_HELPER_H */
