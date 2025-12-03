#include "ns3/core-module.h"
#include "ns3/network-module.h"
#include "ns3/mobility-module.h"
#include "ns3/internet-module.h"
#include "ns3/wifi-module.h"
#include "ns3/yans-wifi-helper.h"
#include "ns3/applications-module.h"
#include "ns3/flow-monitor-module.h"

using namespace ns3;

NS_LOG_COMPONENT_DEFINE ("ProjetoIoTWifi");

int
main (int argc, char *argv[])
{
  uint32_t nSensors = 30;   // entre 20 e 40 (escolhi 30)
  double simTime = 30.0;    // duração mínima 30 s
  double interval = 0.5;    // intervalo entre pacotes (s) – vamos variar
  double txPower = 10.0;    // potência de transmissão (dBm) – vamos variar

  CommandLine cmd;
  cmd.AddValue ("interval", "Tempo entre pacotes (s)", interval);
  cmd.AddValue ("txPower", "Potencia de transmissao (dBm)", txPower);
  cmd.Parse (argc, argv);

  // 1) Cria nós: sensores + sink
  NodeContainer sensorNodes;
  sensorNodes.Create (nSensors);
  NodeContainer sinkNode;
  sinkNode.Create (1);

  NodeContainer allNodes;
  allNodes.Add (sensorNodes);
  allNodes.Add (sinkNode);

  // 2) Mobilidade: área 50x50 m, sensores aleatórios, sink no centro
  MobilityHelper mobility;

  Ptr<ListPositionAllocator> positionAlloc = CreateObject<ListPositionAllocator> ();
  Ptr<UniformRandomVariable> randX = CreateObject<UniformRandomVariable> ();
  Ptr<UniformRandomVariable> randY = CreateObject<UniformRandomVariable> ();

  // Área pequena pra garantir cobertura (0 a 50m)
  randX->SetAttribute ("Min", DoubleValue (0.0));
  randX->SetAttribute ("Max", DoubleValue (50.0));
  randY->SetAttribute ("Min", DoubleValue (0.0));
  randY->SetAttribute ("Max", DoubleValue (50.0));

  // Sensores em posições aleatórias
  for (uint32_t i = 0; i < nSensors; ++i)
    {
      double x = randX->GetValue ();
      double y = randY->GetValue ();
      positionAlloc->Add (Vector (x, y, 0.0));
    }

  // Sink no centro da área
  positionAlloc->Add (Vector (25.0, 25.0, 0.0));

  mobility.SetPositionAllocator (positionAlloc);
  mobility.SetMobilityModel ("ns3::ConstantPositionMobilityModel");
  mobility.Install (allNodes);

  // 3) Canal e propagação – Wi-Fi 802.11n com LogDistance
  WifiHelper wifi;
  wifi.SetStandard (WIFI_STANDARD_80211n);

  YansWifiChannelHelper channel;
  channel.SetPropagationDelay ("ns3::ConstantSpeedPropagationDelayModel");
  channel.AddPropagationLoss ("ns3::LogDistancePropagationLossModel",
                              "Exponent", DoubleValue (3.0)); // ambiente urbano

  YansWifiPhyHelper phy;
  phy.SetChannel (channel.Create ());
  phy.Set ("TxPowerStart", DoubleValue (txPower));
  phy.Set ("TxPowerEnd",   DoubleValue (txPower));

  WifiMacHelper mac;
  Ssid ssid = Ssid ("IoT-Wifi");

  // sensores = estações (STA)
  NetDeviceContainer sensorDevices;
  mac.SetType ("ns3::StaWifiMac",
               "Ssid", SsidValue (ssid),
               "ActiveProbing", BooleanValue (false));
  sensorDevices = wifi.Install (phy, mac, sensorNodes);

  // sink = AP
  NetDeviceContainer sinkDevice;
  mac.SetType ("ns3::ApWifiMac",
               "Ssid", SsidValue (ssid));
  sinkDevice = wifi.Install (phy, mac, sinkNode);

  // 4) Pilha de Internet
  InternetStackHelper stack;
  stack.Install (allNodes);

  Ipv4AddressHelper address;
  address.SetBase ("10.1.1.0", "255.255.255.0");
  Ipv4InterfaceContainer sensorIfs = address.Assign (sensorDevices);
  Ipv4InterfaceContainer sinkIf = address.Assign (sinkDevice);

  Ipv4Address sinkAddr = sinkIf.GetAddress (0);

  // 5) Aplicações UDP: sensores -> sink
  uint16_t port = 5000;

  // servidor UDP no sink
  UdpServerHelper server (port);
  ApplicationContainer serverApp = server.Install (sinkNode.Get (0));
  serverApp.Start (Seconds (0.0));
  serverApp.Stop (Seconds (simTime));

  // clientes nos sensores
  for (uint32_t i = 0; i < nSensors; ++i)
    {
      UdpClientHelper client (sinkAddr, port);
      client.SetAttribute ("MaxPackets", UintegerValue (0xFFFFFFFF));
      client.SetAttribute ("Interval", TimeValue (Seconds (interval)));
      client.SetAttribute ("PacketSize", UintegerValue (64)); // bytes

      ApplicationContainer clientApp = client.Install (sensorNodes.Get (i));
      clientApp.Start (Seconds (1.0 + i * 0.01)); // um pequeno offset pra cada nó
      clientApp.Stop (Seconds (simTime));
    }

  // 6) FlowMonitor para coletar métricas
  FlowMonitorHelper flowmonHelper;
  Ptr<FlowMonitor> monitor = flowmonHelper.InstallAll ();

  Simulator::Stop (Seconds (simTime));
  Simulator::Run ();

  monitor->CheckForLostPackets ();

  std::map<FlowId, FlowMonitor::FlowStats> stats = monitor->GetFlowStats ();
  Ptr<Ipv4FlowClassifier> classifier =
      DynamicCast<Ipv4FlowClassifier> (flowmonHelper.GetClassifier ());

  uint32_t totalTxPackets = 0;
  uint32_t totalRxPackets = 0;
  uint64_t totalRxBytes   = 0;
  double   totalDelay     = 0.0;

  for (auto const &flow : stats)
    {
      Ipv4FlowClassifier::FiveTuple t = classifier->FindFlow (flow.first);

      if (t.destinationPort == port)
        {
          totalTxPackets += flow.second.txPackets;
          totalRxPackets += flow.second.rxPackets;
          totalRxBytes   += flow.second.rxBytes;
          totalDelay     += flow.second.delaySum.GetSeconds ();
        }
    }

  double pdr = (totalTxPackets > 0) ? (double) totalRxPackets / totalTxPackets : 0.0;
  double avgDelay = (totalRxPackets > 0) ? totalDelay / totalRxPackets : 0.0;
  double throughput = (simTime > 0) ?
                      (totalRxBytes * 8.0 / simTime) / 1000.0 : 0.0; // kbps

  std::cout << "===== RESULTADOS =====" << std::endl;
  std::cout << "TxPackets=" << totalTxPackets
            << " RxPackets=" << totalRxPackets << std::endl;
  std::cout << "PDR=" << pdr << std::endl;
  std::cout << "AvgDelay(s)=" << avgDelay << std::endl;
  std::cout << "Throughput(kbps)=" << throughput << std::endl;

  Simulator::Destroy ();
  return 0;
}

