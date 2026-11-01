#include "runtime.hpp"
#include "tailnet_policy.hpp"
#include "microlink.h"
#include "esp_heap_caps.h"
#include "esp_sntp.h"
#include "esp_log.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <cstring>
#include <cstdio>
#include <ctime>

namespace {
portMUX_TYPE lock=portMUX_INITIALIZER_UNLOCKED;
TailnetStatus view;
char auth_key[256]{};
microlink_t *client=nullptr; // Owned only by the manager task.
uint32_t preferred[4]{};
void publish_peers() {
    TailnetPeer peers[4]{}; unsigned count=0;
    for(int i=0;i<microlink_get_peer_count(client) && i<4;++i) {
        microlink_peer_info_t info{};
        if(microlink_get_peer_info(client,i,&info)!=ESP_OK) continue;
        microlink_ip_to_str(info.vpn_ip,peers[count].ip);
        std::snprintf(peers[count].name,sizeof(peers[count].name),"%.63s",info.hostname);
        peers[count].online=info.online;
        for(auto ip:preferred) if(ip && ip==info.vpn_ip) peers[count].preferred=true;
        ++count;
    }
    portENTER_CRITICAL(&lock); std::memcpy(view.peers,peers,sizeof(peers)); view.peer_count=count; portEXIT_CRITICAL(&lock);
}
void publish(const char *state, uint32_t ip=0) {
    char address[16]{}; if(ip) microlink_ip_to_str(ip,address);
    portENTER_CRITICAL(&lock);
    std::snprintf(view.state,sizeof(view.state),"%s",state);
    std::snprintf(view.ip,sizeof(view.ip),"%s",address);
    portEXIT_CRITICAL(&lock);
}
void manager(void *) {
    // Let OTA's boot guard validate the local controller before allocating VPN
    // resources. A network/auth failure must not prevent local operation.
    vTaskDelay(pdMS_TO_TICKS(35000));
    bool clock_started=false;
    for(;;) {
        if(!network_progress().connected) publish("waiting_for_wifi");
        else if(!clock_started) {
            esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
            esp_sntp_setservername(0,"pool.ntp.org");
            esp_sntp_init(); clock_started=true;
            publish("waiting_for_time");
        } else if(!client && std::time(nullptr)<1700000000) publish("waiting_for_time");
        else if(!client) {
            // Leave headroom for the web server, Wi-Fi and OTA. No busy retry
            // after an allocation/start failure; settings remain reachable.
            if(esp_get_free_heap_size()<110000 || heap_caps_get_largest_free_block(MALLOC_CAP_8BIT)<40000) {
                publish("insufficient_memory"); break;
            }
            microlink_config_t cfg{};
            cfg.auth_key=auth_key; cfg.device_name=network_hostname();
            cfg.enable_derp=true; cfg.enable_stun=true; cfg.enable_disco=true;
            cfg.max_peers=4; cfg.derp_tls_verify=true;
            std::memcpy(cfg.preferred_peer_ips,preferred,sizeof(preferred));
            client=microlink_init(&cfg);
            if(!client) { publish("initialization_failed"); break; }
            if(microlink_start(client)!=ESP_OK) {
                microlink_stop(client); microlink_destroy(client); client=nullptr;
                publish("start_failed"); break;
            }
        } else {
            if(microlink_restart_requested(client)) {
                microlink_stop(client); microlink_destroy(client); client=nullptr;
                publish("reconnecting");
                vTaskDelay(pdMS_TO_TICKS(5000)); continue;
            }
            const char *states[]={"idle","waiting_for_wifi","connecting","registering","connected","reconnecting","error"};
            const auto state=unsigned(microlink_get_state(client));
            publish(state<7?states[state]:"error",microlink_get_vpn_ip(client));
            publish_peers();
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
    vTaskDelete(nullptr);
}
}
TailnetStatus tailnet_status() {
    portENTER_CRITICAL(&lock); const auto copy=view; portEXIT_CRITICAL(&lock); return copy;
}
bool tailnet_save_peers(const uint32_t peers[4]) {
    if(!tailnet_policy::valid(peers)) return false;
    nvs_handle_t h; if(nvs_open("tailnet",NVS_READWRITE,&h)!=ESP_OK) return false;
    const bool ok=nvs_set_blob(h,"preferred",peers,16)==ESP_OK && nvs_commit(h)==ESP_OK;
    nvs_close(h); return ok;
}
bool tailnet_save(bool enabled,const char *key,bool forget) {
    if(!key || std::strlen(key)>=sizeof(auth_key) || (forget && enabled)) return false;
    if(key[0] && (std::strncmp(key,"tskey-auth-",11)!=0 || std::strlen(key)<20)) return false;
    for(const char *p=key;*p;++p) if(*p<'!' || *p>'~') return false;
    nvs_handle_t h; if(nvs_open("tailnet",NVS_READWRITE,&h)!=ESP_OK) return false;
    char existing[256]{}; size_t size=sizeof(existing);
    nvs_get_str(h,"auth_key",existing,&size);
    bool ok=!(enabled && !key[0] && !existing[0]);
    if(ok && forget) { auto e=nvs_erase_key(h,"auth_key"); ok=e==ESP_OK || e==ESP_ERR_NVS_NOT_FOUND; }
    else if(ok && key[0]) ok=nvs_set_str(h,"auth_key",key)==ESP_OK;
    if(ok) ok=nvs_set_u8(h,"enabled",enabled)==ESP_OK;
    if(ok && forget) ok=nvs_set_u8(h,"forget",1)==ESP_OK;
    if(ok) ok=nvs_commit(h)==ESP_OK;
    nvs_close(h); std::memset(existing,0,sizeof(existing)); return ok;
}
void tailnet_start() {
    uint8_t enabled=0,forget=0; nvs_handle_t h;
    if(nvs_open("tailnet",NVS_READWRITE,&h)==ESP_OK) {
        nvs_get_u8(h,"enabled",&enabled); nvs_get_u8(h,"forget",&forget);
        size_t preferred_size=sizeof(preferred);
        if(nvs_get_blob(h,"preferred",preferred,&preferred_size)!=ESP_OK || preferred_size!=sizeof(preferred) || !tailnet_policy::valid(preferred))
            std::memset(preferred,0,sizeof(preferred));
        size_t size=sizeof(auth_key); nvs_get_str(h,"auth_key",auth_key,&size);
        if(forget && microlink_factory_reset()==ESP_OK) { nvs_erase_key(h,"forget"); nvs_erase_key(h,"preferred"); std::memset(preferred,0,sizeof(preferred)); nvs_commit(h); }
        nvs_close(h);
    }
    view.enabled=enabled!=0; view.has_key=auth_key[0]!=0;
    std::memcpy(view.preferred,preferred,sizeof(preferred));
    publish(view.enabled?"starting":"disabled");
    if(view.enabled && view.has_key && xTaskCreate(manager,"tailnet",4096,nullptr,2,nullptr)!=pdPASS)
        publish("insufficient_memory");
}
