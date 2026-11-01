# Source attribution

HaierSAC3 is adapted from PavelStoyan0v/HaierSAMatter at source commit
`8a168081953ca759806f800fe9e6230ca8b68387` (v2.2.3). The allocation-free portable
Haier core, command decoder, captured-bus fixtures, core tests, and most of the
UART/relay bus adapter are copied from that local checkout. The bus adapter adds
exclusive maintenance ownership for standalone Wi-Fi settings and firmware work.
The unrelated uncommitted `main/matter.cpp` change was not copied or modified.

The original project credits [HaierPi](https://github.com/ktostam/HaierPi) and
[PyHaier](https://github.com/ktostam/PyHaier) for protocol inspiration and helpers.
No additional code was fetched from those projects for this adaptation.

ESP-IDF and managed components retain their own upstream license notices in their
SDK/component distributions. The copied source checkout has no root LICENSE;
this private adaptation does not assign a new open-source license to that code.
Review ownership and licensing before making the repository public.

Native Tailscale support vendors Cameron Malone's MIT-licensed MicroLink and
Csontikka's C3/no-PSRAM adaptations at commit
`0a34e85f1a0483e8bf4cb9951dbf1ac531f9fcf0` of `Csontikka/esphome-tailscale`.
wireguard-lwip and its cryptography retain their embedded license notices.
See `components/microlink/HAIER_INTEGRATION.md` for origin and local changes.
