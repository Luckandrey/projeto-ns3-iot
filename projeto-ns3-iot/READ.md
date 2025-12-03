# Projeto NS-3 – Rede IoT Wi-Fi

Simulação de uma rede IoT com 30 sensores e 1 sink usando Wi-Fi 802.11n no NS-3.

## Como rodar

1. Copiar `projeto-iot-wifi.cc` para a pasta `scratch/` do ns-3.
2. Na raiz do ns-3, executar:

   ./ns3 run "projeto-iot-wifi --txPower=10 --interval=0.5"
