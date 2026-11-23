# Changelog

All notable changes to **Haier AquaLink** (`HaierSAC3`) are documented here.

## [1.5.0] - 2026-11-23

### Added
- **Live advanced heat-pump telemetry** (matching verified `HaierSAMatter` Modbus decoding):
  - **WATER PUMP** (`ON` / `OFF`, decoded from `(blocks[1][3] >> 8) != 16`, exposed as `observed.water_pump_on`).
  - **COMPRESSOR HZ** (actual inverter frequency in Hz with load bar, decoded from `blocks[3][3] >> 8`, exposed as `observed.compressor_actual_hz`).
  - **SET HZ** (target compressor frequency in Hz, decoded from `blocks[3][2] & 255`, exposed as `observed.compressor_set_hz`).
- **Local UI preview server** (`scripts/preview_ui.py`) for fast local design iteration without flashing.

### Improved
- **Modernized web UI**: Crisp architectural radii, mode-reactive status hero card (`HEAT` / `COOL` / `OFF`), single unified header status pill (`LIVE` / `NO PUMP DATA` / `OFFLINE`) alongside the AquaLink logo (removing duplicate `Connected` + `Live` badges), symmetric full-width target stepper with `°C` tight against the value, and a dedicated single-column **Settings** view accessed from the header.
- **Controls enabled by default**: Removed the manual read-only "Disable controls" lock and `/api/settings/writes` toggle (OTA maintenance pause and fresh bus data safety gates remain enforced).

## [1.4.0] - 2026-11-23

### Improved
- **Zero-config Tailscale (up to 64 peers, 8 simultaneous tunnels)**: Replaced the manual 4-slot preferred-device limit and control-plane reconnect refresh with a compact 64-peer in-RAM tailnet directory and 8 active WireGuard slots (`CONFIG_ML_MAX_PEERS=8`). Any authorized tailnet device sending a DISCO or WireGuard handshake packet (via DERP or direct UDP) is promoted on demand on the first packet, evicting offline/idle slots first and then the least-recently-active session (LRU). Reclaimed ~13.2 KB of unused DERP IPv6/redundant node storage and disabled NVS peer cache RAM so net memory usage stays slightly below `1.3.2`.
- **Cleaner Tailscale Settings UI**: Removed the manual 4-IP preferred-device form; Settings now shows both `http://aqualink` and `http://100.x.y.z` with a live read-only summary of known tailnet devices and active tunnels.
- **Automatic Tailscale discovery in Android app (`HaierAquaLink-1.4.0.apk`)**: Automatically probes MagicDNS (`http://aqualink` or the auto-learned controller hostname) with VPN/Wi-Fi transport detection, fast parallel local LAN probing at home, and automatic cold-tunnel retry on mobile data.
- **Versioned release artifacts**: Embedded version in all release filenames (`HaierSAC3-1.4.0.bin`, `HaierSAC3-usb-1.4.0.bin`, `HaierAquaLink-1.4.0.apk`, `manifest-1.4.0.json`, `SHA256SUMS-1.4.0.txt`, `haier-c3-supermini-1.4.0.zip`) with automatic version cross-checking against `CMakeLists.txt`.

## [1.3.2] - 2026-11-23

### Improved
- **Floating command toast**: Replaced sticky top banner with a fixed bottom floating toast that stays visible while scrolling, updates live with transaction phases (`Settling…`, `Confirming…`), turns green (`Confirmed`) and auto-dismisses once confirmed, and supports tap-to-dismiss.
- **Single contextual water target**: Shows one mode-matched **HEATING TARGET** or **COOLING TARGET** stepper (with live `Current: XX.X °C` hint while adjusting), and hides the stepper with a clean notice when the pump is **OFF**.
- **UPPERCASE modes & reordered presets**: Standardized `OFF` / `HEAT` / `COOL` and `QUIET` / `ECO` / `TURBO` (in that order) across the UI and docs; tapping the already-active mode or preset no longer queues a redundant relay transaction.
- **Snappier status polling**: Reduced dashboard poll interval from `2.0 s` to `1.5 s` for faster confirmation feedback.

## [1.3.1] - 2026-11-23

### Improved
- **~75% lower idle power consumption** (~0.40 W → ~0.10 W at 5 V, ~10 mA on a 12 V buck supply): enabled `WIFI_PS_MIN_MODEM` in normal STA mode while keeping `WIFI_PS_NONE` active during setup SoftAP so RS485 bus monitoring, UI responsiveness, mDNS, and Tailscale remain unaffected.

## [1.3.0] - 2026-11-23

### Added
- **Haier AquaLink branding**: Short, easy-to-type hostname and setup SSID **`aqualink`** (`http://aqualink.local`, mDNS instance `Haier AquaLink`, Tailscale device name `aqualink`), plus official vector logo (`docs/manual/aqualink-logo.svg` & `.png`).
- **Lightweight Android app (`android/`)**: Pure Kotlin WebView + `NsdManager` app (`HaierAquaLink.apk`) with automatic mDNS LAN discovery, automatic fallback to saved Tailscale/remote address, 1-tap `192.168.4.1` setup AP button, OTA `.bin` file chooser, and Docker build (`./scripts/docker-dev.sh android-build`).
- **Reworked thermostat web UI** (`web/index.html`):
  - Fixed stretched status pill and layout alignment on mobile/desktop.
  - Side-by-side Inlet & Outlet water temperature cards with tabular numerals and live **ΔT** readout.
  - One-tap segmented **Mode** (`Off` / `Heat` / `Cool`) and **Preset** (`Eco` / `Quiet` / `Turbo`) buttons synced to observed pump state.
  - **Heating** and **Cooling** target cards with `−` / `+` (`0.5 °C`) steppers, active-mode highlighting, and pre-filled targets.
  - Inline read-only banner with direct **Enable controls** button, plus cleaner card-grouped Settings sections.
- **PWA support**: Added `/manifest.webmanifest` and `/icon.svg` so phones and desktops can install Haier AquaLink via "Add to Home Screen" as a standalone full-screen app.
- **Captive Portal on Setup AP**: Lightweight UDP port-53 DNS responder (active only while setup AP is open) plus HTTP `302` redirects for OS captive-portal probes (`404`, `405`, and non-`192.168.4.1` host requests).
- **WPA2-protected setup hotspot**: Setup Wi-Fi `aqualink` now uses WPA2 (`aqualink`) instead of an open AP, with a printable QR code card in `docs/manual/aqualink-setup-qr.png` (and `.svg`, generated via `scripts/generate_qr.py`).
- **Docker development workflow**: Added `Dockerfile` (`espressif/idf:v5.4.1`), `docker-compose.yml`, `.dockerignore`, and `scripts/docker-dev.sh` matching `toolchain.lock.json`.
- **Standalone relay test firmware**: Added `tools/relay-test/` for quick bench verification of the `GPIO3` relay driver over USB Serial/JTAG (`1`/`0`/`c`/`b`/`s`).
- **Updated documentation**: Refreshed `docs/USER_MANUAL.md`, `docs/QUICKSTART.md`, `docs/openapi.json`, and `README.md` to reflect `1.3.0`.

### Fixed
- **ESP32-C3 SuperMini Wi-Fi stability**: Capped Wi-Fi max TX power to `8.5 dBm` (`esp_wifi_set_max_tx_power(34)`) after `esp_wifi_start()`, resolving `state: auth -> init (0x200)` STA handshake timeouts and phone SoftAP association failures on SuperMini ceramic antennas.
- **Setup AP channel hopping**: Stopped background 5-second STA reconnect attempts while the setup AP is open (`!ap_open`), preventing phones from being dropped mid-association on `aqualink`.

## [1.2.0] - 2026-11-01

### Added
- Native Tailscale-compatible remote access via MicroLink / WireGuard with direct UDP, DISCO/STUN, and TLS-verified DERP relay.
- Four Tailscale peer slots with persistent preferred device IPs (`Settings → Tailscale devices · 4 slots`).
- Dynamic TLS buffers improving running free heap to ~51–52 KB.
- Corrected HW-519 SuperMini UART wiring documentation (`RXD → GPIO4`, `TXD ← GPIO5`, relay `GPIO3`, BOOT `GPIO9`).
