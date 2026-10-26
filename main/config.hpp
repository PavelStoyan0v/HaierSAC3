#pragma once
#include "sdkconfig.h"
#include "haier/core.hpp"
namespace board {
constexpr int rx = CONFIG_HAIER_RX_PIN, tx = CONFIG_HAIER_TX_PIN;
constexpr int relay = CONFIG_HAIER_RELAY_PIN, button = CONFIG_HAIER_BUTTON_PIN;
constexpr int de = CONFIG_HAIER_DE_PIN; // -1: Waveshare automatic direction
constexpr int relay_isolate = CONFIG_HAIER_RELAY_ACTIVE_LEVEL;
constexpr int de_transmit = CONFIG_HAIER_DE_ACTIVE_LEVEL;
inline haier::Config protocol() {
    haier::Config c;
    c.unit = CONFIG_HAIER_UNIT_ID; c.quiet_ms = CONFIG_HAIER_QUIET_MS;
    c.settle_ms = CONFIG_HAIER_SETTLE_MS;
    c.tail_unit = CONFIG_HAIER_TAIL_UNIT; c.tail_register = CONFIG_HAIER_TAIL_REGISTER;
    c.min_centi = CONFIG_HAIER_MIN_TEMP * 100; c.max_centi = CONFIG_HAIER_MAX_TEMP * 100;
    return c;
}
static_assert(rx != tx && relay != rx && relay != tx, "UART and relay pins must be distinct");
constexpr bool distinct_pins() {
    const int pins[] = {rx,tx,relay,button,de};
    for (unsigned i=0;i<5;++i) for (unsigned j=i+1;j<5;++j)
        if (pins[i] >= 0 && pins[i] == pins[j]) return false;
    return true;
}
static_assert(distinct_pins(), "Enabled GPIO assignments must not overlap");
constexpr bool safe_pins() {
    for (int pin : {rx, tx, relay, de})
        if (pin >= 0 && (pin == 2 || pin == 8 || pin == 9 || (pin >= 11 && pin <= 19))) return false;
    return button < 0 || button == 9 || (button <= 10 && button != 2 && button != 8) || button >= 20;
}
static_assert(safe_pins(), "Pins must preserve flash, USB and boot straps (GPIO9 is button-only)");
static_assert(CONFIG_HAIER_MIN_TEMP < CONFIG_HAIER_MAX_TEMP, "Invalid water setpoint range");
} // namespace board
