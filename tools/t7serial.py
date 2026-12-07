#!/usr/bin/env python3
"""Helfer fuer das Tenere-700-Diagnose-Tool (ESP32-C3).

Zweck: Firmware flashen und die serielle Konsole des ESP32 so mitschneiden,
dass daraus eine auswertbare Logdatei wird. Das Skript sendet die Menue-
Tasten der Firmware selbst und schreibt jede Zeile mit Millisekunden-
Zeitstempel nach logs/can-JJJJMMDD-HHMMSS.log.

    python3 tools/t7serial.py list
    python3 tools/t7serial.py flash
    python3 tools/t7serial.py sniff --seconds 20
    python3 tools/t7serial.py live  --seconds 10
    python3 tools/t7serial.py dtc
    python3 tools/t7serial.py clear-dtc --yes
    python3 tools/t7serial.py key 7 --seconds 3

Voraussetzung: pyserial (python3 -m pip install pyserial).
"""

from __future__ import annotations

import argparse
import datetime
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LOG_DIR = ROOT / "logs"

DEFAULT_BAUD = 115200

# USB-Vendor-IDs: 0x303A = Espressif (native USB des C3),
# 0x10C4/0x1A86/0x0403 = uebliche USB-UART-Bruecken auf DevKits.
ESP_VIDS = {0x303A}
BRIDGE_VIDS = {0x10C4, 0x1A86, 0x0403}

MENU_KEYS = {
    "sniff": "1",
    "pids": "2",
    "live": "3",
    "dtc": "4",
    "clear": "5",
    "bitrate": "6",
    "table": "7",
}


# ---------------------------------------------------------------------------
# Hilfsfunktionen
# ---------------------------------------------------------------------------


def _import_serial():
    try:
        import serial  # noqa: F401
        import serial.tools.list_ports  # noqa: F401
        return serial
    except ImportError:
        raise SystemExit(
            "pyserial fehlt. Einmalig installieren:\n"
            "  python3 -m venv .venv && .venv/bin/pip install platformio pyserial\n"
            "oder systemweit:  sudo apt install python3-serial"
        )


def find_pio() -> str | None:
    for candidate in (ROOT / ".venv" / "bin" / "pio", Path.home() / "pioenv" / "bin" / "pio"):
        if candidate.is_file():
            return str(candidate)
    return shutil.which("pio")


def detect_port(explicit: str | None) -> str:
    if explicit:
        return explicit

    serial = _import_serial()
    ports = list(serial.tools.list_ports.comports())

    acm = sorted(p.device for p in ports if re.match(r"/dev/ttyACM\d+$", p.device))
    if acm:
        return acm[0]

    by_vid = [p.device for p in ports if p.vid in ESP_VIDS]
    if by_vid:
        return sorted(by_vid)[0]

    usb = sorted(p.device for p in ports if re.match(r"/dev/ttyUSB\d+$", p.device))
    if usb:
        return usb[0]

    known = ", ".join(p.device for p in ports) or "keine"
    raise SystemExit(
        f"Kein ESP32 gefunden (vorhandene Ports: {known}).\n"
        "  - USB-Kabel ist ein Datenkabel, kein reines Ladekabel?\n"
        "  - Steckt der ESP32 direkt am PC (kein Hub)?\n"
        "  - In der Gruppe dialout?  sudo usermod -aG dialout $USER  (danach neu einloggen)\n"
        "  - Port selbst angeben:  --port /dev/ttyACM0"
    )


# ---------------------------------------------------------------------------
# Serielle Sitzung
# ---------------------------------------------------------------------------


class Session:
    """Geoeffneter Port, der alle Zeilen zeitgestempelt mitschreibt."""

    def __init__(self, port: str, baud: int, logfile: Path | None):
        self.serial = _import_serial()
        self.port = port
        self.baud = baud
        self.logfile = logfile
        self.fh = None
        self.dev = None
        self.t0 = 0.0

    def __enter__(self) -> "Session":
        self.dev = self.serial.Serial()
        self.dev.port = self.port
        self.dev.baudrate = self.baud
        self.dev.timeout = 0.05
        self.dev.write_timeout = 1
        try:
            self.dev.open()
        except self.serial.SerialException as exc:
            raise SystemExit(
                f"{self.port} laesst sich nicht oeffnen: {exc}\n"
                "  - Laeuft noch ein anderer Monitor auf dem Port?\n"
                "  - Fehlende Rechte:  sudo usermod -aG dialout $USER"
            )

        self.t0 = time.monotonic()

        if self.logfile is not None:
            LOG_DIR.mkdir(parents=True, exist_ok=True)
            stamp = datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S")
            self.fh = open(self.logfile, "w", encoding="utf-8", buffering=1)
            self.fh.write(f"# T7 CAN-Log, {stamp}\n")
            self.fh.write(f"# port={self.port} baud={self.baud}\n")
            self.fh.write("# Zeitstempel = Sekunden seit Oeffnen des Ports\n")
        return self

    def __exit__(self, *exc_info) -> None:
        try:
            if self.dev is not None:
                self.dev.close()
        finally:
            if self.fh is not None:
                self.fh.close()

    # -- Ausgabe ------------------------------------------------------------

    def _emit(self, line: str) -> None:
        elapsed = time.monotonic() - self.t0
        text = f"[{elapsed:8.3f}] {line}"
        print(text)
        if self.fh is not None:
            self.fh.write(text + "\n")

    def write(self, text: str) -> None:
        self.dev.write(text.encode("ascii", "replace"))
        self.dev.flush()

    def pump(self, seconds: float) -> None:
        """Liest fuer die angegebene Dauer und gibt jede Zeile aus."""
        deadline = time.monotonic() + seconds
        buffer = b""
        while time.monotonic() < deadline:
            chunk = self.dev.read(256)
            if not chunk:
                continue
            buffer += chunk
            while b"\n" in buffer:
                raw, buffer = buffer.split(b"\n", 1)
                self._emit(raw.decode("utf-8", "replace").rstrip("\r"))
        if buffer:
            self._emit(buffer.decode("utf-8", "replace").rstrip("\r"))

    def press(self, key: str, settle: float = 1.5) -> None:
        """Schickt eine Menue-Taste und sammelt die Antwort ein."""
        print(f"# Taste '{key}'")
        self.write(key + "\n")
        self.pump(settle)

    def to_menu(self) -> None:
        """Loest einen laufenden Modus (z.B. Sniffer) und wartet aufs Menue."""
        self.write("\n")
        self.pump(0.8)


# ---------------------------------------------------------------------------
# Aktionen
# ---------------------------------------------------------------------------


def cmd_list(_args) -> int:
    serial = _import_serial()
    ports = sorted(serial.tools.list_ports.comports(), key=lambda p: p.device)
    if not ports:
        print("Keine seriellen Ports gefunden. ESP32 angesteckt?")
        return 1

    print(f"{'Port':20s} {'VID:PID':10s} Beschreibung")
    for port in ports:
        vid = f"{port.vid:04X}" if port.vid is not None else "----"
        pid = f"{port.pid:04X}" if port.pid is not None else "----"
        hint = ""
        if port.vid in ESP_VIDS:
            hint = "  <- Espressif (ESP32-C3)"
        elif port.vid in BRIDGE_VIDS:
            hint = "  <- USB-UART-Bruecke"
        print(f"{port.device:20s} {vid}:{pid} {port.description}{hint}")
    return 0


def cmd_flash(args) -> int:
    pio = find_pio()
    if pio is None:
        print(
            "PlatformIO nicht gefunden. Einmalig einrichten:\n"
            "  python3 -m venv .venv\n"
            "  .venv/bin/pip install platformio pyserial",
            file=sys.stderr,
        )
        return 1

    command = [pio, "run", "-t", "upload"]
    if args.port:
        command += ["--upload-port", args.port]

    print("# " + " ".join(command))
    status = subprocess.call(command, cwd=str(ROOT))
    if status != 0:
        print(
            "\nUpload fehlgeschlagen. Haeufigste Ursachen:\n"
            "  - Port belegt (Monitor offen)\n"
            "  - BOOT-Taste halten, USB einstecken, loslassen, erneut flashen\n"
            "  - Falscher Port: --port /dev/ttyACM0",
            file=sys.stderr,
        )
    return status


def _run_session(args, action: str, seconds: float) -> int:
    port = detect_port(args.port)
    logpath = LOG_DIR / f"can-{datetime.datetime.now():%Y%m%d-%H%M%S}.log"

    with Session(port, args.baud, logpath) as session:
        print(f"# Port {port} -> {logpath}")
        # Beim Oeffnen kann das Board neu starten: Banner und Menue einsammeln.
        session.pump(args.settle)

        key = MENU_KEYS[action]
        print(f"# Taste '{key}' ({action})")
        session.write(key + "\n")
        session.pump(seconds)

        session.to_menu()

    print(f"\n# Log geschrieben: {logpath}")
    print(f"# Auswerten z.B. mit:  grep -c 'ID 0x' {logpath.name}")
    return 0


def cmd_sniff(args) -> int:
    return _run_session(args, "sniff", args.seconds)


def cmd_live(args) -> int:
    return _run_session(args, "live", args.seconds)


def cmd_pids(args) -> int:
    return _run_session(args, "pids", args.seconds)


def cmd_dtc(args) -> int:
    return _run_session(args, "dtc", args.seconds)


def cmd_clear_dtc(args) -> int:
    if not args.yes:
        print(
            "clear-dtc loescht alle gespeicherten Fehlercodes und Freeze-Frames.\n"
            "Wirklich? Dann mit --yes aufrufen.",
            file=sys.stderr,
        )
        return 2

    port = detect_port(args.port)
    logpath = LOG_DIR / f"can-{datetime.datetime.now():%Y%m%d-%H%M%S}-clear.log"

    with Session(port, args.baud, logpath) as session:
        print(f"# Port {port} -> {logpath}")
        session.pump(args.settle)
        session.press(MENU_KEYS["clear"], settle=2.0)
        print("# Bestaetigung 'CLEAR'")
        session.write("CLEAR\n")
        session.pump(2.5)
        session.to_menu()

    print(f"\n# Log geschrieben: {logpath}")
    return 0


def cmd_key(args) -> int:
    key = args.key
    if key not in MENU_KEYS:
        print(f"Unbekannte Taste '{key}'. Erlaubt: {', '.join(sorted(MENU_KEYS))}",
              file=sys.stderr)
        return 2
    return _run_session(args, key, args.seconds)


# ---------------------------------------------------------------------------
# Kommandozeile
# ---------------------------------------------------------------------------


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="t7serial.py",
        description="Flash-Helfer und serieller Mitschnitt fuer das "
                    "Tenere-700-Diagnose-Tool.",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog=(
            "Beispiele:\n"
            "  t7serial.py list\n"
            "  t7serial.py flash\n"
            "  t7serial.py sniff --seconds 20\n"
            "  t7serial.py live  --seconds 10\n"
        ),
    )
    parser.add_argument("--port", help="serieller Port, sonst automatisch erkannt")
    parser.add_argument("--baud", type=int, default=DEFAULT_BAUD,
                        help=f"Baudrate (Standard {DEFAULT_BAUD})")

    sub = parser.add_subparsers(dest="command", required=True)

    sub.add_parser("list", help="serielle Ports anzeigen").set_defaults(func=cmd_list)
    sub.add_parser("flash", help="Firmware bauen und flashen").set_defaults(func=cmd_flash)

    p_sniff = sub.add_parser("sniff", help="ID-Tabelle mitschneiden")
    p_sniff.add_argument("--seconds", type=float, default=20.0, help="Dauer (Standard 20)")
    p_sniff.add_argument("--settle", type=float, default=2.5, help="Wartezeit nach dem Oeffnen")
    p_sniff.set_defaults(func=cmd_sniff)

    p_live = sub.add_parser("live", help="Live-Daten mitschneiden")
    p_live.add_argument("--seconds", type=float, default=10.0)
    p_live.add_argument("--settle", type=float, default=2.5)
    p_live.set_defaults(func=cmd_live)

    p_pids = sub.add_parser("pids", help="unterstuetzte PIDs auslesen")
    p_pids.add_argument("--seconds", type=float, default=5.0)
    p_pids.add_argument("--settle", type=float, default=2.5)
    p_pids.set_defaults(func=cmd_pids)

    p_dtc = sub.add_parser("dtc", help="Fehlercodes lesen")
    p_dtc.add_argument("--seconds", type=float, default=4.0)
    p_dtc.add_argument("--settle", type=float, default=2.5)
    p_dtc.set_defaults(func=cmd_dtc)

    p_clear = sub.add_parser("clear-dtc", help="Fehlercodes loeschen")
    p_clear.add_argument("--yes", action="store_true", help="Loeschen bestaetigen")
    p_clear.add_argument("--settle", type=float, default=2.5)
    p_clear.set_defaults(func=cmd_clear_dtc)

    p_key = sub.add_parser("key", help="einzelne Menue-Taste senden")
    p_key.add_argument("key", choices=sorted(MENU_KEYS),
                       help="sniff/pids/live/dtc/clear/bitrate/table")
    p_key.add_argument("--seconds", type=float, default=5.0)
    p_key.add_argument("--settle", type=float, default=2.5)
    p_key.set_defaults(func=cmd_key)

    return parser


def main(argv: list[str] | None = None) -> int:
    args = build_parser().parse_args(argv)
    try:
        return args.func(args)
    except KeyboardInterrupt:
        print("\n# abgebrochen", file=sys.stderr)
        return 130


if __name__ == "__main__":
    sys.exit(main())
