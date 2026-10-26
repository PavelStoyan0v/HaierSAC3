#include "runtime.hpp"
#include "nvs_flash.h"
extern "C" void app_main() {
    // Preserve credentials on NVS errors: no automatic erase.
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(nvs_flash_init_partition("identity"));
    bus_start();
    network_start();
    server_start();
    ui_start();
    console_start();
}
