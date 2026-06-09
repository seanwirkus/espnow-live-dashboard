#pragma once

#include <Arduino.h>

static constexpr uint32_t kTelemetryMagic = 0x45534E57; // ESNW
static constexpr uint8_t kTelemetryVersion = 1;
static constexpr size_t kNodeIdSize = 16;

struct __attribute__((packed)) TelemetryPacket {
  uint32_t magic;
  uint8_t version;
  char nodeId[kNodeIdSize];
  uint32_t sequence;
  uint32_t uptimeMs;
  int16_t rssi;
  float temperatureC;
  float batteryV;
  uint16_t lightRaw;
  uint16_t buttonCount;
};

inline void writeNodeId(char (&target)[kNodeIdSize], const char *source) {
  memset(target, 0, kNodeIdSize);
  strncpy(target, source, kNodeIdSize - 1);
}

inline bool isValidTelemetryPacket(const TelemetryPacket &packet) {
  return packet.magic == kTelemetryMagic && packet.version == kTelemetryVersion;
}
