#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_idf_version.h>

#include "telemetry_packet.h"

#ifndef AP_SSID
#define AP_SSID "ESPNow-Live"
#endif

#ifndef AP_PASSWORD
#define AP_PASSWORD "espnow123"
#endif

#ifndef ESPNOW_CHANNEL
#define ESPNOW_CHANNEL 1
#endif

struct ClientSlot {
  WiFiClient client;
  bool active = false;
};

struct LastReading {
  TelemetryPacket packet = {};
  uint8_t mac[6] = {};
  int8_t rxRssi = 0;
  uint32_t gatewayRxMs = 0;
  uint32_t receivedCount = 0;
};

static constexpr uint8_t kMaxSseClients = 4;
static constexpr uint16_t kDashboardPort = 80;
static constexpr uint16_t kSsePort = 81;

WebServer server(kDashboardPort);
WiFiServer eventsServer(kSsePort);
ClientSlot sseClients[kMaxSseClients];
LastReading lastReading;
volatile bool hasNewReading = false;
portMUX_TYPE readingMux = portMUX_INITIALIZER_UNLOCKED;

static const char dashboardHtml[] PROGMEM = R"HTML(
<!doctype html>
<html lang="en">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width,initial-scale=1">
  <title>ESP-NOW Live Dashboard</title>
  <style>
    :root{font-family:Inter,system-ui,-apple-system,BlinkMacSystemFont,"Segoe UI",sans-serif;color:#152033;background:#edf3f8}
    *{box-sizing:border-box} body{margin:0;min-height:100vh;background:linear-gradient(135deg,rgba(25,118,210,.12),transparent 32%),linear-gradient(225deg,rgba(0,150,136,.14),transparent 30%),#edf3f8}
    main{width:min(1120px,calc(100% - 28px));margin:0 auto;padding:28px 0 42px}
    header{display:flex;align-items:flex-start;justify-content:space-between;gap:18px;margin-bottom:22px}
    h1{margin:0;font-size:clamp(2rem,5vw,3.2rem);line-height:1} p{margin:8px 0 0;color:#59677a}
    .pill{display:inline-flex;align-items:center;gap:9px;border:1px solid #c8d3df;border-radius:999px;background:#fff;padding:9px 13px;font-weight:700;color:#445268}
    .dot{width:10px;height:10px;border-radius:50%;background:#d14343}.dot.on{background:#16a06a}
    .grid{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:16px}
    .card{border:1px solid #c9d4e2;border-radius:8px;background:rgba(255,255,255,.92);box-shadow:0 18px 44px rgba(19,34,58,.13);padding:18px}
    .wide{grid-column:1/-1}.label{margin:0 0 5px;color:#667589;font-size:.74rem;font-weight:800;text-transform:uppercase}
    .value{font-size:2.1rem;font-weight:850;line-height:1}.unit{font-size:.9rem;color:#667589;font-weight:700;margin-left:4px}
    .meta{display:grid;grid-template-columns:repeat(4,minmax(0,1fr));gap:12px}.meta .card{box-shadow:none}
    canvas{width:100%;height:260px;display:block}.mono{font-family:"SFMono-Regular",Consolas,monospace}
    @media(max-width:760px){header{flex-direction:column}.grid,.meta{grid-template-columns:1fr}.wide{grid-column:auto}}
  </style>
</head>
<body>
  <main>
    <header>
      <div>
        <h1>ESP-NOW Live Dashboard</h1>
        <p>Connect to this ESP32 AP and watch ESP-NOW telemetry arrive in real time.</p>
      </div>
      <div class="pill"><span id="dot" class="dot"></span><span id="status">connecting</span></div>
    </header>
    <section class="grid">
      <article class="card"><p class="label">Node</p><div id="node" class="value mono">--</div></article>
      <article class="card"><p class="label">Gateway age</p><div class="value"><span id="age">--</span><span class="unit">ms</span></div></article>
      <article class="card"><p class="label">Temperature</p><div class="value"><span id="temp">--</span><span class="unit">C</span></div></article>
      <article class="card"><p class="label">Battery</p><div class="value"><span id="bat">--</span><span class="unit">V</span></div></article>
      <article class="card wide">
        <p class="label">Live temperature feed</p>
        <canvas id="chart" width="1000" height="260"></canvas>
      </article>
      <div class="meta wide">
        <article class="card"><p class="label">Sequence</p><div id="seq" class="value">--</div></article>
        <article class="card"><p class="label">ESP-NOW RSSI</p><div class="value"><span id="rssi">--</span><span class="unit">dBm</span></div></article>
        <article class="card"><p class="label">Light</p><div id="light" class="value">--</div></article>
        <article class="card"><p class="label">Packets</p><div id="count" class="value">--</div></article>
      </div>
    </section>
  </main>
  <script>
    const $ = id => document.getElementById(id);
    const points = [];
    const canvas = $("chart");
    const ctx = canvas.getContext("2d");
    let lastAt = 0;

    function draw() {
      const w = canvas.width, h = canvas.height;
      ctx.clearRect(0, 0, w, h);
      ctx.strokeStyle = "#c9d4e2";
      ctx.lineWidth = 1;
      for (let i = 0; i < 5; i++) {
        const y = 22 + i * ((h - 44) / 4);
        ctx.beginPath(); ctx.moveTo(0, y); ctx.lineTo(w, y); ctx.stroke();
      }
      const now = Date.now();
      while (points.length && now - points[0].t > 30000) points.shift();
      if (points.length < 2) return;
      const minT = now - 30000, maxT = now;
      const values = points.map(p => p.v);
      const minV = Math.min(...values, 15), maxV = Math.max(...values, 40);
      const span = Math.max(1, maxV - minV);
      ctx.strokeStyle = "#d14343";
      ctx.lineWidth = 3;
      ctx.beginPath();
      points.forEach((p, i) => {
        const x = ((p.t - minT) / (maxT - minT)) * w;
        const y = h - 18 - ((p.v - minV) / span) * (h - 40);
        if (i === 0) ctx.moveTo(x, y); else ctx.lineTo(x, y);
      });
      ctx.stroke();
    }

    setInterval(() => {
      if (lastAt) $("age").textContent = Date.now() - lastAt;
      draw();
    }, 100);

    const source = new EventSource("http://" + location.hostname + ":81/events");
    source.onopen = () => { $("status").textContent = "live"; $("dot").classList.add("on"); };
    source.onerror = () => { $("status").textContent = "reconnecting"; $("dot").classList.remove("on"); };
    source.onmessage = event => {
      const data = JSON.parse(event.data);
      lastAt = Date.now();
      $("node").textContent = data.nodeId;
      $("temp").textContent = data.temperatureC.toFixed(1);
      $("bat").textContent = data.batteryV.toFixed(2);
      $("seq").textContent = data.sequence;
      $("rssi").textContent = data.rxRssi;
      $("light").textContent = data.lightRaw;
      $("count").textContent = data.receivedCount;
      points.push({ t: lastAt, v: data.temperatureC });
      draw();
    };
  </script>
</body>
</html>
)HTML";

static String macToString(const uint8_t mac[6]) {
  char out[18];
  snprintf(out, sizeof(out), "%02X:%02X:%02X:%02X:%02X:%02X",
           mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  return String(out);
}

static String readingToJson(const LastReading &reading) {
  const TelemetryPacket &p = reading.packet;
  String json;
  json.reserve(260);
  json += "{";
  json += "\"nodeId\":\"" + String(p.nodeId) + "\",";
  json += "\"mac\":\"" + macToString(reading.mac) + "\",";
  json += "\"sequence\":" + String(p.sequence) + ",";
  json += "\"nodeUptimeMs\":" + String(p.uptimeMs) + ",";
  json += "\"gatewayRxMs\":" + String(reading.gatewayRxMs) + ",";
  json += "\"rxRssi\":" + String(reading.rxRssi) + ",";
  json += "\"temperatureC\":" + String(p.temperatureC, 2) + ",";
  json += "\"batteryV\":" + String(p.batteryV, 3) + ",";
  json += "\"lightRaw\":" + String(p.lightRaw) + ",";
  json += "\"buttonCount\":" + String(p.buttonCount) + ",";
  json += "\"receivedCount\":" + String(reading.receivedCount);
  json += "}";
  return json;
}

static void sendSseHeaders(WiFiClient &client) {
  client.print(
      "HTTP/1.1 200 OK\r\n"
      "Content-Type: text/event-stream\r\n"
      "Cache-Control: no-cache\r\n"
      "Connection: keep-alive\r\n"
      "Access-Control-Allow-Origin: *\r\n\r\n");
  client.print(": connected\n\n");
}

static void acceptSseClients() {
  WiFiClient next = eventsServer.accept();
  if (!next) return;

  uint32_t start = millis();
  while (next.connected() && millis() - start < 250) {
    if (next.available()) {
      String line = next.readStringUntil('\n');
      if (line == "\r") break;
    }
    delay(1);
  }

  for (auto &slot : sseClients) {
    if (!slot.active || !slot.client.connected()) {
      slot.client.stop();
      slot.client = next;
      slot.active = true;
      sendSseHeaders(slot.client);
      return;
    }
  }

  next.print("HTTP/1.1 503 Service Unavailable\r\nConnection: close\r\n\r\n");
  next.stop();
}

static void broadcastReading(const String &json) {
  for (auto &slot : sseClients) {
    if (!slot.active) continue;
    if (!slot.client.connected()) {
      slot.client.stop();
      slot.active = false;
      continue;
    }
    slot.client.print("data: ");
    slot.client.print(json);
    slot.client.print("\n\n");
  }
}

static void handleRoot() {
  server.send_P(200, "text/html", dashboardHtml);
}

static void handleHealth() {
  server.send(200, "application/json", "{\"ok\":true}");
}

static void handleLatest() {
  LastReading copy;
  portENTER_CRITICAL(&readingMux);
  copy = lastReading;
  portEXIT_CRITICAL(&readingMux);

  if (!isValidTelemetryPacket(copy.packet)) {
    server.send(404, "application/json", "{\"error\":\"no_reading_yet\"}");
    return;
  }
  server.send(200, "application/json", readingToJson(copy));
}

#if ESP_IDF_VERSION_MAJOR >= 5
static void onEspNowReceive(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  if (!info || len != sizeof(TelemetryPacket)) return;
  TelemetryPacket packet;
  memcpy(&packet, data, sizeof(packet));
  if (!isValidTelemetryPacket(packet)) return;

  portENTER_CRITICAL_ISR(&readingMux);
  lastReading.packet = packet;
  memcpy(lastReading.mac, info->src_addr, 6);
  lastReading.rxRssi = info->rx_ctrl ? info->rx_ctrl->rssi : 0;
  lastReading.gatewayRxMs = millis();
  lastReading.receivedCount += 1;
  hasNewReading = true;
  portEXIT_CRITICAL_ISR(&readingMux);
}
#else
static void onEspNowReceive(const uint8_t *mac, const uint8_t *data, int len) {
  if (!mac || len != sizeof(TelemetryPacket)) return;
  TelemetryPacket packet;
  memcpy(&packet, data, sizeof(packet));
  if (!isValidTelemetryPacket(packet)) return;

  portENTER_CRITICAL_ISR(&readingMux);
  lastReading.packet = packet;
  memcpy(lastReading.mac, mac, 6);
  lastReading.rxRssi = packet.rssi;
  lastReading.gatewayRxMs = millis();
  lastReading.receivedCount += 1;
  hasNewReading = true;
  portEXIT_CRITICAL_ISR(&readingMux);
}
#endif

static void setupWifiAp() {
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(AP_SSID, AP_PASSWORD, ESPNOW_CHANNEL, 0, 4);
  esp_wifi_set_channel(ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE);
  Serial.printf("AP SSID: %s\n", AP_SSID);
  Serial.printf("AP IP: %s\n", WiFi.softAPIP().toString().c_str());
  Serial.printf("ESP-NOW channel: %d\n", ESPNOW_CHANNEL);
  Serial.printf("Gateway STA MAC: %s\n", WiFi.macAddress().c_str());
}

static void setupEspNow() {
  if (esp_now_init() != ESP_OK) {
    Serial.println("ESP-NOW init failed");
    ESP.restart();
  }
  esp_now_register_recv_cb(onEspNowReceive);
}

void setup() {
  Serial.begin(115200);
  delay(200);
  setupWifiAp();
  setupEspNow();

  server.on("/", handleRoot);
  server.on("/health", handleHealth);
  server.on("/api/latest", handleLatest);
  server.begin();
  eventsServer.begin();
  eventsServer.setNoDelay(true);

  Serial.println("Dashboard: http://192.168.4.1");
  Serial.println("SSE feed:  http://192.168.4.1:81/events");
}

void loop() {
  server.handleClient();
  acceptSseClients();

  if (hasNewReading) {
    LastReading copy;
    portENTER_CRITICAL(&readingMux);
    copy = lastReading;
    hasNewReading = false;
    portEXIT_CRITICAL(&readingMux);
    broadcastReading(readingToJson(copy));
  }
}
