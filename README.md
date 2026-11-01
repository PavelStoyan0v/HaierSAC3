# HaierSAC3

Standalone Haier heat-pump **water** control for an ESP32-C3 SuperMini with 4 MB flash.
Current firmware uses GPIO4 RX from HW-519 RXD, GPIO5 TX to HW-519 TXD,
GPIO3 relay and GPIO9 BOOT.
Use a phone browser on the home network: no Home Assistant, app, broker, or cloud.

Features: off/heat/cool, separate 0.5°C water targets, eco/quiet/turbo, inlet/outlet
temperatures, password login, local JSON API, bounded diagnostics, Wi-Fi setup,
and browser firmware updates with rollback. The original wired remote remains
connected normally and the pump remains responsible for temperature regulation.

This is a separate adaptation of [HaierSAMatter](https://github.com/PavelStoyan0v/HaierSAMatter).
The portable protocol core and bus safeguards are retained. Matter, Bluetooth,
MQTT, Zigbee, schedules, DHW, room PID, and historical storage are omitted.

## Start here

- Recipient: [Quick start](docs/QUICKSTART.md).
- Builder: [Wiring and initial validation](docs/HARDWARE.md).
- Integrator: [API and CLI](docs/API.md), [OpenAPI](docs/openapi.json).
- Remote access: [Native Tailscale setup and security limits](docs/TAILSCALE.md).
  No extra home gateway required. Four device slots fill automatically; saved
  user choices override automatic admission, including while offline.
  Experimental client: full Tailscale PacketFilter enforcement is not supported.
- Verification status: [Validation](docs/VALIDATION.md).
- Copied-source origin: [Attribution](NOTICE.md).

The attached device was identified on COM13 as ESP32-C3 revision 0.4, single-core
160 MHz, 4 MB embedded XMC flash, native USB Serial/JTAG. Identification did not
write firmware. HaierSAC3 has since been USB-flashed to this board, the written
data verified by esptool, and console startup checked with writes disabled and
zero commands sent. Pump integration and the remaining physical acceptance
checks are pending; consult the validation checklist before handover.

The verified 1.0.0 Windows build used 899,120 bytes, with over 1 MiB spare in
each OTA slot. Each release includes its current size report and manifest; actual
free heap and stack headroom are exposed by the API and must be checked on the assembly.

Version 1.0.1 makes setup Wi-Fi open while retaining device-login authentication
for normal controls and Wi-Fi changes after initial setup.
Version 1.0.2 fixes setup-page detection on dual-stack sockets, verified with a
real HTTP request through the board's setup IP. `haier setup-check` prints this response.

## Build

ESP-IDF **5.4.1** at commit `4c2820d377d1375e787bcef612f0c32c1427d183`
is required. The mDNS component is pinned to 1.1.0. SDK files and tools stay in
ignored `.sdk/` and `.tools/` directories. No ESP-Matter SDK is needed.

On Linux, install Git, CMake, Ninja, a C++ compiler, Python/venv/pip, flex, bison,
gperf, ccache, libffi-dev, libssl-dev, and libusb-1.0-0. Then:

```sh
bash scripts/bootstrap.sh
export IDF_TOOLS_PATH="$PWD/.tools/idf"
source .sdk/esp-idf/export.sh
bash scripts/build.sh
```

Windows PowerShell, with Git and Python 3.11 available:

```powershell
./scripts/build.ps1 -Bootstrap -Python python
```

Subsequent builds can omit `-Bootstrap`. The build checks the exact IDF commit.
Use `idf.py menuconfig` in the configured SDK environment for hardware settings.

The application budget is 1,677,721 bytes (1.6 MiB), enforced during packaging.
Two 1,984 KiB OTA slots occupy `0x20000..0x210000` and `0x210000..0x400000`.
Wi-Fi, password hash, and write permission occupy NVS. The former setup-identity
partition remains reserved for layout compatibility; setup Wi-Fi is now open.
Gzip web assets are
embedded in each firmware image; there is no filesystem or CDN.

Build outputs are in `dist/haier-c3-1.0.4/`, with SHA256 checksums, flash offsets,
memory report, and a ZIP. `HaierSAC3.bin` is the OTA application;
`HaierSAC3-usb.bin` is the merged initial USB image. Neither contains device secrets.

## Initial USB installation (deliberate hardware step)

Check the board and wiring first. Back up any existing firmware/data you need;
these offsets replace its bootloader, partition table and first application.
With the C3 connected, choose the actual port (COM13 was observed here):

```sh
python -m esptool --chip esp32c3 --port COM13 write_flash 0x0 dist/haier-c3-1.0.4/HaierSAC3-usb.bin
```

There is no automatic erase, flash, or pump write in any build script. If migrating
from unrelated firmware, deliberately erase old NVS/OTA data after backing up, or
use a full erase for a fresh device.
Open the USB console at 115200 baud and run `haier label` to print the per-device
setup network, setup URL, and home-network hostname. No setup Wi-Fi password is
required. The normal device-login password is still chosen during setup. New
devices start with writes disabled.

The merged USB image is for **initial installation only**: its padded data regions
overwrite saved Wi-Fi, login, OTA metadata and the reserved setup-identity data.
Use browser OTA for routine updates to preserve configuration.

Console: `haier status`, `registers`, `label`, `setup`, `reset`, and
`writes enable|disable`. All are prefixed by `haier`. USB access is trusted physical
access. No boot or reconnect path replays heating commands.

## Tests

```sh
python tests/run_native.py
python -m unittest discover -s tests -p 'test_*.py' -v
node tests/web_test.js
```

Use a C++17 host compiler. On Windows run from a Visual Studio x64 developer
terminal (the runner selects `cl`), or set `CXX` to a GCC/Clang command.
CI builds the pinned C3 SDK, reports flash/static RAM and enforces the image budget.
Runtime heap telemetry and physical validation remain part of the handover checks.

The full browser regression also runs in CI, including incorrect credentials,
retry, DHCP confirmation, status loss and reload during setup. Locally:

```sh
npm ci
npx playwright install chromium
npm run test:browser
```

HTTP is intended for a trusted home LAN. Passwords and sessions are not encrypted
on that LAN. Optional Tailscale encrypts the remote tunnel to the subnet router;
its final hop to the ESP still uses local HTTP. Do not port-forward the web server.

Version 1.0.3 uses Haier Super Aqua branding, scans visible Wi-Fi networks for
selection, reserves manual SSID entry for hidden networks, and supports optional
device passwords with no minimum length. Leave the setup password field empty
for direct access, or change/remove it later in Settings. Existing logins are preserved.

Version 1.0.4 verifies Wi-Fi authentication and DHCP before saving setup or showing
connection links. Failures keep setup available with explicit retry; no automatic
redirect is used. Failed Wi-Fi changes restore the previous working configuration.
