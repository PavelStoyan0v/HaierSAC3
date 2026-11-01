# Vendored MicroLink

Source: https://github.com/Csontikka/esphome-tailscale/tree/0a34e85f1a0483e8bf4cb9951dbf1ac531f9fcf0/microlink/components/microlink

Underlying client: https://github.com/CamM2325/microlink (Cameron Malone).
The ESPHome fork includes no-PSRAM streaming netmap parsing and single-core
task placement required for ESP32-C3. No ESPHome or telemetry component is used.
MIT licenses and wireguard-lwip's BSD license are retained in this directory.

Local changes: native-IDF include handling, bounded small-device queues,
local-only TCP/80 tunnel ingress, no global cJSON allocator replacement on C3.
Peer admission fills four places from the fresh netmap, preferring online
peers. Four saved user choices override automatic admission even while offline;
automatic peers cannot evict chosen peers. Historical peers are not preloaded.
Liveness changes request a rate-limited map refresh to reconsider automatic
places. Dynamic ESP-IDF TLS buffers reduce idle VPN memory consumption.
Auth keys are supplied at runtime by the Haier settings API, not Kconfig.
Cellular, upstream configuration HTTP server, exit routing and forwarding are
disabled. The existing authenticated Haier HTTP server binds to the WG netif.

The upstream client does not enforce Tailscale PacketFilters. This integration
must not advertise ACL/grant parity with the official client. Use a dedicated
small tailnet of trusted peers and enable the device password. Four simultaneous
WireGuard peers are supported. Treat this C3 integration as experimental until
enrollment, DERP/direct paths, recovery and long-running bus timing are tested.
