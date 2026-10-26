#pragma once
#include "haier/core.hpp"
struct View {
    haier::Snapshot snapshot;
    haier::Diagnostics diagnostics;
    haier::Phase phase = haier::Phase::Listening;
    haier::Time now = 0;
    uint32_t crc_errors = 0;
    int16_t heat = 0, cool = 0;
    bool writable = false, enabled = false, online = false;
};
struct BusTrace {
    static constexpr size_t capacity = 1024;
    View view;
    uint32_t rx_bytes=0, parity_errors=0, framing_errors=0, overflows=0, valid_frames=0, ignored_frames=0;
    struct Event { uint32_t at=0; uint8_t phase=0,result=0; uint32_t sent=0,confirmed=0,failed=0; };
    Event events[32]{};
    size_t event_count=0, size=0;
    uint8_t bytes[capacity]{};
    uint32_t times[capacity]{};
};
void bus_trace(BusTrace &);
void bus_start();
View bus_view();
size_t bus_stack_free_bytes();
bool bus_command(haier::Kind, int16_t);
void bus_online(bool);
void bus_enable(bool);
bool bus_writes_enabled();
void bus_maintenance(bool);
bool bus_maintenance_ready();
bool bus_begin_maintenance();
void bus_end_maintenance();
void network_start();
void network_setup();
void network_reset();
bool network_apply(const char *ssid, const char *password);
bool network_setup_open();
const char *network_hostname();
void network_address(char *out, size_t size);
bool device_configured();
bool device_password_required();
struct WifiNetwork { char ssid[33]{}; int rssi=0; bool secured=false; };
struct WifiScan {
    WifiNetwork networks[32]{};
    size_t count=0;
    bool scanning=false, ready=false;
    int error=0;
};
bool network_scan_start();
void network_scan_results(WifiScan &out);
void server_start();
bool server_password_set(const char *password);
void server_forget_sessions();
bool firmware_busy();
void ui_start();
void console_start();
