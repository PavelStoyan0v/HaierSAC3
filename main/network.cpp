#include "runtime.hpp"
#include <atomic>
#include <cstdio>
#include <cstring>
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "mdns.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
namespace {
char hostname[32], setup_password[25];
esp_netif_t *station, *access_point;
std::atomic<bool> connected{false}, ap_open{false};
std::atomic<uint32_t> connection_generation{0};
std::atomic<bool> configured{false};
enum Action { Setup, Apply, Reset };
struct Request { Action action; char ssid[33]{}, password[65]{}; };
QueueHandle_t requests;
uint64_t now() { return esp_timer_get_time()/1000; }
void wifi_event(void *, esp_event_base_t base, int32_t id, void *) {
    if (base==IP_EVENT && id==IP_EVENT_STA_GOT_IP) { connected=true; ++connection_generation; bus_online(true); }
    if ((base==WIFI_EVENT && id==WIFI_EVENT_STA_DISCONNECTED) || (base==IP_EVENT && id==IP_EVENT_STA_LOST_IP)) {
        connected=false; bus_online(false);
    }
}
void open_setup() {
    wifi_config_t ap{};
    std::snprintf(reinterpret_cast<char *>(ap.ap.ssid), sizeof(ap.ap.ssid), "%s",hostname);
    std::strcpy(reinterpret_cast<char *>(ap.ap.password),setup_password);
    ap.ap.ssid_len=std::strlen(hostname); ap.ap.channel=1;
    ap.ap.max_connection=4; ap.ap.authmode=WIFI_AUTH_WPA2_PSK;
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP,&ap));
    ap_open=true;
    ESP_LOGI("network","Setup network %s; open http://192.168.4.1",hostname);
}
bool pause_bus() {
    return bus_begin_maintenance();
}
void worker(void *) {
    nvs_handle_t h;
    wifi_config_t cfg{};
    char saved_ssid[33]{}, saved_password[65]{};
    ESP_ERROR_CHECK(nvs_open("network",NVS_READWRITE,&h));
    size_t len=sizeof(saved_ssid);
    if (nvs_get_str(h,"ssid",saved_ssid,&len)==ESP_OK) {
        len=sizeof(saved_password);
        nvs_get_str(h,"password",saved_password,&len);
        std::memcpy(cfg.sta.ssid,saved_ssid,std::strlen(saved_ssid));
        std::memcpy(cfg.sta.password,saved_password,std::strlen(saved_password));
    }
    nvs_close(h);
    const bool saved=cfg.sta.ssid[0]!=0;
    if (saved) { ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA,&cfg)); esp_wifi_connect(); }
    if (!saved || !configured) open_setup();
    uint64_t setup_until=0, retry_at=now()+5000;
    uint32_t last_connection=0;
    for (;;) {
        Request request{};
        if (xQueueReceive(requests,&request,pdMS_TO_TICKS(200))==pdTRUE) {
            if (firmware_busy()) continue;
            if (request.action==Setup) { open_setup(); setup_until=now()+600000; }
            else if (request.action==Reset) {
                if (!pause_bus()) { ESP_LOGE("network","Reset cancelled: bus not quiescent"); continue; }
                bus_enable(false); server_forget_sessions();
                ESP_ERROR_CHECK(nvs_flash_erase());
                esp_restart();
            } else {
                vTaskDelay(pdMS_TO_TICKS(750)); // let the settings response reach the browser
                if (!pause_bus()) { ESP_LOGE("network","Wi-Fi change cancelled: bus not quiescent"); continue; }
                bus_online(false); connected=false;
                ESP_ERROR_CHECK(nvs_open("network",NVS_READWRITE,&h));
                ESP_ERROR_CHECK(nvs_set_str(h,"ssid",request.ssid));
                ESP_ERROR_CHECK(nvs_set_str(h,"password",request.password));
                ESP_ERROR_CHECK(nvs_commit(h)); nvs_close(h);
                // Disconnect before replacing configuration. Keep setup available
                // while testing the new credentials, including wrong-password recovery.
                esp_wifi_disconnect(); open_setup(); setup_until=now()+600000;
                cfg={};
                std::memcpy(cfg.sta.ssid,request.ssid,std::strlen(request.ssid));
                std::memcpy(cfg.sta.password,request.password,std::strlen(request.password));
                ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA,&cfg));
                esp_wifi_connect(); retry_at=now()+5000;
                bus_end_maintenance();
            }
        }
        if (connected && connection_generation.load()!=last_connection) {
            last_connection=connection_generation.load();
            if (ap_open) { ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA)); ap_open=false; }
        }
        else if (ap_open && setup_until && now()>=setup_until) {
            ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA)); ap_open=false; setup_until=0;
        }
        if (!connected && cfg.sta.ssid[0] && now()>=retry_at) { esp_wifi_connect(); retry_at=now()+5000; }
    }
}
} // namespace
void network_start() {
    uint8_t mac[6]; ESP_ERROR_CHECK(esp_read_mac(mac,ESP_MAC_WIFI_STA));
    std::snprintf(hostname,sizeof(hostname),"haier-c3-%02x%02x%02x",mac[3],mac[4],mac[5]);
    nvs_handle_t h; ESP_ERROR_CHECK(nvs_open_from_partition("identity","device",NVS_READWRITE,&h));
    size_t size=sizeof(setup_password);
    if (nvs_get_str(h,"setup_password",setup_password,&size)!=ESP_OK) {
        uint8_t bytes[12]; esp_fill_random(bytes,sizeof(bytes));
        for (size_t i=0;i<sizeof(bytes);++i) std::snprintf(setup_password+2*i,3,"%02x",bytes[i]);
        ESP_ERROR_CHECK(nvs_set_str(h,"setup_password",setup_password)); ESP_ERROR_CHECK(nvs_commit(h));
    }
    nvs_close(h);
    if (nvs_open("auth",NVS_READONLY,&h)==ESP_OK) {
        size_t hash_size=32; uint8_t hash[32]; configured=nvs_get_blob(h,"hash",hash,&hash_size)==ESP_OK && hash_size==32;
        nvs_close(h);
    }
    ESP_ERROR_CHECK(esp_netif_init()); ESP_ERROR_CHECK(esp_event_loop_create_default());
    station=esp_netif_create_default_wifi_sta(); access_point=esp_netif_create_default_wifi_ap();
    ESP_ERROR_CHECK(station && access_point ? ESP_OK : ESP_ERR_NO_MEM);
    ESP_ERROR_CHECK(esp_netif_set_hostname(station,hostname));
    wifi_init_config_t init=WIFI_INIT_CONFIG_DEFAULT(); ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT,ESP_EVENT_ANY_ID,wifi_event,nullptr));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT,IP_EVENT_STA_GOT_IP,wifi_event,nullptr));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT,IP_EVENT_STA_LOST_IP,wifi_event,nullptr));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA)); ESP_ERROR_CHECK(esp_wifi_start());
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));
    ESP_ERROR_CHECK(mdns_init()); ESP_ERROR_CHECK(mdns_hostname_set(hostname));
    ESP_ERROR_CHECK(mdns_instance_name_set("Haier water controller"));
    ESP_ERROR_CHECK(mdns_service_add(nullptr,"_http","_tcp",80,nullptr,0));
    requests=xQueueCreate(3,sizeof(Request)); ESP_ERROR_CHECK(requests?ESP_OK:ESP_ERR_NO_MEM);
    ESP_ERROR_CHECK(xTaskCreate(worker,"network",4096,nullptr,4,nullptr)==pdPASS?ESP_OK:ESP_ERR_NO_MEM);
    std::printf("HANDOVER LABEL\nSetup SSID: %s\nSetup WPA2 password: %s\nSetup URL: http://192.168.4.1\nLAN: http://%s.local\n",hostname,setup_password,hostname);
}
void network_setup() { const Request r{Setup}; xQueueSend(requests,&r,0); }
void network_reset() { const Request r{Reset}; xQueueSend(requests,&r,0); }
bool network_apply(const char *ssid,const char *password) {
    if (firmware_busy()) return false;
    if (!ssid || !password || !ssid[0] || std::strlen(ssid)>32 || std::strlen(password)>64) return false;
    const size_t n=std::strlen(password);
    if (n && n<8) return false;
    if (n==64) for(size_t i=0;i<n;++i) if (!std::strchr("0123456789abcdefABCDEF",password[i])) return false;
    Request r{Apply}; std::strcpy(r.ssid,ssid); std::strcpy(r.password,password);
    return xQueueSend(requests,&r,0)==pdTRUE;
}
bool network_setup_open() { return ap_open; }
const char *network_hostname() { return hostname; }
const char *network_setup_password() { return setup_password; }
bool device_configured() {
    // Password is created by the HTTP task; refresh without sharing hash buffers.
    nvs_handle_t h; size_t n=0;
    if (nvs_open("auth",NVS_READONLY,&h)!=ESP_OK) return false;
    const bool valid=nvs_get_blob(h,"hash",nullptr,&n)==ESP_OK && n==32; nvs_close(h); return valid;
}
void network_address(char *out,size_t size) {
    esp_netif_ip_info_t info{}; esp_netif_get_ip_info(station,&info);
    std::snprintf(out,size,IPSTR,IP2STR(&info.ip));
}
