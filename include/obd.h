#pragma once
#include <stdint.h>

#include "can_link.h"

// Eine vollstaendig zusammengesetzte OBD-Antwort (ohne PCI-Byte).
struct ObdResponse {
  bool ok = false;
  uint8_t len = 0;
  uint8_t data[64] = {0};
};

// Live-Werte aus den Standard-PIDs. hasX zeigt an, ob die ECU den PID
// ueberhaupt beantwortet hat - sonst ist der Wert bedeutungslos.
struct LiveData {
  bool hasRpm = false;
  float rpm = 0;

  bool hasSpeed = false;
  float speedKph = 0;

  bool hasCoolant = false;
  int coolantC = 0;

  bool hasThrottle = false;
  float throttlePct = 0;

  bool hasLoad = false;
  float loadPct = 0;

  bool hasIntake = false;
  int intakeC = 0;
};

class Obd {
 public:
  explicit Obd(CanLink &can) : can_(can) {}

  // Sendet Service-Byte + Parameter als Single-Frame an 0x7DF und sammelt
  // die Antwort von 0x7E8..0x7EF ein (inkl. ISO-TP fuer mehrzeilige Antworten).
  bool query(uint8_t service, const uint8_t *params, uint8_t paramLen,
             ObdResponse &res, uint32_t timeoutMs = 250);

  // group = 0x00, 0x20, 0x40, ... Bitmap der unterstuetzten PIDs.
  bool readSupportedPids(uint8_t group, uint32_t &bitmap);

  bool readPid(uint8_t pid, uint8_t *out, uint8_t &len);

  bool readLiveData(LiveData &live);

  bool readDtcs(uint16_t *codes, uint8_t maxCodes, uint8_t &count);
  bool clearDtcs();

  // Wandelt z.B. 0x0123 in "P0123".
  static void formatDtc(uint16_t code, char out[6]);

 private:
  CanLink &can_;
};
