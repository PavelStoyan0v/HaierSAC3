# Haier AquaLink (`HaierSAC3`)

Standalone Haier heat-pump **water** controller for an **ESP32-C3 SuperMini (4 MB flash)** with a phone-friendly PWA web UI, captive-portal Wi-Fi setup, rollback OTA updates, and built-in Tailscale remote access (works behind CGNAT with no separate home gateway).

- **Hostname / LAN URL**: `http://aqualink.local`
- **Setup Wi-Fi**: SSID `aqualink` · WPA2 password `aqualink` · `http://192.168.4.1`
- **SuperMini GPIO map**: `GPIO4` RX (from HW-519 `RXD`), `GPIO5` TX (to HW-519 `TXD`), `GPIO3` relay driver (`2N3904` low-side), `GPIO9` onboard `BOOT` button.
  *(The earlier XIAO prototype used `GPIO20`/`GPIO21` for UART; see [docs/HARDWARE.md](docs/HARDWARE.md) before referencing XIAO schematics.)*

Features: OFF/HEAT/COOL segmented controls, contextual `0.5 °C` water target stepper, QUIET/ECO/TURBO presets, floating live confirmation toast, live Inlet/Outlet/ΔT water temperatures, optional device password, lightweight Android app + PWA shortcut, local JSON API, bounded diagnostics, browser OTA with automatic rollback, and native Tailscale (4 peer slots). The original wired remote remains connected normally through a 2-pole NC relay and the heat pump remains responsible for water regulation.

This project is a standalone adaptation of [HaierSAMatter](https://github.com/PavelStoyan0v/HaierSAMatter). The portable protocol core and bus safeguards are retained; Matter, Bluetooth, MQTT, Zigbee, schedules, DHW, room PID, and historical storage are omitted.

## Start here

- **End user**: [User Manual](docs/USER_MANUAL.md) · [Quick Start](docs/QUICKSTART.md) · [Printable Setup QR Code](docs/manual/aqualink-setup-qr.png)
- **Hardware / builder**: [Wiring & Commissioning](docs/HARDWARE.md) · [Functional Wiring SVG](docs/manual/haier-super-aqua-wiring.svg)
- **Remote access**: [Tailscale Setup & Security Limits](docs/TAILSCALE.md)
- **Integrator**: [API & CLI](docs/API.md) · [OpenAPI Spec](docs/openapi.json)
- **Release history**: [CHANGELOG.md](CHANGELOG.md) · [Validation](docs/VALIDATION.md) · [Attribution](NOTICE.md)

![Haier AquaLink Setup Wi-Fi QR Code](docs/manual/aqualink-setup-qr.png)

## Build with Docker (recommended)

The repo ships a pinned **ESP-IDF 5.4.1** Docker environment ([Dockerfile](Dockerfile), [docker-compose.yml](docker-compose.yml), [scripts/docker-dev.sh](scripts/docker-dev.sh)) matching `toolchain.lock.json` (`4c2820d377d1375e787bcef612f0c32c1427d183`):

```sh
# Build release firmware + dist/haier-c3-supermini-1.3.2/ package
./scripts/docker-dev.sh build

# Build lightweight Android APK -> dist/HaierAquaLink.apk
./scripts/docker-dev.sh android-build

# Flash over USB (defaults to SERIAL_PORT=/dev/ttyACM0)
./scripts/docker-dev.sh flash

# Optional: build & flash standalone GPIO3 relay bench-test firmware (tools/relay-test/)
./scripts/docker-dev.sh relay-build
./scripts/docker-dev.sh relay-flash

# Open an interactive ESP-IDF shell inside Docker
./scripts/docker-dev.sh shell
```

## Build natively (without Docker)

ESP-IDF **5.4.1** at commit `4c2820d377d1375e787bcef612f0c32c1427d183` is required (`espressif/mdns` pinned to `1.1.0`).

Linux:
```sh
bash scripts/bootstrap.sh
export IDF_TOOLS_PATH="$PWD/.tools/idf"
source .sdk/esp-idf/export.sh
bash scripts/build.sh
```

Windows PowerShell:
```powershell
./scripts/build.ps1 -Bootstrap -Python python
```

Build outputs are exported to `dist/haier-c3-supermini-1.3.2/` with SHA256 checksums, `manifest.json`, size report, and ZIP archive:
- `HaierSAC3.bin` — application-only image for **browser OTA** (preserves settings).
- `HaierSAC3-usb.bin` — merged **initial USB installation** image at flash offset `0x0` (overwrites bootloader, partition table, and OTA metadata; never upload via browser OTA).

## Initial USB installation

```sh
python -m esptool --chip esp32c3 --port /dev/ttyACM0 write_flash 0x0 dist/haier-c3-supermini-1.3.2/HaierSAC3-usb.bin
```

Open the USB console at `115200` baud for `haier status`, `haier registers`, `haier label`, `haier setup`, `haier reset`, and `haier writes enable|disable`. New devices start with writes disabled (`writes=0`).

## Tests

```sh
python3 tests/run_native.py
python3 -m unittest discover -s tests -p 'test_*.py' -v
node tests/web_test.js
```

Browser regression (Playwright):
```sh
npm ci
npx playwright install chromium
npm run test:browser
```
