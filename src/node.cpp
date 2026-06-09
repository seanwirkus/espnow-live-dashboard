#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>

#include "telemetry_packet.h"

#ifndef NODE_ID
#define NODE_ID "node-1"
#endif

#ifndef ESPNOW_CHANNEL
#define ESPNOW_CHANNEL 1
#endif

#ifndef SEND_INTERVAL_MS
#define SEND_INTERVAL_MS 50
#endif

static constexpr uint8_t kBroadcastPeer[] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
static constexpr uint8_t kLightPin = 34;
static constexpr uint8_t kButtonPin = 0;

uint32_t sequenceNumber = 0;
uint16_t buttonCount = 0;
bool lastButtonState = true;
uint32_t lastSendMs = 0;

static void setupEspNow() {
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  esp_wifi_set_channel(ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE);

  if (esp_now_init() != ESP_OK) {
    Serial.println("ESP-NOW init failed");
    ESP.restart();
  }

  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, kBroadcastPeer, sizeof(kBroadcastPeer));
  peer.channel = ESPNOW_CHANNEL;
  peer.encrypt = false;

  if (!esp_now_is_peer_exist(kBroadcastPeer)) {
    esp_err_t err = esp_now_add_peer(&peer);
    if (err != ESP_OK) {
      Serial.printf("Failed to add broadcast peer: %d\n", err);
      ESP.restart();
    }
  }
}

static float readTemperatureC() {
  const float phase = millis() / 2500.0f;
  return 24.0f + sinf(phase) * 2.5f + random(-20, 21) / 20.0f;
}

static float readBatteryV() {
  return 4.05f - min(millis() / 3600000.0f, 0.45f);
}

static void pollButton() {
  bool current = digitalRead(kButtonPin);
  if (lastButtonState && !current) {
    buttonCount += 1;
  }
  lastButtonState = current;
}

static void sendTelemetry() {
  TelemetryPacket packet = {};
  packet.magic = kTelemetryMagic;
  packet.version = kTelemetryVersion;
  writeNodeId(packet.nodeId, NODE_ID);
  packet.sequence = sequenceNumber++;
  packet.uptimeMs = millis();
  packet.rssi = WiFi.RSSI();
  packet.temperatureC = readTemperatureC();
  packet.batteryV = readBatteryV();
  packet.lightRaw = analogRead(kLightPin);
  packet.buttonCount = buttonCount;

  esp_err_t result = esp_now_send(kBroadcastPeer, reinterpret_cast<uint8_t *>(&packet), sizeof(packet));
  if (result != ESP_OK) {
    Serial.printf("ESP-NOW send failed: %d\n", result);
  }
}

void setup() {
  Serial.begin(115200);
  delay(200);
  pinMode(kButtonPin, INPUT_PULLUP);
  analogReadResolution(12);
  randomSeed(esp_random());
  setupEspNow();

  Serial.printf("Node ID: %s\n", NODE_ID);
  Serial.printf("STA MAC: %s\n", WiFi.macAddress().c_str());
  Serial.printf("ESP-NOW channel: %d\n", ESPNOW_CHANNEL);
  Serial.printf("Send interval: %d ms\n", SEND_INTERVAL_MS);
}

void loop() {
  pollButton();
  uint32_t now = millis();
  if (now - lastSendMs >= SEND_INTERVAL_MS) {
    lastSendMs = now;
    sendTelemetry();
  }
}
