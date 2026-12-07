#pragma once
#include <stdint.h>

// ---------------------------------------------------------------------------
// Hardware: ESP32-C3 SuperMini + Adafruit CAN Pal (TJA1051T/3)
// ---------------------------------------------------------------------------
// Die CAN-Pins sind beim C3 frei waehlbar (GPIO-Matrix).
//
// GPIO20/21 sind die UART0-Pins des C3. Der SuperMini wird ueber sein
// natives USB (GPIO18/19) geflasht und bedient, deshalb sind 20/21 hier
// frei. Wer stattdessen den UART-Header zum Flashen nimmt, muss den
// Transceiver vorher abziehen.
//
// GPIO2/8/9 sind Strapping-Pins und bleiben unbenutzt.
constexpr int PIN_CAN_TX = 21;  // -> CAN Pal "TX"  (TXD des TJA1051)
constexpr int PIN_CAN_RX = 20;  // -> CAN Pal "RX"  (RXD des TJA1051)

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

// Der CAN Pal bringt einen 120-Ohm-Terminator mit Schalter mit. Der Bus
// der T7 ist an ECU und Tacho bereits beidseitig terminiert, deshalb muss
// dieser Schalter auf OFF stehen. (Reine Dokumentation - die Firmware
// kann das nicht beeinflussen.)

// ---------------------------------------------------------------------------
// OBD-II Adressierung (ISO 15765-4, 11-Bit-IDs)
// ---------------------------------------------------------------------------
constexpr uint32_t OBD_FUNCTIONAL_ID = 0x7DF;  // Broadcast-Anfrage an alle ECUs
constexpr uint32_t OBD_PHYSICAL_ID = 0x7E0;    // gezielte Anfrage (Flow-Control)
constexpr uint32_t OBD_RESPONSE_MIN = 0x7E8;   // Antwortfenster der ECUs
constexpr uint32_t OBD_RESPONSE_MAX = 0x7EF;
