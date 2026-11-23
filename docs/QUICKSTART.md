# Haier AquaLink — Quick Start

You need a phone or computer and a **2.4 GHz Wi-Fi network**. No Home Assistant, hub, or cloud account is required.

![Haier AquaLink Setup Wi-Fi QR Code](manual/aqualink-setup-qr.png)

## 1. Connect to Wi-Fi
1. Power on Haier AquaLink.
2. Scan the QR code above — or join Wi-Fi **`aqualink`** with password **`aqualink`** (WPA2). Stay connected if your phone says there is no internet.
3. Tap the **"Sign in to network"** pop-up, or open **`http://192.168.4.1`** in your browser.
4. Pick your 2.4 GHz home Wi-Fi from the list and enter its password (check **Hidden network** only for hidden SSIDs).
5. Optionally set a **Device password** (or leave empty for no login).
6. Tap **Connect** and wait on `aqualink` until **Connected** appears with your LAN IP.
7. Switch back to your home Wi-Fi and open **`http://aqualink.local`** (or the displayed numeric IP). The setup hotspot closes automatically 10 seconds later.

## 2. Add to your Home Screen (App Mode)
- **Android (Chrome)**: Open `http://aqualink.local` → **`⋮`** → **Add to Home screen**.
- **iPhone (Safari)**: Open `http://aqualink.local` → **Share** → **Add to Home Screen**.

## 3. Enable Controls (After Wiring Verification)
New controllers start in **read-only mode**. Verify that the live Mode, Inlet, Outlet, and Target readings match the wired remote and that the installer has verified the RS485 + relay wiring, then tap **Enable controls** (this sends no pump command).

## 4. Remote Access (Optional, Works Behind CGNAT)
Open **Settings → Tailscale** from your home Wi-Fi, paste a Tailscale auth key, enable Tailscale, and save. No separate home gateway or port forwarding is needed. See [TAILSCALE.md](TAILSCALE.md).

## Recovery
- **Change Wi-Fi later**: Hold the **BOOT** button (`GPIO9`) for **3–9 seconds and release** → join `aqualink` (password `aqualink`) → open `http://192.168.4.1`.
- **Factory reset (clears Wi-Fi & device password)**: Hold **BOOT** for **10+ seconds and release**.
- **Firmware updates**: Extract **`HaierSAC3.bin`** from a release and upload under **Settings → Firmware update** (never upload `HaierSAC3-usb.bin` in the browser).

See [USER_MANUAL.md](USER_MANUAL.md) for the complete guide.
