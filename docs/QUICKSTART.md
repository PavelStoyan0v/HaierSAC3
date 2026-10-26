# Your Haier water controller

You need a phone or computer and a **2.4 GHz Wi-Fi network**. Home Assistant and
internet are not needed. The setup Wi-Fi is open; no Wi-Fi password is required.

1. Power the controller. Join the open `haier-c3-xxxxxx` Wi-Fi on its label.
   Your phone may say there is no internet: stay connected.
2. Open **http://192.168.4.1**. Select your home Wi-Fi from the scanned list and enter its password.
   Check **Hidden network** only if your network is hidden, then enter its name.
   The device password is optional: leave it empty for no login, or choose any
   password with no minimum length.
3. Press **Connect** and stay on the setup Wi-Fi while the device checks the
   connection. **Connected** appears only after authentication and an IP address
   are confirmed. Then join your home Wi-Fi and use either displayed link:
   **http://haier-c3-xxxxxx.local** or its numeric IP. There is no automatic redirect.
   The setup hotspot closes ten seconds after confirmed success.
4. If you chose a device password, sign in. Otherwise the controls open directly.
   Check the water readings against the wired
   remote. New installations start in monitoring mode.
5. Have the installer verify the RS485 and relay arrangement. Then enable writes
   under **Settings**. Enabling permission sends no pump command.

Mode, preset and water-target changes show observed results below the controls.
A queued command is not yet applied. Wait for **Confirmed** and check the observed
pump values. If an operation is uncertain, inspect the wired remote before retrying.
Water temperature is not room temperature. Inactive heat/cool targets are kept
only in RAM, and reboot does not replay commands.

## Recovery

- **Wrong Wi-Fi details during first setup:** the page shows the specific failure
  and **Try again**. Setup remains available, inputs are retained, and unsuccessful
  settings are not saved. There is no device login yet. Correct the details and retry.
- **New router or Wi-Fi password:** hold the device button for **3–9 seconds and
  release**. Join the label's setup network, open 192.168.4.1, sign in using your
  existing device password, and change Wi-Fi. The temporary network closes after
  successful connection or ten minutes. Press again if it expires.
- **Forgotten device password:** hold the button for **at least ten seconds and
  release**. Wi-Fi, device password and write permission reset. The printed setup
  network name remains the same. Repeat initial setup; pump writes are disabled.
- **Power/network loss:** the original wired remote remains responsible for
  operation. No stored control request is replayed when the ESP reconnects.
- **Unavailable readings:** check the remote, wiring and controller power.
  Controls remain gated until live, correlated pump data returns.

## Firmware updates

Download a trusted HaierSAC3 release and extract **HaierSAC3.bin**. Sign in, open
Settings, choose that file, and upload. Do not upload `HaierSAC3-usb.bin` or C6
firmware. Keep power connected. Once accepted, wait one minute and reload.
The device checks the image identity/integrity and tests the new boot before
accepting it permanently; a failed boot rolls back to the preceding firmware.
An interrupted upload leaves the currently running firmware selected.

The web page and controls stay local. For access away from home, see
[optional Tailscale setup](TAILSCALE.md); this needs another compatible device
running at home. A router DHCP reservation keeps the ESP's IP consistent.

To change or remove the device login later, open **Settings → Device password**.
Save an empty field to remove login. Wi-Fi settings also provide a scanned network
selector and a separate hidden-network option.
