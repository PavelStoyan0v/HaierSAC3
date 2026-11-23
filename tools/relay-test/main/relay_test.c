#include <stdio.h>
#include <string.h>
#include "driver/gpio.h"
#include "driver/usb_serial_jtag.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define RELAY_GPIO GPIO_NUM_3
#define RELAY_ON   1
#define RELAY_OFF  0

static int relay_state = RELAY_OFF;

static void set_relay(int level) {
    relay_state = level ? RELAY_ON : RELAY_OFF;
    gpio_set_level(RELAY_GPIO, relay_state);
    printf("RELAY GPIO%d=%d (%s)\r\n", RELAY_GPIO, relay_state,
           relay_state ? "ENERGIZED/ISOLATED" : "RELEASED/CONNECTED");
    fflush(stdout);
}

static void click_relay(int pulses, int on_ms, int off_ms) {
    for (int i = 0; i < pulses; ++i) {
        printf("CLICK %d/%d\r\n", i + 1, pulses);
        set_relay(RELAY_ON);
        vTaskDelay(pdMS_TO_TICKS(on_ms));
        set_relay(RELAY_OFF);
        if (i + 1 < pulses) {
            vTaskDelay(pdMS_TO_TICKS(off_ms));
        }
    }
}

static void print_help(void) {
    printf("relay-test ready on GPIO%d. Commands: 1/on, 0/off, c/click, b/blink (3x), s/status\r\n",
           RELAY_GPIO);
    fflush(stdout);
}

void app_main(void) {
    gpio_reset_pin(RELAY_GPIO);
    gpio_set_level(RELAY_GPIO, RELAY_OFF);
    gpio_set_direction(RELAY_GPIO, GPIO_MODE_OUTPUT);

    usb_serial_jtag_driver_config_t cfg = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    usb_serial_jtag_driver_install(&cfg);

    vTaskDelay(pdMS_TO_TICKS(300));
    print_help();

    char line[64];
    size_t len = 0;
    uint8_t ch = 0;
    for (;;) {
        int n = usb_serial_jtag_read_bytes(&ch, 1, pdMS_TO_TICKS(100));
        if (n <= 0) {
            continue;
        }
        if (ch == '\r' || ch == '\n') {
            if (len == 0) {
                continue;
            }
            line[len] = '\0';
            len = 0;
            if (strcmp(line, "1") == 0 || strcmp(line, "on") == 0) {
                set_relay(RELAY_ON);
            } else if (strcmp(line, "0") == 0 || strcmp(line, "off") == 0) {
                set_relay(RELAY_OFF);
            } else if (strcmp(line, "c") == 0 || strcmp(line, "click") == 0) {
                click_relay(1, 1000, 500);
            } else if (strcmp(line, "b") == 0 || strcmp(line, "blink") == 0) {
                click_relay(3, 500, 500);
            } else if (strcmp(line, "s") == 0 || strcmp(line, "status") == 0) {
                printf("STATUS GPIO%d=%d\r\n", RELAY_GPIO, relay_state);
                fflush(stdout);
            } else {
                print_help();
            }
        } else if (len + 1 < sizeof(line)) {
            line[len++] = (char)ch;
        }
    }
}
