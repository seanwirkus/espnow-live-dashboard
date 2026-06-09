# ESP-NOW Live AP Dashboard

Two-firmware ESP32 PlatformIO project:

- `gateway`: creates a local WiFi access point, receives ESP-NOW telemetry, and serves a live browser dashboard.
- `node`: sends low-latency ESP-NOW telemetry packets to the gateway.

The browser never needs internet access. Connect to the ESP32 gateway AP and open the dashboard locally.

## Hardware

- 2 ESP32 development boards.
- One board flashed as `gateway`.
- One or more boards flashed as `node`.

Default node inputs:

- GPIO `34`: analog light reading.
- GPIO `0`: button count input using internal pull-up.

The temperature and battery fields are simulated so the dashboard works without extra sensors.

## Install

Install PlatformIO, then from this folder:

```bash
cd espnow-live-dashboard
pio run
```

## Flash Gateway

```bash
pio run -e gateway -t upload
pio device monitor -e gateway
```

Gateway defaults:

- AP SSID: `ESPNow-Live`
- AP password: `espnow123`
- Dashboard: `http://192.168.4.1`
- Health check: `http://192.168.4.1/health`
- Latest JSON: `http://192.168.4.1/api/latest`
- Live EventSource feed: `http://192.168.4.1:81/events`
- ESP-NOW channel: `1`

## Flash Node

```bash
pio run -e node -t upload
pio device monitor -e node
```

The node sends broadcast ESP-NOW packets every `50 ms` by default.

## Use The Dashboard

1. Power the gateway ESP32.
2. Join the WiFi network `ESPNow-Live` from a phone or laptop.
3. Open `http://192.168.4.1`.
4. Power the node ESP32.
5. Watch telemetry update live.

## Configuration

Edit `platformio.ini` build flags.

Gateway:

```ini
-DAP_SSID=\"ESPNow-Live\"
-DAP_PASSWORD=\"espnow123\"
-DESPNOW_CHANNEL=1
```

Node:

```ini
-DNODE_ID=\"node-1\"
-DESPNOW_CHANNEL=1
```

Optional node send interval:

```ini
-DSEND_INTERVAL_MS=20
```

Keep the gateway and every node on the same `ESPNOW_CHANNEL`. ESP-NOW and the AP share the same 2.4 GHz radio.

## Architecture

```text
ESP32 node(s)
  -> ESP-NOW broadcast telemetry
  -> ESP32 gateway on fixed channel
  -> WiFi AP dashboard
  -> Browser EventSource live feed
```

The gateway uses:

- `WiFi.softAP()` for the local dashboard network.
- `esp_now_register_recv_cb()` for telemetry ingest.
- `WebServer` on port `80` for the dashboard and JSON API.
- `WiFiServer` on port `81` for a low-overhead Server-Sent Events stream.

## Latency Notes

Literal zero latency is not possible. The goal here is low practical latency:

- Node send interval defaults to `50 ms`.
- ESP-NOW avoids WiFi association and TCP overhead between ESP32 boards.
- The browser gets pushed updates through EventSource instead of polling.
- Dashboard age is measured from browser receipt time and displayed in milliseconds.

For lower latency:

- Lower `SEND_INTERVAL_MS`, for example `20`.
- Keep the browser close to the gateway AP.
- Use a quiet WiFi channel.
- Avoid heavy serial logging in tight loops.
- Power the ESP32 boards from stable supplies.

For higher reliability:

- Use a 50-100 ms send interval instead of pushing faster than the dashboard needs.
- Add sequence-gap detection and packet-loss display.
- Replace broadcast with registered peer MACs if you need tighter control.

## Packet Format

The packet is defined in `include/telemetry_packet.h`:

```cpp
struct TelemetryPacket {
  uint32_t magic;
  uint8_t version;
  char nodeId[16];
  uint32_t sequence;
  uint32_t uptimeMs;
  int16_t rssi;
  float temperatureC;
  float batteryV;
  uint16_t lightRaw;
  uint16_t buttonCount;
};
```

## Limitations

- This is a telemetry dashboard, not a camera video streamer.
- The gateway currently displays the most recent packet stream; it can receive multiple nodes, but the dashboard view is intentionally minimal.
- ESP-NOW and AP mode must share one channel.
- Browser rendering and WiFi AP delivery add unavoidable latency after the ESP-NOW hop.

## Stretch Goals

- Multi-node cards with per-node charts.
- Packet-loss and jitter metrics.
- Binary WebSocket dashboard transport.
- Real sensor drivers for BME280, MAX30102, IMU, or battery ADC calibration.
- Peer registration UI showing gateway MAC and known nodes.
