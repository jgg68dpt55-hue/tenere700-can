#pragma once
#include <stdint.h>

#include "driver/twai.h"

// Kapselt den TWAI-Controller des ESP32-C3.
//
// Wichtig: beginListenOnly() startet den Controller so, dass er niemals
// sendet und auch keine ACKs schickt. Damit kann der Adapter den Bus
// physisch nicht stoeren, selbst wenn die Bitrate falsch ist.
class CanLink {
 public:
  bool beginListenOnly(uint32_t bitrate);
  bool beginNormal(uint32_t bitrate);
  void end();

  bool receive(twai_message_t &msg, uint32_t timeoutMs);
  bool send(uint32_t id, const uint8_t *data, uint8_t len, bool extended = false);

  bool isRunning() const { return running_; }

 private:
  bool install(twai_mode_t mode, uint32_t bitrate);

  bool running_ = false;
};
