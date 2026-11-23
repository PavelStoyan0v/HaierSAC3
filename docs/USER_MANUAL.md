# Haier AquaLink User Manual

**Product:** Haier AquaLink (HaierSAC3 firmware on ESP32-C3 SuperMini, 4 MB flash)  
**Firmware:** `1.3.0`  
**Updated:** 23 November 2026

Use this guide to connect Haier AquaLink to your home Wi-Fi, install it as a phone or PC app (PWA), control your heat pump locally or remotely via Tailscale, and recover or update the controller.

The heat pump remains responsible for water temperature regulation, and the original wired remote remains connected normally. Haier AquaLink changes mode, water target, and preset only when pump data is live and controls are explicitly enabled.

---

## Device addresses

| Item | Value |
| --- | --- |
| Setup Wi-Fi (SSID) | `aqualink` (WPA2) |
| Setup Wi-Fi password | `aqualink` |
| Setup page | `http://192.168.4.1` (captive portal redirect active on setup AP) |
| Home network URL | `http://aqualink.local` (or the router-assigned IPv4 address) |
| Remote access (optional) | Built-in Tailscale VPN (`http://aqualink` or `http://100.x.y.z`) |

---

## First-time setup

![Haier AquaLink Setup Wi-Fi QR Code](manual/aqualink-setup-qr.png)

*(Vector version for printing: [aqualink-setup-qr.svg](manual/aqualink-setup-qr.svg). Regenerate with `python3 scripts/generate_qr.py`.)*

1. **Power on Haier AquaLink** (5 V supply or USB-C during bench setup).
2. **Join the setup Wi-Fi**:
   - Point your phone camera at the **QR code** above, **or**
   - Manually join Wi-Fi **`aqualink`** with password **`aqualink`**.
   - Stay connected if your phone says there is no internet.
3. **Open the setup page**:
   - Most phones will show a **"Sign in to network"** captive-portal prompt automatically.
   - If no prompt appears (for example, if Private DNS or a VPN is active on the phone), open a browser and go to **`http://192.168.4.1`** (or any plain `http://` site).
4. **Select your 2.4 GHz home Wi-Fi** from the scan list (tap **Refresh** if needed). Check **Hidden network** only for hidden SSIDs.
5. **Enter your home Wi-Fi password** (use **Show password** to double-check).
6. **Device password (optional)**: Leave empty for direct LAN access with no login, or enter any password you want.
7. Tap **Connect** and stay on `aqualink` while the controller verifies authentication and receives an IP address from your router.
   - If connection fails, read the exact reason and tap **Try again** (your entries are kept and nothing broken is saved).
   - Once **Connected** appears, note the displayed IP address, switch back to your home Wi-Fi, and open **`http://aqualink.local`** or the displayed IP. The `aqualink` setup hotspot closes automatically about 10 seconds after confirmed connection.

---

## Install as an App on your Phone or PC (PWA)

Haier AquaLink includes a built-in Web App Manifest (`/manifest.webmanifest`) and app icon (`/icon.svg`), so you can install it like a native app without any app store:

- **Android (Chrome)**: Open `http://aqualink.local` (or the device IP / Tailscale IP) → tap **`⋮`** → **Add to Home screen** → **Add**.
- **iPhone / iPad (Safari)**: Open the URL → tap **Share** (`↑`) → **Add to Home Screen**.
- **Desktop (Chrome / Edge)**: Open the URL → click the install icon in the address bar (or menu → **Save and share → Install**).

The AquaLink icon appears on your home screen and launches full-screen without the browser toolbar. Firmware updates automatically update the app UI.

---

## Using the controller

### Status card
- **Mode**: Displays the live observed heat-pump mode (**Off**, **Heat**, **Cool**, or **Unavailable**) with a **Live** / **No pump data** status pill.
- **Inlet & Outlet**: Observed water temperatures in °C, plus **ΔT** (outlet minus inlet) when both readings are live. These are **water** temperatures, not room air temperature.
- **Summary strip**: Shows the active **Target** water temperature and active **Preset** (**Eco**, **Quiet**, **Turbo**).

### Controls card
- **Safety lock**: New installations start in **read-only mode** (`Controls disabled (read-only)`). Once the installer has verified the RS485 and relay wiring, tap **Enable controls** in the banner (or under **Settings → Control permission**). Enabling permission sends no pump command.
- **Mode**: One-tap segmented buttons (**Off** | **Heat** | **Cool**), synced to the pump's observed mode.
- **Water target**: Separate **Heating** and **Cooling** target cards with **`−`** / **`+`** (`0.5 °C` step) buttons and **Set** (`5.0`–`60.0 °C` default range; respect your heat pump's own limits). The active mode's card is highlighted.
- **Preset**: One-tap segmented buttons (**Eco** | **Quiet** | **Turbo**), synced to the pump's observed preset.
- **Command status**: Shows the live transaction phase and result at the bottom of the card (`Ready`, `Settling`, `Waiting for acknowledgement`, `Restoring remote`, `Confirming`, and `Confirmed` / error details).

### Confirming each change
1. Make one change at a time and wait for **Confirmed**.
2. Compare the observed mode, target, or preset with the wired remote.
3. For `Uncertain`, `Mismatch`, `Expired`, or `Timed out`, check the observed values and wired remote before retrying. Haier AquaLink never blindly retransmits commands and never replays commands after a reboot.

---

## Remote access away from home (Built-in Tailscale)

Haier AquaLink includes a native Tailscale-compatible client (MicroLink / WireGuard) directly on the ESP32-C3 — **no separate home gateway or port forwarding is required**, and it works behind **CGNAT** (mobile broadband / ISP NAT).

1. From your **home Wi-Fi**, open **Settings → Tailscale**.
2. Create a Tailscale auth key in your Tailscale admin console, paste it into **Auth key**, check **Enable Tailscale**, and tap **Save Tailscale** (the controller restarts).
3. After ~1 minute, reload **Settings → Tailscale** to see the assigned `100.x.y.z` VPN address.
4. Open `http://<tailscale-ip>` (or `http://aqualink` if MagicDNS is enabled) from any enrolled phone or PC anywhere.
5. **4 device slots**: Up to 4 Tailscale peers can connect simultaneously. Slots fill automatically (preferring online devices), or you can pin up to 4 priority phone/PC `100.x` IPs under **Settings → Tailscale devices · 4 slots**.

> **Security note:** The embedded unofficial client does not enforce Tailscale ACL PacketFilters. Use a small trusted tailnet and set a **Device password** in Settings before exposing AquaLink over Tailscale. See [docs/TAILSCALE.md](TAILSCALE.md) for full details.

---

## Recovery & BOOT button

Hold the onboard **BOOT** button (`GPIO9`) after the firmware has booted, then **release** it to trigger the action (never hold BOOT while plugging in power — that enters ROM download mode):

| Hold duration (then release) | Action |
| --- | --- |
| `< 3 seconds` | No action |
| `3 – 9 seconds` | Opens recovery setup Wi-Fi `aqualink` (WPA2 password `aqualink`) for 10 minutes |
| `≥ 10 seconds` | Factory reset: erases Wi-Fi, device password, and disables pump controls (sends no pump command) |

---

## Firmware updates (Browser OTA)

1. Download a release and extract **`HaierSAC3.bin`** (do **not** upload `HaierSAC3-usb.bin` via the browser).
2. Open **Settings → Firmware update**, select `HaierSAC3.bin`, and click **Upload firmware**. Keep power connected.
3. Wait about 1 minute, then reload the page. Pump writes pause during upload and boot verification; if a new image fails to boot cleanly, the bootloader automatically rolls back to the previous working slot.

Use **Settings → System → Download diagnostics** to save bounded bus and device telemetry as JSON for troubleshooting.

---

## Troubleshooting

| Symptom | What to check |
| --- | --- |
| No "Sign in to network" pop-up on `aqualink` | Open `http://192.168.4.1` directly in a browser. On Android/Samsung, a custom **Private DNS** or active phone **VPN/ad-blocker** can suppress the automatic captive-portal prompt. |
| `http://aqualink.local` does not resolve | Use the numeric IP shown during setup (or check your router's DHCP list). Android browsers on some routers do not resolve `.local` mDNS; bookmarking the reserved IP or using Tailscale avoids this. |
| Wi-Fi fails to connect during setup | Ensure your home router provides **2.4 GHz Wi-Fi** (ESP32-C3 does not support 5 GHz). Check the password using **Show password** and tap **Try again**. |
| Controls stay greyed out | Verify **Settings → Control permission** is enabled **and** the Status card shows **Live** pump data. |
| Forgotten device password | Hold **BOOT** for 10+ seconds and release to factory reset, then repeat first-time setup. |

---

## Installer hardware reference (ESP32-C3 SuperMini)

> This pin map applies to the **ESP32-C3 SuperMini (4 MB flash)** firmware. See [docs/HARDWARE.md](HARDWARE.md) for full electrical details.

### Firmware GPIO assignments

| SuperMini Pin | Function | Connection |
| --- | --- | --- |
| **GPIO4** | UART1 RX | Connect straight to tested HW-519 **`RXD`** (3.3 V logic) |
| **GPIO5** | UART1 TX | Connect straight to tested HW-519 **`TXD`** (3.3 V logic) |
| **GPIO3** | Remote isolation relay | Drives low-side NPN transistor base (`HIGH` = isolate remote, `LOW` = reconnect) |
| **GPIO9** | Setup / reset button | Onboard SuperMini `BOOT` button (active low) |
| **GND** | Common ground | Shared between ESP, HW-519 UART side, relay driver emitter/pull-down, and 5 V rail |
| **GPIO18 / 19** | USB Serial/JTAG | Reserved for native USB console (`115200` baud) |

*(Note: On the tested HW-519 RS485 module, `RXD` is the module's output to the ESP receiver and `TXD` is its input from the ESP transmitter — wire straight-through `RXD → GPIO4` and `TXD → GPIO5`, not crossed. Bus parameters: Modbus unit `17` / `0x11`, `9600` baud, `8E1`.)*

### Relay driver circuit (`TDS-05-02-L`, 5 V / 40 mA coil)

Never drive the relay coil directly from `GPIO3`. Use a low-side NPN driver:

- **Q1**: `2N3904` (E-B-C facing flat side, legs down) or `BC547` (C-B-E — verify pinout!)
- **R1**: `510 Ω` – `680 Ω` between `GPIO3` and Q1 Base
- **R2**: `10 kΩ` – `47 kΩ` pull-down between Q1 Base and `GND` (keeps relay released during boot/reset)
- **D1**: `1N4007` (or `1N4148`) flyback diode across coil (**cathode/stripe to `+5 V`**, anode to Q1 Collector / coil pin 1)
- **Relay contacts**: Wire both original remote `A` and `B` through the **COM / NC** pairs (`13–11` and `4–6` on `TDS-05-02-L`) with the pump and HW-519 on the COM side so power loss always reconnects the wired remote.

### Pre-enable verification checklist
1. Unplug ESP power and confirm the original wired remote operates normally.
2. Verify both `COM → NC` contacts stay closed during ESP power-off and boot/reset.
3. Confirm passive **Live** readings (mode, target, inlet/outlet temps) match the wired remote over several polling cycles.
4. Enable controls and supervise a small `0.5 °C` target change before testing mode/preset changes.

---

## Functional wiring overview

![Firmware electrical connections](manual/haier-super-aqua-wiring.svg)

- [Detailed hardware & commissioning guide](HARDWARE.md)
- [Tailscale remote access guide](TAILSCALE.md)
- [HTTP JSON API & OpenAPI spec](API.md)
- [Repository & releases](https://github.com/PavelStoyan0v/HaierSAC3)
