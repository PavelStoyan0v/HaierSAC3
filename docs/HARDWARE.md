# Wiring and initial checks

Target: ESP32-C3 SuperMini, verified 4 MB flash. Connections are configurable under
`idf.py menuconfig` → Haier hardware and protocol. Defaults:

| Function | GPIO / configuration |
|---|---|
| UART1 RX from tested HW-519 RXD / receiver output | GPIO4 |
| UART1 TX to tested HW-519 TXD / transmit input | GPIO5 |
| Remote isolation relay | GPIO3; HIGH isolates, LOW reconnects |
| Optional RS485 DE | Disabled (`-1`); GPIO6 is suitable if enabled |
| Setup/reset BOOT button | GPIO9, active low |
| USB Serial/JTAG | GPIO18/19, reserved |
| LED | Disabled; no RGB dependency |
| Protocol | Unit 17, 9600 baud, 8E1 |

The tested HW-519 uses RXD as its output to the ESP receiver and TXD as its
input from the ESP transmitter. Earlier cross-wiring instructions were wrong
for this board. Leave GPIO5 disconnected for passive monitoring; transmit and
relay operation still require supervised validation. PE is not connected to
UART GND on the tested module; leave PE disconnected and share pump signal GND
with module UART GND and ESP GND. The module has been observed receiving at
3.3 V, but genuine MAX485 operation is specified at 5 V: this is not validation
of production voltage margins. Never apply 5 V UART outputs to the ESP.

GPIO16/17 from the C6 wiring are not usable here. Compile-time checks reject
overlapping GPIOs and flash/USB/strap assignments for bus signals. GPIO9 is
reserved for the button; reset is performed after release to avoid ROM download.
GPIO4/5 are available when external JTAG is not being used. See the
[ESP32-C3 datasheet](https://documentation.espressif.com/esp32-c3_datasheet_en.html).

```text
Pump A/B ----+---- normally closed TWO-POLE relay ---- original remote A/B
             |
             +---- RS485 transceiver ---- UART1 on C3
```

Disconnect **both A and B of the remote branch together** during a transaction.
The ESP transceiver stays on the pump side. The relay must reconnect the remote
when unpowered; use an external pull-down on the relay control so boot/reset
also selects the connected state. Verify the actual relay module's polarity;
adjust configuration and pull resistor together if it differs.

Use a 3.3 V compatible UART interface; ESP GPIOs must not receive 5 V logic.
Retain the known working transceiver, relay and power arrangement from the C6
assembly, changing ESP GPIO wiring as above. Establish required signal reference
and power per the transceiver module's specifications. Keep pump-bus wiring away
from mains wiring and use the existing suitable isolated power supply.

Before enabling writes:

1. Remove ESP power and prove the original remote still operates.
2. Check relay startup/reset polarity and both normally closed contacts.
3. Verify passive mode, water temperatures and target against the remote over
   multiple complete polling cycles. No active bus scan is used.
4. Confirm UART parity, direction control and absence of unexpected frame errors.
5. Enable writes explicitly, test one small setpoint change, and observe its ACK,
   remote reconnection and confirmed reading before testing mode changes.

The retained core requires two correlated cycles, a fresh R241 opportunity,
30 ms quiet gap within the original 100 ms window, 1000 ms relay settling,
300 ms ACK limit, and 50 ms restore settling. Its independent two-second guard
disconnects TX and reconnects the remote. The exact configured trailing
unit-16/register-0x10CD poll may be recognized without extending the window.
Lost ACKs are reconciled from subsequent observations, never blindly retransmitted.

Firmware updates, settings persistence and factory reset acquire exclusive bus
maintenance and wait for the bus worker to acknowledge that TX is disconnected
and the remote is connected before flash work begins. There is no direct raw-TX API.
