# Local API

The server listens on port 80. [OpenAPI](openapi.json) specifies its endpoints.
Use a trusted LAN or a private VPN; HTTP does not encrypt passwords, sessions,
readings or firmware on the local network. No permissive CORS headers are served.

## Authentication

POST `/api/login` with exactly `{"password":"your device password"}`. The response
sets an HttpOnly, SameSite=Strict cookie and returns `token`, `csrf`, and
`expires_in` (28,800 seconds). At most four sessions exist; the oldest is evicted
when needed. Sessions expire absolutely after eight hours and do not survive reboot.
Failed logins apply global exponential backoff, capped at 32 seconds. Stored
credentials use a random 16-byte salt and PBKDF2-HMAC-SHA256, 60,000 iterations.

Browser POST operations send `X-CSRF-Token` from login or GET `/api/session`.
The supplied UI keeps that token in memory and uses the HttpOnly cookie.
CLI/API clients instead send `Authorization: Bearer <token>`; they do not need a
CSRF header. Cross-site browser mutations are rejected. POST `/api/logout`
revokes the current session. Factory reset removes the device password.

Public GET `/api/info` exposes identity, version, setup availability and the
current Wi-Fi attempt result (no Wi-Fi passwords).
First-setup POST `/api/setup` accepts `ssid`, `wifi_password`, and `password` only
on the open setup interface while unconfigured. After that, Wi-Fi changes need
normal authentication through `/api/settings/wifi`. Wi-Fi accepts 1–32 byte SSIDs,
an empty password for open networks, 8–63 byte passphrases or a 64-digit hex PSK.
Device passwords are 0–128 bytes, with no minimum; empty disables login. Field sizes refer to UTF-8 bytes.

### Connection confirmation

`POST /api/setup` and `POST /api/settings/wifi` return **202** with
`{"accepted":true,"connected":false,"attempt":N}`. This only starts an attempt.
Poll `/api/info` and match `network.attempt` to N. The `network` object contains
`state` (`idle`, `connecting`, `connected`, `failed`), `error`, `connected`, `ip`,
`setup_open`, and `disconnect_reason`. A successful attempt requires matching
SSID authentication, DHCP/IPv4, and successful storage. Association alone, queue
acceptance, or a missing HTTP response never confirms success.

Initial Wi-Fi credentials and the optional device password stay in RAM until
connection is verified. Failure leaves initial setup unconfigured and its AP open
for retry. Existing Wi-Fi settings are retained and restored if a replacement
connection fails. Attempts fail explicitly for authentication failure, missing
network, storage failure, busy state, or a 30-second connection timeout.

The setup page polls the attempt, preserves fields on failure, and resumes its
status after a reload. It never redirects automatically. Hostname and numeric IP
links appear only after confirmed success. The AP closes ten seconds later,
allowing the browser to receive the confirmed IP; mDNS is announced on the station
interface. If status cannot be verified, the page says so and offers retry.

## Network selection and optional login

POST `/api/wifi/networks` starts a scan; poll GET on the same path until
`scanning` is false. Results contain up to 32 unique visible networks, strongest
first, with `ssid`, `rssi`, and `secured`. The unconfigured setup interface can
scan without login; configured devices require a session and CSRF for browser POSTs.
The UI presents these networks in a selector. Manual SSID entry is shown only
when **Hidden network** is checked, both during setup and in Wi-Fi settings.

An empty setup `password` explicitly disables the device login. Setup completion
is stored separately from password presence; old password-protected devices
remain compatible. `/api/info` reports `password_required`. On a configured
password-free device, GET `/api/session` issues a session automatically; the UI
opens directly and still uses same-origin cookies and CSRF for changes.

POST `/api/settings/password` with `{"password":""}` removes login, or supply
any nonempty password up to 128 bytes to enable it. There is no minimum length.
This endpoint requires the current session, revokes sessions after changing the
setting, and never sends a pump command. The CLI skips its password prompt when
`password_required` is false.

## Commands and observations

POST `/api/command` with exactly `control` and `value`, for example:

```json
{"control":"heat_setpoint","value":31.5}
```

Controls: `mode` with `off|heat|cool`, `preset` with `eco|quiet|turbo`, and
`heat_setpoint`/`cool_setpoint` in Celsius at 0.5°C steps within configured limits
(default 5–60°C). JSON bodies are capped at 512 bytes. Extra/duplicate fields,
non-finite numbers, unsupported types, and trailing non-whitespace are rejected.

`200 {"accepted":true,"confirmed":false}` means queued, not applied. Observe
`/api/status` for the current state, transaction result and recent events.
`400` means malformed/unsupported; `401` means authentication or CSRF failed;
`409` means disabled writes, busy, maintenance, stale data or disconnected Wi-Fi;
`503` means resources/maintenance could not be obtained. Do not automatically retry
control requests; a lost HTTP response may mean the command was accepted.

Unknown or stale observations are JSON `null`. `centiC` fields use hundredths of
Celsius. `heat_target_centiC`/`cool_target_centiC` represent the core's remembered
targets and are not proof of an applied command. The web interface polls status
every two seconds while visible and disables controls when the connection fails.

Phase values: 0 listening, 1 settling, 2 awaiting ACK, 3 restoring, 4 confirming.
Result values: 0 none, 1 pending, 2 confirmed, 3 expired, 4 rejected, 5 uncertain,
6 mismatch, 7 bus lost, 8 deadline. Recent events are RAM-only and capped at 32.
Trace adds up to 1024 RX bytes and task-drain timestamps; these timestamps do not
measure physical inter-character spacing. No arbitrary register write is exposed.

POST `/api/settings/writes` with `{"enabled":true}` or false persists permission
without commanding the pump. New devices and factory-reset devices default false.
Disabling cancels queued work. All control gates remain active when enabled.

POST `/api/firmware` with raw `application/octet-stream` HaierSAC3.bin data,
not multipart. The image must be C3-targeted, named HaierSAC3 in its application
descriptor, carry a valid appended SHA256, and fit the release budget/slot.
Successful acceptance schedules reboot. Runtime firmware is unchanged on a failed
upload. This is authenticated upload, not a secure-boot firmware-signing scheme.

The API intentionally differs from the C6's HMAC/port-8070 protocol. Its old CLI
and Home Assistant component are not compatible. Use this repository's client.

## CLI examples

Python's standard library is sufficient; the password is securely prompted:

```sh
python scripts/device_api.py --host haier-c3-xxxxxx.local status
python scripts/device_api.py --host 192.168.1.50 writes enable
python scripts/device_api.py --host 192.168.1.50 heat_setpoint 31.5
python scripts/device_api.py --host 192.168.1.50 mode heat
python scripts/device_api.py --host 192.168.1.50 preset quiet
python scripts/device_api.py --host 192.168.1.50 trace --out trace.json
python scripts/device_api.py --host 192.168.1.50 firmware dist/haier-c3-1.0.3/HaierSAC3.bin
```

For scripts, use `--password-file /private/device.key` with appropriate filesystem
permissions. Do not put the password in a command-line argument or shell history.

Native VPN: `/api/status` includes `tailscale` with `enabled`, `has_key`, `state`
and assigned `ip`. Authenticated LAN-only `POST /api/settings/tailscale` takes
`{"enabled":true,"auth_key":"tskey-auth-REPLACE","forget":false}` and schedules
a reboot. An empty key preserves the saved key. `forget=true` requires disabling
and clears enrollment/identity on reboot. Never put a real key in shell history.
See [Tailscale setup and limits](TAILSCALE.md).
