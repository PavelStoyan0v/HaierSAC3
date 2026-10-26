# Validation and handover gate

This is a new C3 adaptation. The C6 project's pump tests are evidence for the
retained protocol core, not proof that this C3 assembly is validated.

## Automated verification

Verified on 2026-10-26: the pinned ESP-IDF 5.4.1 Windows C3 build passes without
compiler warnings. The 899,120-byte application passes project/chip/SHA256 and
size validation, with 1,132,496 bytes spare per slot. Static DRAM use is 115,154
bytes (35.84% of the linker's 321,296-byte DRAM region). These are build figures,
not measured runtime free heap.

All three native test executables pass (protocol/core, authentication/session,
and OTA image policy), as do 12 Python client/packaging tests and the embedded
JavaScript UI scenarios. GitHub's Ubuntu portable-test job also passes. The
separate Linux firmware CI job publishes its build/package result in Actions.

Run the native core tests (including captured bus traffic, lost ACK, power-on
sequencing, disabled writes and disconnect cancellation), native authentication
tests, Python packaging/partition/client tests, and JavaScript browser-model tests.
Build with the pinned IDF, retain the memory report, enforce the 1.6 MiB image
budget, validate image identity/SHA256, and retain dependency locks/checksums.

## Hardware acceptance

Version 1.0.4 setup-flow acceptance passed on the actual C3 (2026-10-26):

- Wrong password: explicit authentication failure, unconfigured state retained,
  no unsuccessful credentials saved, and AP available for retry.
- Missing network: explicit not-found failure with the same fresh-setup behavior.
- Retry with a valid home-network key: authentication, DHCP/IPv4 and persistence
  confirmed before success; the AP closed after the ten-second confirmation window.
- HTTP, mDNS and Windows hostname resolution all reached the same confirmed LAN
  address from a computer connected to the home Wi-Fi, independently of the AP.
- A one-character optional device password was saved and successfully authenticated.
- An authenticated Wi-Fi change with an invalid replacement password failed and
  restored the previous working connection and LAN HTTP access.
- After testing, setup was factory-reset and verified unconfigured with its open
  setup AP available. The computer was left on its original home Wi-Fi.

The full browser regression covers queue acceptance without success, association
without DHCP, authentication failure, timeout, status loss, retry, and reloading
mid-attempt. Hostname/IP links remain absent until confirmation and navigation is
always explicit. These cases now run in CI with a locked Playwright dependency.
Five native test executables and 12 Python helper tests also pass. Device-specific
credentials, SSIDs and LAN addresses are kept out of this repository's test record.

Version 1.0.3 was application-only flashed and verified on COM13. The real radio
scan completed with four unique visible networks and error=0; HTTP GET on the
scan endpoint returned 200 with those results. Setup info returned version=1.0.3,
configured=false and setup_allowed=true. Pump writes remained disabled with sent=0.
The nearby SSIDs are retained only in ignored local diagnostics, not this repository.

The full mobile-width Chrome regression passes: Haier Super Aqua header with no
filler footer, visible-network selection, hidden-network manual entry, scan
failure/retry, blank and one-character setup passwords, automatic password-free
entry, short-password login, and adding/removing the device password. Four native
executables, 12 Python tests and the embedded JS regression also pass. Existing
device credentials were preserved by the update; no test Wi-Fi settings or
authentication changes were submitted to the physical device.

Version 1.0.2 corrects setup-interface detection for IPv4-mapped IPv6 HTTP sockets.
After application-only flashing and verification, `haier setup-check` made a real
HTTP request to the AP address and received HTTP 200 with version=1.0.2,
configured=false and setup_allowed=true. The UI regression shows the setup form
for this response. Native tests cover IPv4, mapped IPv6 and rejection of other
interface addresses. No Wi-Fi credentials or pump commands were submitted by this check.

Version 1.0.1 was application-only flashed to ota_0 on COM13, preserving NVS and
OTA metadata. Written data verification passed. The running Wi-Fi driver reports
`setup_open=1 setup_auth=open`; console status still reports writes=0 and sent=0.
Its application is 898,800 bytes and the packaging/client/UI checks pass. Setup
network access no longer needs a Wi-Fi password; normal device login is retained.

- [x] USB flash the verified C3 on COM13 and verify written data (2026-10-26).
      The prior 4 MB flash was backed up locally in ignored `private/` storage.
      USB console startup and handover label retrieval succeeded. Status reported
      writes=0, online=0, fresh=0, sent=0, confirmed=0 before Wi-Fi setup.
      Device-specific setup credentials remain private and are not in this repository.
- [ ] Check physical reset/button behavior and recovery on the assembled device.
- [ ] Verify 3.3 V logic, relay polarity, startup state, and remote operation with
      USB/controller power removed. Prove both A/B remote contacts reconnect.
- [ ] First setup from a phone; 2.4 GHz Wi-Fi; correct and incorrect credentials;
      maximum-length SSID/password; setup AP shutdown; setup-button recovery;
      changed router; forgotten-password reset and preservation of printed label.
- [ ] Login throttling, cookie/CSRF protection, logout, session expiry and four
      simultaneous sessions; verify no Wi-Fi or password secret appears in status.
- [ ] Monitor with internet disconnected and compare readings with the remote.
- [ ] Disconnect pump data and Wi-Fi; verify unavailable readings, rejected control,
      queue cancellation and no command replay after reconnection/reboot.
- [ ] Enable permission and verify no command is emitted; test one small target
      change, then off/heat/cool and each preset under supervision. Confirm ACK,
      restored remote and observed state; test uncertain-ACK recovery.
- [ ] OTA: good image; C6 image; wrong project; oversized/corrupt image; interrupted
      transfer; power interruption; good boot; deliberate failed-boot rollback.
      Verify writes stay paused throughout upload and boot verification.
- [ ] Load with multiple browser sessions and diagnostics downloads; record minimum
      free heap and task stack high-water marks; confirm no UART overflow or
      watchdog reset under load. Runtime heap must remain above 24 KiB.
- [ ] If used, access through Tailscale from mobile data; verify tailnet access
      restrictions and local operation when the subnet router is unavailable.
- [ ] Complete a **48-hour soak** with the intended assembly and verify continued
      remote operation, stable heap, polling freshness and recovery behavior.

Boot rollback tests firmware health, not the presence of a running pump or router.
A new image is accepted after 30 seconds if the server is allocated, the bus worker
is progressing and free heap is above 24 KiB. It rolls back if that cannot be
established by 60 seconds. Physical pump validation is still mandatory before
giving the assembled controller to the recipient.
