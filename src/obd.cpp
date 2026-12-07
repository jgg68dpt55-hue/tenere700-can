#include "obd.h"

#include <Arduino.h>
#include <string.h>

#include "config.h"

bool Obd::query(uint8_t service, const uint8_t *params, uint8_t paramLen,
                ObdResponse &res, uint32_t timeoutMs) {
  res.ok = false;
  res.len = 0;

  // Nutzlast bauen: [service][param...]
  uint8_t payload[8];
  uint8_t n = 0;
  payload[n++] = service;
  for (uint8_t i = 0; i < paramLen && n < sizeof(payload); i++) {
    payload[n++] = params[i];
  }
  if (n > 7) return false;  // mehrzeilige Anfragen sind hier nicht noetig

  // Single-Frame: erstes Byte = Anzahl der Nutzbytes
  uint8_t frame[8] = {0};
  frame[0] = n;
  memcpy(&frame[1], payload, n);
  if (!can_.send(OBD_FUNCTIONAL_ID, frame, 8)) return false;

  const uint32_t deadline = millis() + timeoutMs;
  uint16_t total = 0;
  uint16_t got = 0;
  uint8_t seq = 1;
  bool haveFirstFrame = false;

  while ((int32_t)(deadline - millis()) > 0) {
    twai_message_t m;
    if (!can_.receive(m, 10)) continue;
    if (m.extd || m.rtr) continue;
    if (m.identifier < OBD_RESPONSE_MIN || m.identifier > OBD_RESPONSE_MAX) continue;

    const uint8_t pci = m.data[0];
    const uint8_t type = pci >> 4;

    if (type == 0) {  // Single Frame
      const uint8_t cnt = pci & 0x0F;
      if (cnt < 1 || cnt > 7) continue;
      if ((uint8_t)(cnt + 1) > m.data_length_code) continue;
      if (m.data[1] == 0x7F) return false;  // Negative Response
      if (m.data[1] != (uint8_t)(service + 0x40)) continue;
      memcpy(res.data, &m.data[1], cnt);
      res.len = cnt;
      res.ok = true;
      return true;
    }

    if (type == 1) {  // First Frame einer mehrzeiligen Antwort
      if (m.data_length_code < 8) continue;
      total = (uint16_t)(((pci & 0x0F) << 8) | m.data[1]);
      if (total > sizeof(res.data)) total = sizeof(res.data);
      got = 6;
      memcpy(res.data, &m.data[2], 6);
      haveFirstFrame = true;
      seq = 1;

      // Flow-Control: weiter senden, BlockSize 0, SeparationTime 0
      uint8_t fc[8] = {0x30, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
      can_.send(OBD_PHYSICAL_ID, fc, 8);
      continue;
    }

    if (type == 2 && haveFirstFrame) {  // Consecutive Frame
      if (m.data_length_code < 1) continue;
      if ((pci & 0x0F) != (seq & 0x0F)) continue;
      seq++;
      const uint16_t remaining = (got < total) ? (total - got) : 0;
      if (remaining == 0) break;
      uint16_t chunk = m.data_length_code - 1;
      if (chunk > remaining) chunk = remaining;
      memcpy(&res.data[got], &m.data[1], chunk);
      got += chunk;
      if (got >= total) {
        if (res.data[0] != (uint8_t)(service + 0x40)) return false;
        res.len = (uint8_t)total;
        res.ok = true;
        return true;
      }
    }
  }

  return false;
}

bool Obd::readSupportedPids(uint8_t group, uint32_t &bitmap) {
  ObdResponse r;
  if (!query(0x01, &group, 1, r)) return false;
  if (r.len < 5) return false;
  bitmap = ((uint32_t)r.data[1] << 24) | ((uint32_t)r.data[2] << 16) |
           ((uint32_t)r.data[3] << 8) | (uint32_t)r.data[4];
  return true;
}

bool Obd::readPid(uint8_t pid, uint8_t *out, uint8_t &len) {
  ObdResponse r;
  if (!query(0x01, &pid, 1, r)) return false;
  if (r.len < 2) return false;
  len = r.len - 1;
  memcpy(out, &r.data[1], len);
  return true;
}

bool Obd::readLiveData(LiveData &live) {
  uint8_t v[8];
  uint8_t n = 0;

  if (readPid(0x0C, v, n) && n >= 2) {
    live.hasRpm = true;
    live.rpm = ((v[0] << 8) | v[1]) / 4.0f;
  }
  if (readPid(0x0D, v, n) && n >= 1) {
    live.hasSpeed = true;
    live.speedKph = v[0];
  }
  if (readPid(0x05, v, n) && n >= 1) {
    live.hasCoolant = true;
    live.coolantC = (int)v[0] - 40;
  }
  if (readPid(0x11, v, n) && n >= 1) {
    live.hasThrottle = true;
    live.throttlePct = v[0] * 100.0f / 255.0f;
  }
  if (readPid(0x04, v, n) && n >= 1) {
    live.hasLoad = true;
    live.loadPct = v[0] * 100.0f / 255.0f;
  }
  if (readPid(0x0F, v, n) && n >= 1) {
    live.hasIntake = true;
    live.intakeC = (int)v[0] - 40;
  }

  return live.hasRpm || live.hasSpeed || live.hasCoolant;
}

bool Obd::readDtcs(uint16_t *codes, uint8_t maxCodes, uint8_t &count) {
  count = 0;
  ObdResponse r;
  if (!query(0x03, nullptr, 0, r)) return false;

  // r.data[0] == 0x43, danach Paare von DTC-Bytes
  for (uint8_t i = 1; i + 1 < r.len; i += 2) {
    uint16_t code = (uint16_t)(((uint16_t)r.data[i] << 8) | r.data[i + 1]);
    if (code == 0) continue;
    if (count >= maxCodes) break;
    codes[count++] = code;
  }
  return true;
}

bool Obd::clearDtcs() {
  ObdResponse r;
  return query(0x04, nullptr, 0, r);
}

void Obd::formatDtc(uint16_t code, char out[6]) {
  static const char kLetters[4] = {'P', 'C', 'B', 'U'};
  static const char kHex[] = "0123456789ABCDEF";

  const uint8_t hi = (uint8_t)((code >> 8) & 0xFF);
  const uint8_t lo = (uint8_t)(code & 0xFF);

  out[0] = kLetters[(hi >> 6) & 0x03];
  out[1] = (char)('0' + ((hi >> 4) & 0x03));
  out[2] = kHex[hi & 0x0F];
  out[3] = kHex[(lo >> 4) & 0x0F];
  out[4] = kHex[lo & 0x0F];
  out[5] = '\0';
}
