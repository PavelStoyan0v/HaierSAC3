#include "runtime.hpp"
#include "config.hpp"
#include <cstdio>
#include <cstring>
#include <unistd.h>
#include <new>
#include "driver/gpio.h"
#include "esp_console.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "lwip/sockets.h"
#include "mbedtls/base64.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
namespace {
int setup_check(const char *path="/api/info",const char *body=nullptr) {
    esp_netif_ip_info_t info{};
    auto *ap=esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
    if(!ap || !network_setup_open() || esp_netif_get_ip_info(ap,&info)!=ESP_OK) {
        auto *sta=esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
        if(!sta || esp_netif_get_ip_info(sta,&info)!=ESP_OK || !info.ip.addr) {
            std::puts("No HTTP interface available"); return 1;
        }
    }
    int fd=socket(AF_INET,SOCK_STREAM,0); if(fd<0) return 1;
    timeval timeout{3,0}; setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout));
    setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof(timeout));
    sockaddr_in target{}; target.sin_family=AF_INET; target.sin_port=htons(80); target.sin_addr.s_addr=info.ip.addr;
    if(connect(fd,reinterpret_cast<sockaddr *>(&target),sizeof(target))!=0) { close(fd); return 1; }
    char request[800];
    const int length=std::snprintf(request,sizeof(request),"%s %s HTTP/1.1\r\nHost: " IPSTR "\r\nConnection: close\r\nContent-Type: application/json\r\nContent-Length: %u\r\n\r\n%s",
        body?"POST":"GET",path,IP2STR(&info.ip),unsigned(body?std::strlen(body):0),body?body:"");
    if(length<0 || length>=int(sizeof(request))) { close(fd); return 1; }
    send(fd,request,length,0);
    char buffer[512]; int n;
    while((n=recv(fd,buffer,sizeof(buffer)-1,0))>0) { buffer[n]=0; std::printf("%s",buffer); }
    std::puts(""); close(fd); return 0;
}
int cli(int argc,char **argv) {
    if(argc==3 && !std::strcmp(argv[1],"setup-request")) {
        unsigned char body[513]; size_t length=0;
        if(mbedtls_base64_decode(body,sizeof(body)-1,&length,reinterpret_cast<const unsigned char *>(argv[2]),std::strlen(argv[2]))!=0) return 1;
        body[length]=0; return setup_check("/api/setup",reinterpret_cast<const char *>(body));
    }
    if(argc==2 && !std::strcmp(argv[1],"wifi-check")) return setup_check("/api/wifi/networks");
    if(argc==2 && !std::strcmp(argv[1],"wifi-scan")) {
        if(!network_scan_start()) { std::puts("Scan unavailable"); return 1; }
        auto result=new(std::nothrow) WifiScan;
        if(!result) return 1;
        for(int i=0;i<100;++i) {
            network_scan_results(*result); if(!result->scanning) break;
            vTaskDelay(pdMS_TO_TICKS(100));
        }
        std::printf("wifi_scan ready=%d scanning=%d networks=%u error=%d\n",result->ready,result->scanning,unsigned(result->count),result->error);
        const bool ok=result->ready && !result->scanning && !result->error;
        delete result; return ok?0:1;
    }
    if(argc==2 && !std::strcmp(argv[1],"setup-check")) return setup_check();
    if(argc<2 || !std::strcmp(argv[1],"status")) {
        const auto v=bus_view(); char ip[20]; network_address(ip,sizeof(ip));
        std::printf("host=%s.local ip=%s writes=%d online=%d fresh=%d phase=%u result=%u sent=%lu confirmed=%lu\n",
            network_hostname(),ip,v.enabled,v.online,v.snapshot.complete(esp_timer_get_time()/1000,10000),unsigned(v.phase),unsigned(v.diagnostics.result),
            static_cast<unsigned long>(v.diagnostics.sent),static_cast<unsigned long>(v.diagnostics.confirmed));
        wifi_config_t ap{};
        if (esp_wifi_get_config(WIFI_IF_AP,&ap)==ESP_OK)
            std::printf("setup_open=%d setup_auth=%s\n",network_setup_open(),ap.ap.authmode==WIFI_AUTH_OPEN?"open":"secured");
        const auto network=network_progress();
        std::printf("network_attempt=%lu state=%s error=%s disconnect_reason=%d\n",static_cast<unsigned long>(network.attempt),wifi_flow::phase_name(network.phase),wifi_flow::error_name(network.error),network.disconnect_reason);
        return 0;
    }
    if(!std::strcmp(argv[1],"label")) {
        std::printf("SSID: %s\nSetup Wi-Fi: WPA2 (password: aqualink)\nSetup: http://192.168.4.1\nHome: http://%s.local\n",
            network_hostname(),network_hostname()); return 0;
    }
    if(firmware_busy()) { std::puts("Firmware maintenance in progress"); return 1; }
    if(!std::strcmp(argv[1],"setup")) { network_setup(); return 0; }
    if(!std::strcmp(argv[1],"reset")) { network_reset(); return 0; }
    if(!std::strcmp(argv[1],"writes") && argc==3 && (!std::strcmp(argv[2],"enable") || !std::strcmp(argv[2],"disable"))) {
        if(!bus_begin_maintenance()) return 1;
        bus_enable(!std::strcmp(argv[2],"enable")); bus_end_maintenance();
        std::printf("Writes %s. No pump command sent.\n",bus_writes_enabled()?"enabled":"disabled"); return 0;
    }
    if(!std::strcmp(argv[1],"registers")) {
        const auto v=bus_view();
        for(size_t b=0;b<4;++b) {
            std::printf("R%u valid=%d:",haier::starts[b],bool(v.snapshot.valid&(1u<<b)));
            for(size_t i=0;i<haier::counts[b];++i) std::printf(" %04x",v.snapshot.blocks[b][i]);
            std::puts("");
        } return 0;
    }
    std::puts("haier status | registers | label | setup | setup-check | wifi-scan | reset | writes enable|disable"); return 1;
}
void worker(void *) {
    if(board::button<0) { vTaskDelete(nullptr); return; }
    gpio_set_direction(gpio_num_t(board::button),GPIO_MODE_INPUT);
    gpio_set_pull_mode(gpio_num_t(board::button),GPIO_PULLUP_ONLY);
    uint64_t held_at=0;
    for(;;) {
        const uint64_t time=esp_timer_get_time()/1000;
        const bool held=gpio_get_level(gpio_num_t(board::button))==0;
        if(held && !held_at) held_at=time;
        if(!held && held_at) {
            const auto duration=time-held_at; held_at=0;
            // Reset after release: GPIO9 held during reset selects ROM download.
            if(!firmware_busy()) {
                if(duration>=10000) network_reset(); else if(duration>=3000) network_setup();
            }
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}
}
void ui_start() { ESP_ERROR_CHECK(xTaskCreate(worker,"button",2048,nullptr,2,nullptr)==pdPASS?ESP_OK:ESP_ERR_NO_MEM); }
void console_start() {
    esp_console_repl_t *repl=nullptr;
    esp_console_repl_config_t config=ESP_CONSOLE_REPL_CONFIG_DEFAULT(); config.prompt="haier-c3>";
    config.max_cmdline_length=1024;
    esp_console_dev_usb_serial_jtag_config_t usb=ESP_CONSOLE_DEV_USB_SERIAL_JTAG_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_console_new_repl_usb_serial_jtag(&usb,&config,&repl));
    esp_console_cmd_t cmd{}; cmd.command="haier"; cmd.help="status, registers, label, setup, setup-check, reset, writes enable|disable"; cmd.func=cli;
    ESP_ERROR_CHECK(esp_console_cmd_register(&cmd)); ESP_ERROR_CHECK(esp_console_start_repl(repl));
}
