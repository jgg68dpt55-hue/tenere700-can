#include "sniffer.h"

#include <Arduino.h>
#include <string.h>

void Sniffer::reset() {
  for (uint8_t i = 0; i < kMaxIds; i++) stats_[i] = CanIdStat();
  count_ = 0;
  frames_ = 0;
}

void Sniffer::feed(const twai_message_t &msg, uint32_t nowMs) {
  frames_++;

  CanIdStat *s = nullptr;
  for (uint8_t i = 0; i < count_; i++) {
    if (stats_[i].id == msg.identifier &&
        stats_[i].extended == (msg.extd != 0)) {
      s = &stats_[i];
      break;
    }
  }

  if (s == nullptr) {
    if (count_ >= kMaxIds) return;
    s = &stats_[count_++];
    *s = CanIdStat();
    s->id = msg.identifier;
    s->extended = msg.extd != 0;
    s->lastMs = nowMs;
  } else {
    s->periodMs = nowMs - s->lastMs;
    s->lastMs = nowMs;
  }

  if (msg.data_length_code != s->dlc ||
      memcmp(s->lastData, msg.data, msg.data_length_code) != 0) {
    s->changes++;
    s->dlc = msg.data_length_code;
    memcpy(s->lastData, msg.data, msg.data_length_code);
  }

  s->count++;
}

void Sniffer::printTable() const {
  Serial.printf("\n%lu Frames, %u IDs\n", (unsigned long)frames_, (unsigned)count_);
  Serial.println("  ID          Anzahl   Periode  DLC   Aend.  Daten");

  for (uint8_t i = 0; i < count_; i++) {
    const CanIdStat &s = stats_[i];
    Serial.printf("  0x%0*lX  %7lu  %5lu ms  %3u  %6lu  ",
                  s.extended ? 8 : 3, (unsigned long)s.id,
                  (unsigned long)s.count, (unsigned long)s.periodMs,
                  (unsigned)s.dlc, (unsigned long)s.changes);
    for (uint8_t b = 0; b < s.dlc && b < 8; b++) {
      Serial.printf("%02X ", s.lastData[b]);
    }
    Serial.println();
  }
  if (count_ == 0) Serial.println("  (noch keine Frames)");
}
