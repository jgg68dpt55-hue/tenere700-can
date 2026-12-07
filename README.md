# Ténéré 700 CAN-Diagnose (ESP32-C3)

Diagnose-Tool für die **Yamaha Ténéré 700, Baujahr 2020 (Euro 4)**.
Liest den CAN-Bus über den werkseitigen 4-poligen Diagnosestecker aus:
IDs mitschneiden, OBD-II-Livedaten, Fehlercodes lesen und löschen.

## Hardware

| Teil | Anmerkung |
|---|---|
| ESP32-C3 SuperMini | TWAI-Controller ist im Chip, kein MCP2515 nötig |
| Adafruit CAN Pal (#5708, TJA1051T/3) | 5-V-Ladungspumpe für die Busseite, Vcc = 3,3 V reicht |
| Buck 12 V → 5 V | z. B. MP1584, speist den 5V-Pin des SuperMini; dessen LDO macht die 3,3 V |
| Adapterkabel „Yamaha 4 Pin → offene Enden" | oder OBD-Buchse zum Selbstbelegen |
| Sicherung 0,5 A + Verpolschutz | Motorradelektrik ist rau |

### Anschluss

Der Stecker sitzt unter der Fahrersitzbank beim Sicherungskasten.
Zündung an, dann zwischen Pin 3 und Pin 4 messen: dort müssen ~12 V liegen.

```
T7-Stecker (weiß, 4-polig)    Adafruit CAN Pal        ESP32-C3 SuperMini
  Pin 1  CAN-L  ─────────────  L   (Klemme)
  Pin 2  CAN-H  ─────────────  H   (Klemme)
  Pin 3  +12 V  ─ Buck 5 V ──  5V ───────────────────  5V
  Pin 4  GND    ─────────────  GND ──────────────────  GND
                               Vcc ──────────────────  3V3
                               TX  ──────────────────  GPIO21
                               RX  ──────────────────  GPIO20
                               SLNT ── GND
                               Termination-Schalter: OFF
```

Die mittlere Klemme des CAN Pal ist GND und bleibt frei — die Masse
kommt über den 4-poligen Stecker.

**Regeln**

- Masse zuerst, dann CAN, dann 12 V. Nie bei laufendem Motor umstecken.
- **Terminations-Schalter am CAN Pal auf OFF.** Der Bus ist an ECU und
  Tacho bereits beidseitig terminiert; der zweite 120 Ω am Breakout würde
  ihn überdämpfen. (SN65HVD230-Breakouts haben gar keinen Terminator,
  bei MCP2515-Modulen muss das verbaute 120 Ω ausgelötet werden.)
- **SLNT auf GND** legen. Offen wäre ebenfalls Normalbetrieb, ein auf GND
  gelegter Eingang ist aber unempfindlich gegen Einstreuungen.
- **Vcc an 3V3**, nicht an 5 V. Der TJA1051T/3 verträgt 3–5 V, und die
  5 V für die Busseite erzeugt der CAN Pal selbst per Ladungspumpe.
- CAN-H und CAN-L vertauscht ist unkritisch (differentielle Leitung) —
  im Fehlerfall einfach tauschen.

## Bauen und flashen

```bash
pio run                 # kompilieren
pio run -t upload       # flashen
pio device monitor      # Konsole, 115200
```

Arduino-IDE-Nutzer: `src/*.cpp` + `include/*.h` in einen Sketch-Ordner
kopieren, Board „ESP32C3 Dev Module", USB CDC on Boot aktivieren.

Der SuperMini hat nur natives USB (GPIO18/19), `Serial` läuft deshalb
über USB-CDC, und GPIO20/21 sind für CAN frei. Zum Flashen gilt: USB
einstecken, bei Bedarf BOOT halten — der UART-Header bleibt unbenutzt,
sonst müsste der CAN Pal abgezogen werden.

## Bedienung

Nach dem Start erscheint ein Menü über die serielle Konsole:

| Taste | Funktion |
|---|---|
| `1` | Sniffer: nur zuhören, ID-Tabelle mit Periode und Änderungsrate |
| `2` | Unterstützte OBD-PIDs der ECU abfragen |
| `3` | Live-Daten für 5 s (Drehzahl, Tempo, Kühlmittel, Drossel, Last, Ansaugluft) |
| `4` | Fehlercodes lesen (Service 03) |
| `5` | Fehlercodes löschen (Service 04), Bestätigung mit `CLEAR` |
| `6` | Bitrate 500 ↔ 250 kbit/s |
| `7` | letzte ID-Tabelle erneut ausgeben |

### Reihenfolge beim ersten Mal

1. `1` — kommt nichts, `6` drücken (250 kbit/s) und erneut `1`.
2. Immer noch nichts: CAN-H/CAN-L tauschen, Zündung prüfen.
3. Daten vorhanden → `2`. Die Liste zeigt, welche PIDs deine ECU
   überhaupt beantwortet. Nur diese sind über OBD nutzbar.
4. `3` und `4` für Live-Werte und Fehlercodes.

## Helfer-Skript `tools/t7serial.py`

Flashen und Mitschnitt ohne interaktiven Monitor. Jede Zeile bekommt einen
Millisekunden-Zeitstempel relativ zum Öffnen des Ports; die Datei landet
in `logs/can-JJJJMMDD-HHMMSS.log`.

```bash
python3 -m venv .venv
.venv/bin/pip install platformio pyserial

python3 tools/t7serial.py list              # serielle Ports anzeigen
python3 tools/t7serial.py flash             # bauen und flashen
python3 tools/t7serial.py sniff --seconds 20
python3 tools/t7serial.py live  --seconds 10
python3 tools/t7serial.py dtc               # Fehlercodes lesen
python3 tools/t7serial.py clear-dtc --yes   # Fehlercodes löschen
python3 tools/t7serial.py key 7 --seconds 3 # einzelne Menü-Taste
```

Das Skript erkennt den Port selbst (`/dev/ttyACM*`, Espressif-VID `0x303A`,
sonst `/dev/ttyUSB*`). Mit `--port /dev/ttyACM0` wird ein Port erzwungen,
mit `--settle 4` die Wartezeit nach dem Öffnen verlängert — nützlich, wenn
das Board beim Verbinden neu startet.

Der Zeitstempel ist der wichtige Teil: nur damit lassen sich aus dem Log
Perioden und Änderungszeitpunkte ablesen und den Fahrzuständen zuordnen.

## Was der Sniffer liefert

Der Sniffer arbeitet im **Listen-Only-Modus**: Der Controller sendet
weder Frames noch ACKs und kann den Bus damit nicht beeinflussen, selbst
bei falscher Bitrate. Die Tabelle zeigt pro ID:

- **Anzahl / Periode** — zyklische Botschaften laufen meist mit 10–20 ms
  (Drehzahl, Drosselklappe) oder 100 ms / 1 s (Temperatur, Tacho).
- **Änd.** — wie oft sich die Nutzdaten geändert haben. Hohe Werte bei
  sich ständig ändernden Größen, 0 bei statischen Statusbotschaften.

Das ist die Grundlage, um fahrzeugspezifische Signale zu identifizieren:
eine Größe ändern (Standgas → 3000 → 5000 U/min), alles andere konstant
lassen, Byte für Byte vergleichen.

## Bekannte Grenzen

- **Nur CAN 2.0.** Der TWAI-Controller des C3 versteht kein CAN FD.
  Bei Ténéré-Modellen ab 2025 (neuer Stecker, TFT) ist CAN FD wahrscheinlich.
- **Tankfüllstand ist nicht im CAN.** Der Geber geht direkt in die
  Tachoeinheit; über OBD ist er nicht erreichbar.
- **Fehlercodes:** Service 03 liefert die vom Steuergerät bereitgestellten
  Codes. Yamahas eigene Werkstattcodes (z. B. „Fault code 90") sind
  herstellerspezifisch und nicht vollständig über Standard-OBD erreichbar.
- **ISO-TP** ist für Antworten implementiert (Flow-Control, Consecutive
  Frames). Mehrzeilige *Anfragen* werden nicht benötigt und nicht unterstützt.
- **Niemals eigene Frames mit fremden IDs senden.** Das Tool schickt
  ausschließlich OBD-Anfragen an `0x7DF` / `0x7E0`. Fremde Botschaften
  nachzubauen (wie es ABS-Dongles tun) kann ABS und ECU in undefinierte
  Zustände bringen.

## Projektstruktur

```
include/config.h     Pins, Bitrate, Steckerbelegung, OBD-Adressen
include/can_link.h   TWAI-Wrapper (listen-only / normal, RX, TX)
include/obd.h        OBD-II: Query, ISO-TP, PIDs, DTC
include/sniffer.h    ID-Statistik
src/main.cpp         Menü und Ablaufsteuerung
tools/t7serial.py    Flash-Helfer und serieller Mitschnitt
logs/                Mitschnitte (nicht versioniert)
```
