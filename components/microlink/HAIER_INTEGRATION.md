# Vendored MicroLink

Source: https://github.com/Csontikka/esphome-tailscale/tree/0a34e85f1a0483e8bf4cb9951dbf1ac531f9fcf0/microlink/components/microlink

Underlying client: https://github.com/CamM2325/microlink (Cameron Malone).
The ESPHome fork includes no-PSRAM streaming netmap parsing and single-core
task placement required for ESP32-C3. No ESPHome or telemetry component is used.
MIT licenses and wireguard-lwip's BSD license are retained in this directory.

Local changes: native-IDF include handling, bounded small-device queues,
local-only TCP/80 tunnel ingress, no global cJSON allocator replacement on C3.
A compact in-RAM directory tracks up to 64 authorized tailnet peers from the
fresh netmap (including PeersChanged/PeersRemoved/PeersChangedPatch deltas and
authoritative sweeps), while 8 active WireGuard slots serve simultaneous
sessions. Any authorized directory peer that sends a DISCO packet or a valid
WireGuard handshake initiation (via DERP or direct UDP) is promoted on demand
into an active WireGuard slot, evicting offline/idle slots first and then the
least-recently-active session. Unused DERP IPv6/redundant node storage and NVS
peer caching are trimmed so the larger directory and 8 slots stay within the
same C3 DRAM footprint. Dynamic ESP-IDF TLS buffers reduce idle VPN memory
consumption.
Auth keys are supplied at runtime by the Haier settings API, not Kconfig.
Cellular, upstream configuration HTTP server, exit routing and forwarding are
disabled. The existing authenticated Haier HTTP server binds to the WG netif.

The upstream client does not enforce Tailscale PacketFilters. This integration
must not advertise ACL/grant parity with the official client. Use a dedicated
small tailnet of trusted peers and enable the device password. Up to 64 tailnet
peers are tracked with 8 simultaneous active WireGuard sessions promoted on
demand. Treat this C3 integration as experimental until enrollment, DERP/direct
paths, recovery and long-running bus timing are tested.
