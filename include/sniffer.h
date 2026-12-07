#pragma once
#include <stdint.h>

#include "driver/twai.h"

struct CanIdStat {
  uint32_t id = 0;
  bool extended = false;
  uint32_t count = 0;
  uint32_t lastMs = 0;
  uint32_t periodMs = 0;  // zuletzt gemessener Abstand
  uint8_t dlc = 0;
  uint8_t lastData[8] = {0};
  uint32_t changes = 0;   // wie oft sich die Nutzdaten geaendert haben
};

// Sammelt alle gesehenen IDs mit Periode und Aenderungsrate. Genau diese
// Tabelle ist die Grundlage, um spaeter Signale zu identifizieren.
class Sniffer {
 public:
  enum : uint8_t { kMaxIds = 48 };

  void reset();
  void feed(const twai_message_t &msg, uint32_t nowMs);
  void printTable() const;

  uint32_t frames() const { return frames_; }
  uint8_t idCount() const { return count_; }

 private:
  CanIdStat stats_[kMaxIds];
  uint8_t count_ = 0;
  uint32_t frames_ = 0;
};
