# Optional access away from home

The ESP continues to work locally without Tailscale. Remote access requires a
separate compatible router, NAS, Raspberry Pi or always-on computer running as a
Tailscale **subnet router**. There is no Tailscale client or credential on the ESP.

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
