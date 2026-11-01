# Native Tailscale remote access

Firmware 1.1.0 includes a native, unofficial Tailscale-compatible MicroLink
client on the XIAO ESP32C3. No gateway or other always-on home device is needed.
The ESP joins the tailnet with its own IPv4 address and serves its existing web
page and JSON API on TCP port 80.

## Enrollment

1. Configure home Wi-Fi normally. Set a device password (recommended).
2. Generate an auth key in the intended recipient's tailnet at
   https://login.tailscale.com/admin/settings/keys. Pre-authorize the key if
   machine approval is enabled. Keep it secret.
3. On the local ESP page, open **Settings → Tailscale**, select **Enable
   Tailscale**, enter the key and save. Saving restarts the ESP but sends no
   pump command. The key is stored in device NVS, not the firmware or source.
4. Allow at least one minute. Boot validation completes before VPN startup.
   Outbound DNS, NTP, HTTPS and WireGuard/DERP connectivity are required.
   `waiting_for_time` means NTP has not supplied a valid TLS clock yet.
5. Once connected, note the displayed `100.x.y.z` address. Join the same tailnet
   from the phone, turn home Wi-Fi off and open `http://100.x.y.z` over mobile
   data. Use the usual device password. Verify readings before controls.

Use the VPN IP remotely, not the LAN `.local` hostname. Encryption terminates
on the ESP itself. There is no public port forwarding or external home gateway.
Local access continues when internet/Tailscale is unavailable.

## Experimental C3 limits

### Four device slots (1.2.0)

After enrollment, **Settings → Tailscale devices** explains the four-slot limit
and lists the current occupants. Optional preferred-device fields accept the
phone/computer's Tailscale IPv4 address, available in the Tailscale app. Select
up to four distinct devices; do not enter the controller's own IP. Choices are
saved in NVS and take priority even while the selected device is offline.
Unchosen places fill automatically: online peers replace automatic offline
peers, while offline peers fill otherwise unused places. If the tailnet has
four or fewer visible peers, all can be admitted without manual selections.
The four slots exclude the controller itself.

Saving preferences restarts the controller and re-evaluates the current netmap.
Blank fields restore automatic behavior. Forgetting enrollment clears choices.
Changes to automatic peers' liveness trigger a rate-limited control-map refresh
so unused places can be reconsidered without retaining all session state in RAM.
Selected devices absent from the authorized netmap cannot be admitted; another
automatic device can use the place until that selection becomes available.

Authenticated LAN-only `POST /api/settings/tailscale/peers` accepts:

```json
{"preferred_peers":["100.66.97.119","","",""]}
```

An empty list resets all choices. `/api/status.tailscale` adds `slot_limit`,
`preferred_peers`, and `peer_slots` (name/IP/online/preferred). Preferences
control admission, not full tailnet ACL enforcement.

This is not the official Tailscale client. The integration uses Csontikka's
no-PSRAM fork of MicroLink with four simultaneous WireGuard peer slots, bounded
queues and streaming netmap parsing. Use a small tailnet. There is no subnet
routing, exit node, IPv6 service or forwarding. Decrypted tunnel ingress accepts
only unfragmented IPv4 TCP packets addressed to the ESP itself on port 80.
Ordinary ICMP ping is not supported by this ingress policy.

**Upstream does not enforce Tailscale PacketFilters. Do not rely on grants/ACLs
as the ESP's authorization boundary.** Use a dedicated tailnet of trusted peers
and the device password. Disabling the device password also removes the login
barrier for VPN peers. Do not use this experimental client in a mixed-trust
organization tailnet.

Live enrollment, direct/DERP access, reconnect, memory headroom, OTA under VPN
load and bus/relay timing remain required before handover. A passing build is
not evidence of those tests. Low-memory startup reports a failure and leaves
the local controller running; it does not retry indefinitely.

## Disable or forget

Change enrollment settings from the LAN/AP address; the VPN address is rejected.
Disable and save to retain credentials without running the client. An empty key
field preserves the saved key. To change tailnets, disable and select **Forget
saved key and device identity**, save, then enroll with a new key. Remove the old
machine/revoke its key in Tailscale's admin console too. Factory reset erases
all local and VPN credentials. NVS is not encrypted against physical extraction.

Authenticated `POST /api/settings/tailscale` saves settings and schedules reboot:

```json
{"enabled":true,"auth_key":"tskey-auth-REPLACE","forget":false}
```

Cookie clients require the usual CSRF header. Status includes `tailscale.enabled`,
`has_key`, `state` and `ip`; the key is never returned in status or diagnostics.
Accepted settings do not mean enrollment has succeeded.

Sources: [MicroLink](https://github.com/CamM2325/microlink),
[C3 adaptation](https://github.com/Csontikka/esphome-tailscale).

## Optional external gateway alternative

The ESP continues to work locally without Tailscale. Remote access requires a
separate compatible router, NAS, Raspberry Pi or always-on computer running as a
Tailscale **subnet router**. This alternative does not use the native client.

1. Give the ESP a DHCP reservation, for example `192.168.1.50`.
2. Install Tailscale on the chosen home gateway and your phone/computer. Sign them
   into the intended tailnet, and enable IP forwarding on the gateway according
   to its operating-system instructions.
3. Advertise just the ESP route where supported, for example on Linux:
   `sudo tailscale up --advertise-routes=192.168.1.50/32`.
4. Approve that route in the Tailscale admin console. Configure tailnet grants/ACLs
   so only the intended people/devices can access `192.168.1.50:80`. Review broader
   existing allow rules: a narrow grant does not override another broad allow.
5. Turn off your phone's home Wi-Fi, connect Tailscale over mobile data, and open
   **http://192.168.1.50**. Sign in with the normal device password. Confirm that
   a non-authorized tailnet identity cannot reach it.

Use the ESP's reserved IP remotely; `.local` multicast discovery generally does
not cross the VPN. No router port forwarding or public web exposure is needed.
Keep the subnet router powered and maintain its Tailscale login/key lifetime.
If it is unavailable, the controller still operates normally on home Wi-Fi.

Tailscale encrypts traffic to the subnet router. The final local-network hop to
the ESP is ordinary HTTP and requires a trusted LAN. Remote users still need
the device password, and all pump-control gates remain enforced.

Official setup details:
[Devices without Tailscale](https://tailscale.com/docs/reference/devices-without-tailscale),
[Subnet routers](https://tailscale.com/docs/features/subnet-routers).
