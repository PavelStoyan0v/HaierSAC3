#!/usr/bin/env python3
"""Local interactive preview server for iterating on web/index.html without flashing."""
import argparse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
from pathlib import Path
import threading
import time
import urllib.request

ROOT = Path(__file__).resolve().parents[1]
WEB_HTML = ROOT / "web" / "index.html"
LOGO_SVG = ROOT / "docs" / "manual" / "aqualink-logo.svg"


class MockPump:
    def __init__(self, initial_mode="heat"):
        self.lock = threading.Lock()
        self.started = time.monotonic()
        self.writes_enabled = True
        self.mode = initial_mode
        self.preset = "quiet"
        self.heat_target = 4100
        self.cool_target = 1600
        self.phase = 0
        self.result = 2
        self.confirmed = 1
        self.failed = 0
        self.data_fresh = True
        self.pending_timer = None

    def _telemetry(self):
        if self.mode == "off":
            return {
                "mode": "off",
                "water_target_centiC": self.heat_target,
                "inlet_centiC": 2940,
                "outlet_centiC": 2950,
                "preset": self.preset,
                "compressor_actual_hz": 0,
                "compressor_set_hz": 0,
                "water_pump_on": False,
            }
        preset_hz = {"quiet": (34, 36), "eco": (46, 48), "turbo": (72, 75)}[self.preset]
        if self.mode == "cool":
            return {
                "mode": "cool",
                "water_target_centiC": self.cool_target,
                "inlet_centiC": 1820,
                "outlet_centiC": 1480,
                "preset": self.preset,
                "compressor_actual_hz": preset_hz[0],
                "compressor_set_hz": preset_hz[1],
                "water_pump_on": True,
            }
        return {
            "mode": "heat",
            "water_target_centiC": self.heat_target,
            "inlet_centiC": 3990,
            "outlet_centiC": 4250,
            "preset": self.preset,
            "compressor_actual_hz": preset_hz[0],
            "compressor_set_hz": preset_hz[1],
            "water_pump_on": True,
        }

    def status(self):
        with self.lock:
            obs = self._telemetry()
            if not self.data_fresh:
                obs = {k: None for k in obs}
            return {
                "version": "1.5.0-dev",
                "hostname": "aqualink",
                "ip": "192.168.100.13",
                "uptime_ms": int((time.monotonic() - self.started) * 1000) + 120000,
                "heap": 50884,
                "min_heap": 21728,
                "largest_heap_block": 27648,
                "data_fresh": self.data_fresh,
                "online": True,
                "writes_enabled": self.writes_enabled,
                "writable": self.writes_enabled and self.data_fresh,
                "phase": self.phase,
                "result": self.result,
                "writes_sent": self.confirmed + self.failed,
                "confirmed": self.confirmed,
                "failed": self.failed,
                "tailscale": {
                    "enabled": True,
                    "has_key": True,
                    "state": "connected",
                    "ip": "100.110.95.7",
                    "slot_limit": 8,
                    "known_peers": 11,
                    "peer_slots": [
                        {"ip": "100.98.249.1", "name": "ubuntu-server", "online": True, "session_up": True},
                        {"ip": "100.125.252.26", "name": "cachyos-x8664", "online": True, "session_up": True},
                        {"ip": "100.66.97.119", "name": "samsung-a52", "online": True, "session_up": True},
                    ],
                },
                "observed": obs,
                "heat_target_centiC": self.heat_target,
                "cool_target_centiC": self.cool_target,
                "events": [],
            }

    def apply_command(self, control, value):
        with self.lock:
            if not self.writes_enabled or not self.data_fresh:
                return False, "Writes disabled or pump data stale"
            self.phase = 1  # Settling
            self.result = 1  # Pending

        def step_confirming():
            with self.lock:
                self.phase = 4  # Confirming

        def step_done():
            with self.lock:
                if control == "mode" and value in ("off", "heat", "cool"):
                    self.mode = value
                elif control == "preset" and value in ("quiet", "eco", "turbo"):
                    self.preset = value
                elif control == "heat_setpoint":
                    self.heat_target = int(round(float(value) * 100))
                elif control == "cool_setpoint":
                    self.cool_target = int(round(float(value) * 100))
                self.phase = 0
                self.result = 2
                self.confirmed += 1

        threading.Timer(0.6, step_confirming).start()
        threading.Timer(1.3, step_done).start()
        return True, None


def make_handler(pump: MockPump, live_host: str | None):
    class Handler(BaseHTTPRequestHandler):
        def log_message(self, fmt, *args):
            pass

        def _send(self, code, content_type, body: bytes):
            self.send_response(code)
            self.send_header("Content-Type", content_type)
            self.send_header("Cache-Control", "no-store")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def _json(self, code, payload):
            self._send(code, "application/json", json.dumps(payload).encode("utf-8"))

        def do_GET(self):
            path = self.path.split("?", 1)[0]
            if path == "/" or path == "/index.html":
                self._send(200, "text/html; charset=utf-8", WEB_HTML.read_bytes())
            elif path == "/icon.svg":
                self._send(200, "image/svg+xml", LOGO_SVG.read_bytes())
            elif path == "/manifest.webmanifest":
                self._json(200, {"name": "Haier AquaLink", "short_name": "AquaLink", "display": "standalone"})
            elif path == "/api/info":
                self._json(200, {
                    "hostname": "aqualink",
                    "version": "1.5.0-dev",
                    "configured": True,
                    "password_required": False,
                    "setup_allowed": False,
                    "on_setup_network": False,
                })
            elif path == "/api/session":
                self._json(200, {"csrf": "preview-csrf"})
            elif path == "/api/status":
                if live_host:
                    try:
                        with urllib.request.urlopen(f"{live_host}/api/status", timeout=3) as r:
                            self._send(200, "application/json", r.read())
                            return
                    except Exception:
                        pass
                self._json(200, pump.status())
            elif path == "/api/wifi/networks":
                self._json(200, {
                    "scanning": False,
                    "ready": True,
                    "error": 0,
                    "networks": [
                        {"ssid": "HomeWiFi-2.4G", "rssi": -47, "secured": True},
                        {"ssid": "GuestNet", "rssi": -68, "secured": False},
                    ],
                })
            elif path == "/api/trace":
                self._json(200, pump.status())
            else:
                self._json(404, {"error": "Not found"})

        def do_POST(self):
            path = self.path.split("?", 1)[0]
            length = int(self.headers.get("Content-Length", "0"))
            raw = self.rfile.read(length) if length else b"{}"
            body = json.loads(raw.decode("utf-8")) if raw else {}
            if path == "/api/command":
                ok, err = pump.apply_command(body.get("control"), body.get("value"))
                if ok:
                    self._json(200, {"accepted": True, "confirmed": False})
                else:
                    self._json(409, {"error": err})
            elif path == "/api/settings/writes":
                with pump.lock:
                    pump.writes_enabled = bool(body.get("enabled"))
                self._json(200, {"accepted": True})
            elif path == "/api/wifi/networks":
                self._json(202, {
                    "scanning": False,
                    "ready": True,
                    "error": 0,
                    "networks": [
                        {"ssid": "HomeWiFi-2.4G", "rssi": -47, "secured": True},
                        {"ssid": "GuestNet", "rssi": -68, "secured": False},
                    ],
                })
            elif path == "/api/preview/state":
                with pump.lock:
                    if "mode" in body:
                        pump.mode = body["mode"]
                    if "preset" in body:
                        pump.preset = body["preset"]
                    if "data_fresh" in body:
                        pump.data_fresh = bool(body["data_fresh"])
                    if "writes_enabled" in body:
                        pump.writes_enabled = bool(body["writes_enabled"])
                self._json(200, pump.status())
            else:
                self._json(200, {"accepted": True})

    return Handler


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", type=int, default=8765)
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--live", default=None, help="Optional live controller URL (read-only status proxy)")
    args = parser.parse_args()
    pump = MockPump()
    server = ThreadingHTTPServer((args.host, args.port), make_handler(pump, args.live))
    print(f"AquaLink UI preview running at http://{args.host}:{args.port}", flush=True)
    server.serve_forever()


if __name__ == "__main__":
    main()
