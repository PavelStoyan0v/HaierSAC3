# Validation and handover gate

## Preferred peer slots 1.2.0 (2026-11-01)

Built and installed on SuperMini GPIO4/5. Four places auto-fill, preferring
online peers; up to four saved Tailscale IPv4 choices override automatic peers,
including while offline. Live test saved Samsung A52 and offline Prague,
rebooted, and confirmed both appeared as preferred with two automatic peers.
Restored the original four blank preferences and confirmed four automatic
occupants. Duplicate/non-Tailscale/self-address requests returned HTTP 400.
Seven native suites, twelve Python tests, UI save/error/edit tests, and the
phone-size browser regression pass. The choice parser rejects malformed and
overflowing octets without sscanf, and uses NVS for reboot persistence.

Enabled ESP-IDF dynamic TLS buffers without shrinking TLS record limits.
Final image is 1,220,720 bytes; 810,896 bytes spare per OTA slot. During the
observed post-boot VPN test free heap was approximately 51–52 KB, with minimum
35,928 bytes (previous static-buffer run reached 1,396 bytes). These are short
live measurements, not long-term minima. TLS-verified DERP connected, all three
online peers obtained sessions, and HTTP /api/info succeeded through the VPN
at 100.67.66.43. Writes stayed disabled; no pump commands were sent. Long soak,
larger tailnets and pump control under VPN load remain unverified.

## SuperMini Tailscale installation (2026-11-01)

Rebuilt native Tailscale 1.1.0 with RX GPIO4 and TX GPIO5; application
1,215,920 bytes, 815,696 bytes spare per OTA slot. Uploaded over the supported
OTA endpoint to haier-c3-c3be90 at 192.168.0.222. The controller remained online
past 60 seconds after reboot, version/pin diagnostics matched, and free heap
was approximately 150 KB with VPN disabled. Writes remained disabled and no
pump command was sent. Tailscale is disabled with no enrollment key stored.
Before AND after upload, this session observed zero RX bytes and unavailable
pump readings; this test does not validate present bus wiring or control.
Live tailnet enrollment and resource use with the VPN enabled remain untested.

## Native Tailscale 1.1.0 (2026-10-31)

Pinned ESP-IDF 5.4.1 XIAO C3 build passes: application 1,215,936 bytes,
below the 1,677,721-byte release budget, with 815,680 bytes free per OTA slot.
Static DRAM is approximately 121 KB; this is not a runtime VPN heap measurement.
Six native suites pass, including tunnel HTTP-only ingress (wrong address/port,
UDP, IPv6, truncation, fragments and variable IPv4 header length). Twelve Python
API/package tests, embedded UI tests and the phone-size Chrome regression pass.
Existing MSVC conversion/deprecation warnings in core/auth remain unchanged;
the vendored client also emits upstream unused-variable warnings.

Live installation was attempted only as far as reachability checks: the device
hostname did not resolve, its last IP 192.168.0.152 timed out, and no ESP USB
serial port was present. No 1.1.0 image was flashed, and no tailnet was joined.
Native enrollment, direct/DERP traffic, reconnect/key expiry, memory pressure,
VPN-loaded bus/relay deadlines and OTA with VPN running remain UNVERIFIED.
The client is disabled by default. See TAILSCALE.md for PacketFilter limitations.

## Earlier controller validation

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
