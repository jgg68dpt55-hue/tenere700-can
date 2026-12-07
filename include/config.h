#pragma once
#include <stdint.h>

// ---------------------------------------------------------------------------
// Hardware: ESP32-C3 + SN65HVD230 (oder TJA1051T/3)
// ---------------------------------------------------------------------------
// Die Pins sind beim C3 frei waehlbar (GPIO-Matrix). GPIO2/8/9 sind
// Strapping-Pins und sollten beim Boot nicht beschaltet sein.
constexpr int PIN_CAN_TX = 4;  // CTX  des Transceivers
constexpr int PIN_CAN_RX = 3;  // CRX  des Transceivers

// ---------------------------------------------------------------------------
// Fahrzeug: Yamaha Tenere 700, Baujahr 2020 -> Euro 4
// ---------------------------------------------------------------------------
// Weisser 4-poliger Diagnosestecker unter der Sitzbank:
//   Pin 1 = CAN-L
//   Pin 2 = CAN-H
//   Pin 3 = +12 V (Klemme 15)
//   Pin 4 = GND
//
// Der Bus verbindet ECU, ABS-Steuergeraet und Tachoeinheit und spricht
// ISO 15765-4 (OBD-II over CAN). ISO 15765-4 erlaubt 250 und 500 kbit/s;
// 500 kbit/s ist der begruendete Startwert, 250 die Alternative.
constexpr uint32_t BITRATE_DEFAULT = 500000;
constexpr uint32_t BITRATE_ALTERNATIVE = 250000;

// ---------------------------------------------------------------------------
// OBD-II Adressierung (ISO 15765-4, 11-Bit-IDs)
// ---------------------------------------------------------------------------
constexpr uint32_t OBD_FUNCTIONAL_ID = 0x7DF;  // Broadcast-Anfrage an alle ECUs
constexpr uint32_t OBD_PHYSICAL_ID = 0x7E0;    // gezielte Anfrage (Flow-Control)
constexpr uint32_t OBD_RESPONSE_MIN = 0x7E8;   // Antwortfenster der ECUs
constexpr uint32_t OBD_RESPONSE_MAX = 0x7EF;
