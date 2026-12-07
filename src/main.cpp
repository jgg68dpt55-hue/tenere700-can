#include <Arduino.h>
#include <string.h>

#include "can_link.h"
#include "config.h"
#include "obd.h"
#include "sniffer.h"

static CanLink can;
static Obd obd(can);
static Sniffer sniffer;

static uint32_t bitrate = BITRATE_DEFAULT;
static bool normalMode = false;  // false = listen-only

// ---------------------------------------------------------------------------
// Hilfsfunktionen
// ---------------------------------------------------------------------------

static void printMenu() {
  Serial.printf("\n--- Menue (Bitrate %lu kbit/s, %s) ---\n",
                (unsigned long)(bitrate / 1000),
                normalMode ? "normal" : "listen-only");
  Serial.println("[1] Sniffer - nur zuhoeren (listen-only)");
  Serial.println("[2] OBD - unterstuetzte PIDs anzeigen");
  Serial.println("[3] OBD - Live-Daten (5 s)");
  Serial.println("[4] OBD - Fehlercodes lesen");
  Serial.println("[5] OBD - Fehlercodes loeschen");
  Serial.println("[6] Bitrate 500/250 kbit/s umschalten");
  Serial.println("[7] Letzte ID-Tabelle erneut ausgeben");
  Serial.print("> ");
}

static bool ensureMode(bool normal) {
  if (can.isRunning() && normalMode == normal) return true;

  can.end();
  const bool ok = normal ? can.beginNormal(bitrate) : can.beginListenOnly(bitrate);
  normalMode = normal;

  if (!ok) {
    Serial.println("FEHLER: TWAI konnte nicht gestartet werden.");
    return false;
  }
  return true;
}

static void backToMenu() {
  can.end();
  normalMode = false;
  printMenu();
}

static void waitForKey() {
  while (Serial.available()) Serial.read();
}

static void drainSerial() {
  while (Serial.available()) Serial.read();
}

// ---------------------------------------------------------------------------
// Aktionen
// ---------------------------------------------------------------------------

static void cmdSniff() {
  if (!ensureMode(false)) return;

  sniffer.reset();
  Serial.println("\nSniffer laeuft (listen-only, stoert den Bus nicht).");
  Serial.println("Beliebige Taste beendet die Aufzeichnung.\n");

  waitForKey();
  uint32_t lastPrint = millis();

  while (true) {
    if (Serial.available()) {
      drainSerial();
      break;
    }
    twai_message_t m;
    if (can.receive(m, 20)) sniffer.feed(m, millis());

    if (millis() - lastPrint > 2000) {
      lastPrint = millis();
      sniffer.printTable();
    }
  }

  sniffer.printTable();
  backToMenu();
}

static void cmdSupportedPids() {
  if (!ensureMode(true)) return;

  Serial.println();
  bool any = false;

  for (uint8_t group = 0x00; group <= 0xA0; group += 0x20) {
    uint32_t bitmap = 0;
    if (!obd.readSupportedPids(group, bitmap)) break;
    any = true;

    Serial.printf("PIDs 0x%02X-0x%02X: ", group, (unsigned)(group + 0x1F));
    for (int bit = 0; bit < 32; bit++) {
      if (bitmap & (1UL << (31 - bit))) {
        Serial.printf("%02X ", (unsigned)(group + bit + 1));
      }
    }
    Serial.println();

    if ((bitmap & 1UL) == 0) break;  // keine weitere Gruppe vorhanden
  }

  if (!any) Serial.println("Keine Antwort auf Service 01 / PID 00.");
  backToMenu();
}

static void cmdLive() {
  if (!ensureMode(true)) return;

  Serial.println("\nLive-Daten (5 s). Beliebige Taste bricht ab.\n");
  waitForKey();

  const uint32_t t0 = millis();
  while (millis() - t0 < 5000) {
    if (Serial.available()) {
      drainSerial();
      break;
    }

    LiveData d;
    obd.readLiveData(d);

    char rpm[16], spd[16], cool[16], thr[16], load[16], air[16];
    if (d.hasRpm) snprintf(rpm, sizeof(rpm), "%.0f", d.rpm); else strcpy(rpm, "---");
    if (d.hasSpeed) snprintf(spd, sizeof(spd), "%.0f", d.speedKph); else strcpy(spd, "---");
    if (d.hasCoolant) snprintf(cool, sizeof(cool), "%d", d.coolantC); else strcpy(cool, "---");
    if (d.hasThrottle) snprintf(thr, sizeof(thr), "%.0f", d.throttlePct); else strcpy(thr, "---");
    if (d.hasLoad) snprintf(load, sizeof(load), "%.0f", d.loadPct); else strcpy(load, "---");
    if (d.hasIntake) snprintf(air, sizeof(air), "%d", d.intakeC); else strcpy(air, "---");

    Serial.printf("Drehzahl %6s 1/min | Tempo %4s km/h | Kuehlmittel %4s C | "
                  "Drossel %4s %% | Last %4s %% | Ansaugluft %4s C\n",
                  rpm, spd, cool, thr, load, air);

    delay(200);
  }

  backToMenu();
}

static void cmdDtcs() {
  if (!ensureMode(true)) return;

  uint16_t codes[16];
  uint8_t count = 0;

  Serial.println();
  if (!obd.readDtcs(codes, 16, count)) {
    Serial.println("Keine Antwort auf Service 03 (Fehlercodes).");
  } else if (count == 0) {
    Serial.println("Keine gespeicherten Fehlercodes.");
  } else {
    Serial.printf("%u Fehlercode(s):\n", (unsigned)count);
    for (uint8_t i = 0; i < count; i++) {
      char text[6];
      Obd::formatDtc(codes[i], text);
      Serial.printf("  %s   (Rohwert 0x%04X)\n", text, (unsigned)codes[i]);
    }
  }

  backToMenu();
}

static void cmdClearDtcs() {
  if (!ensureMode(true)) return;

  Serial.println("\nACHTUNG: loescht alle gespeicherten Fehlercodes und Freeze-Frames.");
  Serial.println("Zum Bestaetigen CLEAR eingeben und Enter druecken, sonst Enter:");
  waitForKey();

  char line[16] = {0};
  uint8_t n = 0;
  while (n < sizeof(line) - 1) {
    if (!Serial.available()) { delay(10); continue; }
    const char c = (char)Serial.read();
    if (c == '\n' || c == '\r') break;
    line[n++] = c;
  }
  line[n] = '\0';

  if (strcmp(line, "CLEAR") != 0) {
    Serial.println("Abgebrochen, nichts geloescht.");
  } else {
    Serial.println(obd.clearDtcs() ? "Loeschbefehl bestaetigt (Antwort erhalten)."
                                   : "Keine Antwort auf Service 04.");
  }

  backToMenu();
}

static void cmdBitrate() {
  can.end();
  normalMode = false;
  bitrate = (bitrate == BITRATE_DEFAULT) ? BITRATE_ALTERNATIVE : BITRATE_DEFAULT;
  Serial.printf("\nBitrate jetzt %lu kbit/s.\n", (unsigned long)(bitrate / 1000));
  printMenu();
}

static void cmdTable() {
  sniffer.printTable();
  printMenu();
}

// ---------------------------------------------------------------------------
// Startmeldung
// ---------------------------------------------------------------------------

// Zeigt beim Start, was die Firmware tatsaechlich konfiguriert hat: Pins,
// Bitrate und TWAI-Modus. Damit laesst sich am Motorrad in einer Sekunde
// pruefen, ob Platinenbelegung und Kabel zusammenpassen.
static void printStartupInfo() {
  const uint32_t alternative =
      (bitrate == BITRATE_DEFAULT) ? BITRATE_ALTERNATIVE : BITRATE_DEFAULT;

  Serial.println();
  Serial.println("=== Yamaha Tenere 700 (Euro 4, 4-Pin) CAN-Diagnose ===");
  Serial.println("ESP32-C3 SuperMini + Adafruit CAN Pal (TJA1051T/3), ISO 15765-4");
  Serial.println();

  Serial.printf("  Pins     CTX/TX = GPIO%d  ->  CAN Pal TX (TXD)\n", PIN_CAN_TX);
  Serial.printf("           CRX/RX = GPIO%d  <-  CAN Pal RX (RXD)\n", PIN_CAN_RX);
  Serial.printf("  Bitrate  %lu kbit/s aktiv   (Taste 6 -> %lu kbit/s)\n",
                (unsigned long)(bitrate / 1000),
                (unsigned long)(alternative / 1000));
  Serial.println("  TWAI     listen-only als Startmodus, Treiber startet mit dem");
  Serial.println("           ersten Befehl ([1]); [2]-[5] schalten auf normal,");
  Serial.println("           dann sendet die Firmware ihre OBD-Anfragen.");
  Serial.println();
  Serial.println("  Stecker  weiss, 4-polig: 1=CAN-L  2=CAN-H  3=+12 V  4=GND");
  Serial.println("  CAN Pal  Termination OFF, SLNT an GND, Vcc an 3V3");
  Serial.println();
}

// ---------------------------------------------------------------------------
// Arduino
// ---------------------------------------------------------------------------

void setup() {
  Serial.begin(115200);
  const uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 2000) delay(10);

  printStartupInfo();
  printMenu();
}

void loop() {
  if (!Serial.available()) {
    delay(10);
    return;
  }

  const int c = Serial.read();
  drainSerial();

  switch (c) {
    case '1': cmdSniff(); break;
    case '2': cmdSupportedPids(); break;
    case '3': cmdLive(); break;
    case '4': cmdDtcs(); break;
    case '5': cmdClearDtcs(); break;
    case '6': cmdBitrate(); break;
    case '7': cmdTable(); break;
    default: printMenu(); break;
  }
}
