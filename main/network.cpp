#include "runtime.hpp"
#include "auth.hpp"
#include <atomic>
#include <cstdio>
#include <cstring>
#include <memory>
#include <new>
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "lwip/sockets.h"
#include "mdns.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
namespace {
char hostname[32];
esp_netif_t *station, *access_point;
std::atomic<bool> connected{false}, ap_open{false};
std::atomic<uint32_t> connection_generation{0};
std::atomic<int> last_disconnect{0};
std::atomic<bool> attempt_busy{false};
NetworkProgress progress;
std::atomic<bool> configured{false};
enum Action { Setup, Apply, Reset, Scan };
struct Request { Action action; char ssid[33]{},password[65]{},device_password[129]{}; bool initial=false; uint32_t id=0; };
QueueHandle_t requests;
SemaphoreHandle_t scan_mutex;
WifiScan scan_result;
int dns_sock=-1;
void dns_stop() {
    if(dns_sock>=0) { close(dns_sock); dns_sock=-1; }
}
void dns_start() {
    if(dns_sock>=0) return;
    int s=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
    if(s<0) { ESP_LOGW("network","Captive DNS socket failed"); return; }
    int yes=1; setsockopt(s,SOL_SOCKET,SO_REUSEADDR,&yes,sizeof(yes));
    sockaddr_in addr{}; addr.sin_family=AF_INET; addr.sin_port=htons(53); addr.sin_addr.s_addr=htonl(INADDR_ANY);
    if(bind(s,reinterpret_cast<sockaddr *>(&addr),sizeof(addr))!=0) { ESP_LOGW("network","Captive DNS bind failed"); close(s); return; }
    int flags=fcntl(s,F_GETFL,0); if(flags>=0) fcntl(s,F_SETFL,flags|O_NONBLOCK);
    dns_sock=s;
    ESP_LOGI("network","Captive DNS listening on UDP 53");
}
void dns_poll() {
    if(dns_sock<0 || !ap_open) return;
    esp_netif_ip_info_t info{};
    if(!access_point || esp_netif_get_ip_info(access_point,&info)!=ESP_OK || !info.ip.addr) return;
    uint8_t buf[256]; sockaddr_in from{}; socklen_t from_len=sizeof(from);
    for(int n=0; n<8; ++n) {
        from_len=sizeof(from);
        const int len=recvfrom(dns_sock,buf,sizeof(buf)-16,0,reinterpret_cast<sockaddr *>(&from),&from_len);
        if(len<12) break;
        if((buf[2]&0x80)!=0) continue; // not a query
        const uint16_t qdcount=(uint16_t(buf[4])<<8)|buf[5];
        if(qdcount==0) continue;
        int pos=12;
        while(pos<len && buf[pos]!=0) {
            if((buf[pos]&0xc0)!=0) { pos+=2; break; }
            pos+=1+buf[pos];
        }
        if(pos<len && buf[pos]==0) ++pos;
        const int qend=pos+4;
        if(qend>len || qend+16>int(sizeof(buf))) continue;
        const uint16_t qtype=(uint16_t(buf[pos])<<8)|buf[pos+1];
        buf[2]=0x81; buf[3]=0x80; // standard response, no error
        buf[4]=0; buf[5]=1;       // QDCOUNT=1
        buf[8]=0; buf[9]=0; buf[10]=0; buf[11]=0;
        if(qtype==1 || qtype==255) {
            buf[6]=0; buf[7]=1;   // ANCOUNT=1
            uint8_t *ans=buf+qend;
            ans[0]=0xc0; ans[1]=0x0c; // pointer to QNAME
            ans[2]=0x00; ans[3]=0x01; // TYPE A
            ans[4]=0x00; ans[5]=0x01; // CLASS IN
            ans[6]=0x00; ans[7]=0x00; ans[8]=0x00; ans[9]=0x3c; // TTL 60s
            ans[10]=0x00; ans[11]=0x04; // RDLENGTH 4
            std::memcpy(ans+12,&info.ip.addr,4);
            sendto(dns_sock,buf,qend+16,0,reinterpret_cast<sockaddr *>(&from),from_len);
        } else {
            buf[6]=0; buf[7]=0;   // NODATA for AAAA/HTTPS/other
            sendto(dns_sock,buf,qend,0,reinterpret_cast<sockaddr *>(&from),from_len);
        }
    }
}
uint64_t now() { return esp_timer_get_time()/1000; }
void wifi_event(void *, esp_event_base_t base, int32_t id, void *data) {
    if (base==IP_EVENT && id==IP_EVENT_STA_GOT_IP) {
        connected=true; last_disconnect=0; ++connection_generation; bus_online(true);
        const auto *event=static_cast<ip_event_got_ip_t *>(data);
        ESP_LOGI("network","Station acquired IPv4 " IPSTR,IP2STR(&event->ip_info.ip));
    }
    if ((base==WIFI_EVENT && id==WIFI_EVENT_STA_DISCONNECTED) || (base==IP_EVENT && id==IP_EVENT_STA_LOST_IP)) {
        connected=false; bus_online(false);
        if(base==WIFI_EVENT && data) {
            last_disconnect=static_cast<wifi_event_sta_disconnected_t *>(data)->reason;
            ESP_LOGW("network","Station disconnected, reason=%d",last_disconnect.load());
        }
    }
    if (base==WIFI_EVENT && id==WIFI_EVENT_AP_STACONNECTED && data) {
        const auto *e=static_cast<wifi_event_ap_staconnected_t *>(data);
        ESP_LOGI("network","Setup AP client joined %02x:%02x:%02x:%02x:%02x:%02x",e->mac[0],e->mac[1],e->mac[2],e->mac[3],e->mac[4],e->mac[5]);
    }
    if (base==WIFI_EVENT && id==WIFI_EVENT_AP_STADISCONNECTED && data) {
        const auto *e=static_cast<wifi_event_ap_stadisconnected_t *>(data);
        ESP_LOGI("network","Setup AP client left %02x:%02x:%02x:%02x:%02x:%02x reason=%d",e->mac[0],e->mac[1],e->mac[2],e->mac[3],e->mac[4],e->mac[5],e->reason);
    }
    if (base==IP_EVENT && id==IP_EVENT_AP_STAIPASSIGNED && data) {
        const auto *e=static_cast<ip_event_ap_staipassigned_t *>(data);
        ESP_LOGI("network","Setup AP assigned IP " IPSTR,IP2STR(&e->ip));
    }
}
void open_setup() {
    if(ap_open) return; // Do not restart DHCP/disconnect the setup browser on retry.
    if(!connected && !attempt_busy) esp_wifi_disconnect();
    wifi_config_t ap{};
    std::snprintf(reinterpret_cast<char *>(ap.ap.ssid), sizeof(ap.ap.ssid), "%s",hostname);
    ap.ap.ssid_len=std::strlen(hostname); ap.ap.channel=1;
    std::snprintf(reinterpret_cast<char *>(ap.ap.password), sizeof(ap.ap.password), "aqualink");
    ap.ap.max_connection=4; ap.ap.authmode=WIFI_AUTH_WPA2_PSK;
    ap.ap.pmf_cfg.capable=true; ap.ap.pmf_cfg.required=false;
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP,&ap));
    ap_open=true;
    dns_start();
    ESP_LOGI("network","Setup network %s (WPA2 password: aqualink); open http://192.168.4.1",hostname);
}
bool pause_bus() {
    return bus_begin_maintenance();
}
void publish_attempt(const wifi_flow::Attempt &attempt,uint32_t id) {
    xSemaphoreTake(scan_mutex,portMAX_DELAY);
    if(progress.attempt==id) { progress.phase=attempt.phase; progress.error=attempt.error; }
    xSemaphoreGive(scan_mutex);
}
bool save_network(const char *ssid,const char *password) {
    nvs_handle_t h;
    if(nvs_open("network",NVS_READWRITE,&h)!=ESP_OK) return false;
    bool ok;
    if(!ssid[0]) ok=nvs_erase_all(h)==ESP_OK;
    else ok=nvs_set_str(h,"ssid",ssid)==ESP_OK && nvs_set_str(h,"password",password)==ESP_OK;
    ok=ok && nvs_commit(h)==ESP_OK; nvs_close(h); return ok;
}
void worker(void *) {
    nvs_handle_t h;
    wifi_config_t cfg{};
    char saved_ssid[33]{},saved_password[65]{};
    ESP_ERROR_CHECK(nvs_open("network",NVS_READWRITE,&h));
    size_t length=sizeof(saved_ssid);
    if(nvs_get_str(h,"ssid",saved_ssid,&length)==ESP_OK) {
        length=sizeof(saved_password); nvs_get_str(h,"password",saved_password,&length);
        std::memcpy(cfg.sta.ssid,saved_ssid,std::strlen(saved_ssid));
        std::memcpy(cfg.sta.password,saved_password,std::strlen(saved_password));
    }
    nvs_close(h);
    if(cfg.sta.ssid[0]) { ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA,&cfg)); esp_wifi_connect(); }
    if(!cfg.sta.ssid[0] || !device_configured()) open_setup();
    uint64_t setup_until=0,retry_at=now()+5000,close_after=0;
    uint32_t last_connection=0;
    wifi_flow::Attempt attempt;
    Request pending{};
    for(;;) {
        dns_poll();
        Request request{};
        if(xQueueReceive(requests,&request,pdMS_TO_TICKS(ap_open?20:100))==pdTRUE) {
            if(firmware_busy()) {
                if(request.action==Scan) {
                    xSemaphoreTake(scan_mutex,portMAX_DELAY); scan_result.scanning=false;
                    scan_result.error=ESP_ERR_INVALID_STATE; xSemaphoreGive(scan_mutex);
                } else if(request.action==Apply) {
                    attempt.start(now()); attempt.fail(wifi_flow::Error::Busy);
                    publish_attempt(attempt,request.id); attempt_busy=false;
                }
                continue;
            }
            if(request.action==Scan) {
                if(!connected) esp_wifi_disconnect();
                wifi_scan_config_t config{}; config.show_hidden=false;
                config.scan_time.active.min=40; config.scan_time.active.max=90;
                auto result=esp_wifi_scan_start(&config,true);
                auto records=std::unique_ptr<wifi_ap_record_t[]>(new(std::nothrow) wifi_ap_record_t[32]);
                uint16_t count=32;
                if(result==ESP_OK && records) result=esp_wifi_scan_get_ap_records(&count,records.get());
                else if(!records) result=ESP_ERR_NO_MEM;
                if(result!=ESP_OK) esp_wifi_clear_ap_list();
                xSemaphoreTake(scan_mutex,portMAX_DELAY);
                scan_result.count=0; scan_result.error=result;
                if(result==ESP_OK) for(uint16_t i=0;i<count;++i) {
                    if(!records[i].ssid[0]) continue;
                    bool duplicate=false;
                    for(size_t j=0;j<scan_result.count;++j) if(!std::strcmp(scan_result.networks[j].ssid,reinterpret_cast<char *>(records[i].ssid))) duplicate=true;
                    if(duplicate) continue;
                    auto &entry=scan_result.networks[scan_result.count++];
                    std::memcpy(entry.ssid,records[i].ssid,32); entry.ssid[32]=0;
                    entry.rssi=records[i].rssi; entry.secured=records[i].authmode!=WIFI_AUTH_OPEN;
                }
                scan_result.ready=result==ESP_OK; scan_result.scanning=false;
                xSemaphoreGive(scan_mutex);
                if(!connected && !ap_open && cfg.sta.ssid[0] && !attempt_busy) { esp_wifi_connect(); retry_at=now()+5000; }
            } else if(request.action==Setup) {
                open_setup(); setup_until=now()+600000; close_after=0;
            } else if(request.action==Reset) {
                if(!pause_bus()) { ESP_LOGE("network","Reset cancelled: bus busy"); continue; }
                bus_enable(false); server_forget_sessions();
                ESP_ERROR_CHECK(nvs_flash_erase()); esp_restart();
            } else {
                pending=request;
                // Queue acceptance is not connection success. Nothing is saved
                // until this exact network authenticates AND obtains an IPv4 address.
                vTaskDelay(pdMS_TO_TICKS(400));
                bus_online(false); connected=false;
                esp_wifi_disconnect(); open_setup(); close_after=0; setup_until=0;
                wifi_config_t candidate{};
                std::memcpy(candidate.sta.ssid,pending.ssid,std::strlen(pending.ssid));
                std::memcpy(candidate.sta.password,pending.password,std::strlen(pending.password));
                last_disconnect=0;
                attempt.start(now());
                const auto configured=esp_wifi_set_config(WIFI_IF_STA,&candidate);
                const auto started=configured==ESP_OK?esp_wifi_connect():configured;
                if(started!=ESP_OK) attempt.fail(wifi_flow::Error::Busy);
                publish_attempt(attempt,pending.id);
            }
        }
        if(attempt_busy && pending.id) {
            esp_netif_ip_info_t address{}; esp_netif_get_ip_info(station,&address);
            wifi_ap_record_t observed{};
            const bool associated=connected && address.ip.addr && esp_wifi_sta_get_ap_info(&observed)==ESP_OK;
            char observed_ssid[33]{}; if(associated) std::memcpy(observed_ssid,observed.ssid,32);
            const bool verified=attempt.verified(now(),associated && connected,address.ip.addr!=0,
                associated && !std::strcmp(observed_ssid,pending.ssid),last_disconnect);
            if(verified) {
                bool saved=false;
                if(pause_bus()) {
                    saved=save_network(pending.ssid,pending.password);
                    if(saved && pending.initial) saved=server_password_set(pending.device_password);
                    if(!saved) {
                        save_network(saved_ssid,saved_password);
                        if(pending.initial && nvs_open("auth",NVS_READWRITE,&h)==ESP_OK) {
                            nvs_erase_all(h); nvs_commit(h); nvs_close(h);
                        }
                    }
                    bus_end_maintenance();
                }
                if(saved) {
                    std::strcpy(saved_ssid,pending.ssid); std::strcpy(saved_password,pending.password);
                    cfg={}; std::memcpy(cfg.sta.ssid,saved_ssid,std::strlen(saved_ssid));
                    std::memcpy(cfg.sta.password,saved_password,std::strlen(saved_password));
                    attempt.committed(); close_after=now()+10000;
                    mdns_netif_action(station,MDNS_EVENT_ANNOUNCE_IP4);
                    ESP_LOGI("network","Wi-Fi setup confirmed by IPv4; configuration saved");
                } else attempt.fail(wifi_flow::Error::Storage);
            }
            if(attempt.phase==wifi_flow::Phase::Failed) {
                bus_online(false); connected=false; esp_wifi_disconnect();
                esp_wifi_set_config(WIFI_IF_STA,&cfg);
                if(cfg.sta.ssid[0]) esp_wifi_connect();
                setup_until=pending.initial?0:now()+600000; close_after=0; retry_at=now()+5000;
                ESP_LOGW("network","Wi-Fi attempt failed: %s; setup remains available",wifi_flow::error_name(attempt.error));
            }
            publish_attempt(attempt,pending.id);
            if(attempt.phase!=wifi_flow::Phase::Connecting) { pending={}; attempt_busy=false; }
        }
        if(connected && connection_generation.load()!=last_connection) {
            last_connection=connection_generation.load();
            if(ap_open && !attempt_busy && attempt.phase!=wifi_flow::Phase::Failed && !close_after) close_after=now()+10000;
        }
        if(close_after && !connected) close_after=0;
        if(ap_open && !attempt_busy && ((close_after && now()>=close_after) || (setup_until && now()>=setup_until))) {
            dns_stop();
            ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
            ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_MIN_MODEM));
            ap_open=false; close_after=0; setup_until=0;
            if(connected) mdns_netif_action(station,MDNS_EVENT_ANNOUNCE_IP4);
        }
        if(!connected && !ap_open && cfg.sta.ssid[0] && !attempt_busy && now()>=retry_at) { esp_wifi_connect(); retry_at=now()+5000; }
    }
}
} // namespace
void network_start() {
    std::snprintf(hostname,sizeof(hostname),"aqualink");
    configured=device_configured();
    ESP_ERROR_CHECK(esp_netif_init()); ESP_ERROR_CHECK(esp_event_loop_create_default());
    station=esp_netif_create_default_wifi_sta(); access_point=esp_netif_create_default_wifi_ap();
    ESP_ERROR_CHECK(station && access_point ? ESP_OK : ESP_ERR_NO_MEM);
    ESP_ERROR_CHECK(esp_netif_set_hostname(station,hostname));
    wifi_init_config_t init=WIFI_INIT_CONFIG_DEFAULT(); ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT,ESP_EVENT_ANY_ID,wifi_event,nullptr));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT,IP_EVENT_STA_GOT_IP,wifi_event,nullptr));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT,IP_EVENT_STA_LOST_IP,wifi_event,nullptr));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT,IP_EVENT_AP_STAIPASSIGNED,wifi_event,nullptr));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA)); ESP_ERROR_CHECK(esp_wifi_start());
    // ESP32-C3 SuperMini ceramic antennas distort at full 20 dBm TX power; 8.5 dBm (34 * 0.25 dBm) stabilizes STA and SoftAP handshakes.
    ESP_ERROR_CHECK(esp_wifi_set_max_tx_power(34));
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_MIN_MODEM));
    ESP_ERROR_CHECK(mdns_init()); ESP_ERROR_CHECK(mdns_hostname_set(hostname));
    ESP_ERROR_CHECK(mdns_instance_name_set("Haier AquaLink"));
    ESP_ERROR_CHECK(mdns_service_add(nullptr,"_http","_tcp",80,nullptr,0));
    requests=xQueueCreate(3,sizeof(Request)); ESP_ERROR_CHECK(requests?ESP_OK:ESP_ERR_NO_MEM);
    scan_mutex=xSemaphoreCreateMutex(); ESP_ERROR_CHECK(scan_mutex?ESP_OK:ESP_ERR_NO_MEM);
    ESP_ERROR_CHECK(xTaskCreate(worker,"network",4096,nullptr,4,nullptr)==pdPASS?ESP_OK:ESP_ERR_NO_MEM);
    std::printf("HANDOVER LABEL\nSetup SSID: %s\nSetup Wi-Fi: WPA2 (password: aqualink)\nSetup URL: http://192.168.4.1\nLAN: http://%s.local\n",hostname,hostname);
}
void network_setup() { const Request r{Setup}; xQueueSend(requests,&r,0); }
void network_reset() { const Request r{Reset}; xQueueSend(requests,&r,0); }
bool queue_connection(const char *ssid,const char *password,const char *device_password) {
    if (firmware_busy()) return false;
    if (!ssid || !password || !ssid[0] || std::strlen(ssid)>32 || std::strlen(password)>64) return false;
    const size_t n=std::strlen(password);
    if (n && n<8) return false;
    if (n==64) for(size_t i=0;i<n;++i) if (!std::strchr("0123456789abcdefABCDEF",password[i])) return false;
    if(device_password && !security::password_valid(device_password)) return false;
    bool expected=false; if(!attempt_busy.compare_exchange_strong(expected,true)) return false;
    Request r{Apply}; std::strcpy(r.ssid,ssid); std::strcpy(r.password,password);
    r.initial=device_password!=nullptr; if(device_password) std::strcpy(r.device_password,device_password);
    xSemaphoreTake(scan_mutex,portMAX_DELAY);
    r.id=++progress.attempt; progress.phase=wifi_flow::Phase::Connecting; progress.error=wifi_flow::Error::None;
    const bool queued=xQueueSend(requests,&r,0)==pdTRUE;
    if(!queued) { progress.phase=wifi_flow::Phase::Failed; progress.error=wifi_flow::Error::Busy; attempt_busy=false; }
    xSemaphoreGive(scan_mutex); return queued;
}
bool network_apply(const char *ssid,const char *password) { return queue_connection(ssid,password,nullptr); }
bool network_begin_setup(const char *ssid,const char *password,const char *device_password) { return queue_connection(ssid,password,device_password); }
NetworkProgress network_progress() {
    xSemaphoreTake(scan_mutex,portMAX_DELAY); auto result=progress; xSemaphoreGive(scan_mutex);
    result.connected=connected; result.setup_open=ap_open; result.disconnect_reason=last_disconnect;
    if(result.connected) network_address(result.ip,sizeof(result.ip));
    return result;
}
bool network_setup_open() { return ap_open; }
const char *network_hostname() { return hostname; }
bool device_configured() {
    nvs_handle_t h; size_t n=0;
    if (nvs_open("auth",NVS_READONLY,&h)!=ESP_OK) return false;
    uint8_t configured=0; nvs_get_u8(h,"configured",&configured);
    const bool valid=configured==1 || (nvs_get_blob(h,"hash",nullptr,&n)==ESP_OK && n==32);
    nvs_close(h); return valid;
}
bool device_password_required() {
    nvs_handle_t h; uint8_t disabled=0;
    if(nvs_open("auth",NVS_READONLY,&h)!=ESP_OK) return true;
    nvs_get_u8(h,"no_password",&disabled); nvs_close(h); return disabled!=1;
}
bool network_scan_start() {
    if(firmware_busy() || attempt_busy) return false;
    xSemaphoreTake(scan_mutex,portMAX_DELAY);
    if(scan_result.scanning) { xSemaphoreGive(scan_mutex); return true; }
    scan_result.scanning=true; scan_result.error=0;
    const Request r{Scan};
    const bool queued=xQueueSend(requests,&r,0)==pdTRUE;
    if(!queued) scan_result.scanning=false;
    xSemaphoreGive(scan_mutex); return queued;
}
void network_scan_results(WifiScan &out) {
    xSemaphoreTake(scan_mutex,portMAX_DELAY); out=scan_result; xSemaphoreGive(scan_mutex);
}
void network_address(char *out,size_t size) {
    esp_netif_ip_info_t info{}; esp_netif_get_ip_info(station,&info);
    std::snprintf(out,size,IPSTR,IP2STR(&info.ip));
}
