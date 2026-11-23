#include "runtime.hpp"
#include "config.hpp"
#include "auth.hpp"
#include "image_policy.hpp"
#include "setup_address.hpp"
#include "tailnet_policy.hpp"
#include "haier/api.hpp"
#include "web_asset.hpp"
#include <atomic>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_image_format.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_ota_ops.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "lwip/sockets.h"
#include "mbedtls/pkcs5.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
namespace {
using Json=std::unique_ptr<cJSON,decltype(&cJSON_Delete)>;
security::Sessions sessions;
security::Throttle throttle;
std::atomic<bool> invalidate{false}, updating{false}, restart_pending{false};
std::atomic<bool> serving{false};
std::atomic<bool> boot_pending{false};
std::atomic<int64_t> restart_at{0};
uint64_t now() { return esp_timer_get_time()/1000; }
esp_err_t error(httpd_req_t *r,const char *status,const char *message) {
    httpd_resp_set_status(r,status); httpd_resp_set_type(r,"application/json");
    httpd_resp_set_hdr(r,"Connection","close"); httpd_resp_set_hdr(r,"Cache-Control","no-store");
    char body[192]; std::snprintf(body,sizeof(body),"{\"error\":\"%s\"}",message);
    httpd_resp_sendstr(r,body); return ESP_FAIL;
}
esp_err_t send(httpd_req_t *r,cJSON *json) {
    char *body=cJSON_PrintUnformatted(json);
    if (!body) return error(r,"503 Service Unavailable","Insufficient memory");
    httpd_resp_set_type(r,"application/json"); httpd_resp_set_hdr(r,"Cache-Control","no-store");
    httpd_resp_set_hdr(r,"X-Content-Type-Options","nosniff");
    const auto result=httpd_resp_sendstr(r,body); cJSON_free(body); return result;
}
esp_err_t accepted(httpd_req_t *r) {
    httpd_resp_set_type(r,"application/json"); httpd_resp_set_hdr(r,"Cache-Control","no-store");
    return httpd_resp_sendstr(r,"{\"accepted\":true,\"confirmed\":false}");
}
bool origin_ok(httpd_req_t *r) {
    char origin[128],host[96],expected[128],site[32];
    if (httpd_req_get_hdr_value_str(r,"Sec-Fetch-Site",site,sizeof(site))==ESP_OK && !std::strcmp(site,"cross-site")) return false;
    if (httpd_req_get_hdr_value_len(r,"Origin")==0) return true; // non-browser clients
    if (httpd_req_get_hdr_value_str(r,"Origin",origin,sizeof(origin))!=ESP_OK ||
        httpd_req_get_hdr_value_str(r,"Host",host,sizeof(host))!=ESP_OK) return false;
    std::snprintf(expected,sizeof(expected),"http://%s",host);
    return std::strcmp(expected,origin)==0;
}
void random_hex(char out[65]) {
    uint8_t bytes[32]; esp_fill_random(bytes,sizeof(bytes));
    for (size_t i=0;i<sizeof(bytes);++i) std::snprintf(out+2*i,3,"%02x",bytes[i]);
}
const security::Session *authorize(httpd_req_t *r,bool mutation,char token[65]) {
    if (invalidate.exchange(false)) sessions.clear();
    char authorization[80]; bool bearer=false;
    if (httpd_req_get_hdr_value_str(r,"Authorization",authorization,sizeof(authorization))==ESP_OK) {
        if (std::strncmp(authorization,"Bearer ",7) || !security::token_valid(authorization+7)) return nullptr;
        std::strcpy(token,authorization+7); bearer=true;
    } else {
        char cookie[512];
        if (httpd_req_get_hdr_value_str(r,"Cookie",cookie,sizeof(cookie))!=ESP_OK) return nullptr;
        char *context=nullptr;
        for (char *entry=strtok_r(cookie,";",&context); entry; entry=strtok_r(nullptr,";",&context)) {
            while (*entry==' ') ++entry;
            if (!std::strncmp(entry,"haier_session=",14) && security::token_valid(entry+14)) { std::strcpy(token,entry+14); break; }
        }
    }
    const auto *s=sessions.find(token,now());
    if (!s || (mutation && !origin_ok(r))) return nullptr;
    if (mutation && !bearer) {
        char csrf[65];
        if (httpd_req_get_hdr_value_str(r,"X-CSRF-Token",csrf,sizeof(csrf))!=ESP_OK ||
            !security::token_valid(csrf) || !security::equal(csrf,s->csrf,64)) return nullptr;
    }
    return s;
}
Json read_json(httpd_req_t *r) {
    char body[513]; int used=0;
    const uint64_t deadline=now()+5000;
    if (r->content_len<2 || r->content_len>512) return Json(nullptr,cJSON_Delete);
    while (used<int(r->content_len)) {
        int n=httpd_req_recv(r,body+used,r->content_len-used);
        if (n<=0 || now()>deadline) return Json(nullptr,cJSON_Delete);
        used+=n;
    }
    body[used]=0;
    // Reject embedded NULs, duplicate keys, and trailing non-whitespace.
    if (std::strlen(body)!=size_t(used)) return Json(nullptr,cJSON_Delete);
    const char *end=nullptr;
    Json json(cJSON_ParseWithOpts(body,&end,true),cJSON_Delete);
    if (!json || !cJSON_IsObject(json.get())) return Json(nullptr,cJSON_Delete);
    for (auto *a=json->child;a;a=a->next) for(auto *b=a->next;b;b=b->next)
        if (!std::strcmp(a->string,b->string)) return Json(nullptr,cJSON_Delete);
    return json;
}
const char *str(cJSON *j,const char *name) {
    auto *v=cJSON_GetObjectItemCaseSensitive(j,name); return cJSON_IsString(v)?v->valuestring:nullptr;
}
bool hash_password(const char *password,const uint8_t salt[16],uint8_t out[32]) {
    return mbedtls_pkcs5_pbkdf2_hmac_ext(MBEDTLS_MD_SHA256,
        reinterpret_cast<const uint8_t *>(password),std::strlen(password),salt,16,60000,32,out)==0;
}
bool password_matches(const char *password) {
    if (!security::password_valid(password)) return false;
    if(!device_password_required()) return device_configured() && !password[0];
    nvs_handle_t h; if (nvs_open("auth",NVS_READONLY,&h)!=ESP_OK) return false;
    uint8_t salt[16],expected[32],actual[32]; size_t s=sizeof(salt),d=sizeof(expected);
    bool ok=nvs_get_blob(h,"salt",salt,&s)==ESP_OK && s==16 && nvs_get_blob(h,"hash",expected,&d)==ESP_OK && d==32;
    nvs_close(h);
    return ok && hash_password(password,salt,actual) && security::equal(reinterpret_cast<char *>(actual),reinterpret_cast<char *>(expected),32);
}
bool from_setup_ap(httpd_req_t *r) {
    if (!network_setup_open()) return false;
    sockaddr_storage address{}; socklen_t length=sizeof(address);
    esp_netif_ip_info_t info{};
    auto *ap=esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
    if (!ap || esp_netif_get_ip_info(ap,&info)!=ESP_OK ||
        getsockname(httpd_req_to_sockfd(r),reinterpret_cast<sockaddr *>(&address),&length)!=0) return false;
    const auto *expected=reinterpret_cast<const uint8_t *>(&info.ip.addr);
    if (address.ss_family==AF_INET) {
        const auto *ipv4=reinterpret_cast<const sockaddr_in *>(&address);
        return setup_address::matches(reinterpret_cast<const uint8_t *>(&ipv4->sin_addr),4,expected);
    }
    if (address.ss_family==AF_INET6) {
        const auto *ipv6=reinterpret_cast<const sockaddr_in6 *>(&address);
        return setup_address::matches(reinterpret_cast<const uint8_t *>(&ipv6->sin6_addr),16,expected);
    }
    return false;
}
bool wifi_valid(const char *ssid,const char *password) {
    if (!ssid || !password || !ssid[0] || std::strlen(ssid)>32 || std::strlen(password)>64) return false;
    const size_t n=std::strlen(password);
    if(n && n<8) return false;
    if(n==64) for(size_t i=0;i<n;++i) if(!std::strchr("0123456789abcdefABCDEF",password[i])) return false;
    return true;
}
bool quiesce() {
    return bus_begin_maintenance();
}
esp_err_t captive_redirect(httpd_req_t *r) {
    static constexpr char body[]="<a href=\"http://192.168.4.1/\">Open Haier AquaLink</a>";
    httpd_resp_set_status(r,"302 Found");
    httpd_resp_set_type(r,"text/html; charset=utf-8");
    httpd_resp_set_hdr(r,"Location","http://192.168.4.1/");
    httpd_resp_set_hdr(r,"Cache-Control","no-store");
    httpd_resp_set_hdr(r,"Connection","close");
    return httpd_resp_send(r,body,sizeof(body)-1);
}
esp_err_t home(httpd_req_t *r) {
    if(from_setup_ap(r)) {
        char host[96]{};
        if(httpd_req_get_hdr_value_str(r,"Host",host,sizeof(host))==ESP_OK && std::strcmp(host,"192.168.4.1")!=0) {
            return captive_redirect(r);
        }
    }
    httpd_resp_set_type(r,"text/html; charset=utf-8"); httpd_resp_set_hdr(r,"Content-Encoding","gzip");
    httpd_resp_set_hdr(r,"Cache-Control","no-cache");
    httpd_resp_set_hdr(r,"X-Content-Type-Options","nosniff");
    httpd_resp_set_hdr(r,"Content-Security-Policy","default-src 'self'; script-src 'self' 'unsafe-inline'; style-src 'self' 'unsafe-inline'; frame-ancestors 'none'; form-action 'self'; base-uri 'none'");
    return httpd_resp_send(r,reinterpret_cast<const char *>(web_asset),sizeof(web_asset));
}
esp_err_t manifest(httpd_req_t *r) {
    static constexpr char body[]=
        "{\"name\":\"Haier AquaLink\",\"short_name\":\"AquaLink\",\"start_url\":\"/\",\"display\":\"standalone\","
        "\"background_color\":\"#f2f5f8\",\"theme_color\":\"#0f2433\","
        "\"icons\":[{\"src\":\"/icon.svg\",\"sizes\":\"any\",\"type\":\"image/svg+xml\",\"purpose\":\"any maskable\"}]}";
    httpd_resp_set_type(r,"application/manifest+json");
    httpd_resp_set_hdr(r,"Cache-Control","public, max-age=86400");
    return httpd_resp_send(r,body,sizeof(body)-1);
}
esp_err_t icon(httpd_req_t *r) {
    static constexpr char svg[]=
        "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 192 192\">"
        "<rect width=\"192\" height=\"192\" rx=\"38\" fill=\"#005AAA\"/>"
        "<text x=\"96\" y=\"96\" text-anchor=\"middle\" fill=\"#ffffff\" "
        "font-family=\"Helvetica,Arial,sans-serif\" font-size=\"60\" font-weight=\"900\" letter-spacing=\"-2\">Haier</text>"
        "<text x=\"96\" y=\"138\" text-anchor=\"middle\" fill=\"#cfe6ff\" "
        "font-family=\"Helvetica,Arial,sans-serif\" font-size=\"27\" font-weight=\"600\" letter-spacing=\"0.8\">AquaLink</text>"
        "</svg>";
    httpd_resp_set_type(r,"image/svg+xml");
    httpd_resp_set_hdr(r,"Cache-Control","public, max-age=86400");
    return httpd_resp_send(r,svg,sizeof(svg)-1);
}
esp_err_t captive_or_not_found(httpd_req_t *r,httpd_err_code_t err) {
    if(from_setup_ap(r) && std::strncmp(r->uri,"/api/",5)!=0) return captive_redirect(r);
    return error(r,err==HTTPD_405_METHOD_NOT_ALLOWED?"405 Method Not Allowed":"404 Not Found","Not found");
}
esp_err_t info(httpd_req_t *r) {
    Json j(cJSON_CreateObject(),cJSON_Delete);
    cJSON_AddStringToObject(j.get(),"hostname",network_hostname());
    cJSON_AddStringToObject(j.get(),"version",esp_app_get_description()->version);
    cJSON_AddBoolToObject(j.get(),"configured",device_configured());
    cJSON_AddBoolToObject(j.get(),"password_required",device_password_required());
    cJSON_AddBoolToObject(j.get(),"setup_allowed",!device_configured() && from_setup_ap(r));
    cJSON_AddBoolToObject(j.get(),"on_setup_network",from_setup_ap(r));
    const auto progress=network_progress();
    auto *network=cJSON_AddObjectToObject(j.get(),"network");
    cJSON_AddNumberToObject(network,"attempt",progress.attempt);
    cJSON_AddStringToObject(network,"state",wifi_flow::phase_name(progress.phase));
    cJSON_AddStringToObject(network,"error",wifi_flow::error_name(progress.error));
    cJSON_AddBoolToObject(network,"connected",progress.connected);
    cJSON_AddBoolToObject(network,"setup_open",progress.setup_open);
    cJSON_AddNumberToObject(network,"disconnect_reason",progress.disconnect_reason);
    cJSON_AddStringToObject(network,"ip",progress.ip);
    return send(r,j.get());
}
esp_err_t connection_accepted(httpd_req_t *r) {
    Json j(cJSON_CreateObject(),cJSON_Delete);
    cJSON_AddBoolToObject(j.get(),"accepted",true); cJSON_AddBoolToObject(j.get(),"connected",false);
    cJSON_AddNumberToObject(j.get(),"attempt",network_progress().attempt);
    httpd_resp_set_status(r,"202 Accepted"); return send(r,j.get());
}
esp_err_t issue_session(httpd_req_t *r) {
    if (invalidate.exchange(false)) sessions.clear();
    char token[65],csrf[65],cookie[192]; random_hex(token); random_hex(csrf);
    sessions.create(token,csrf,now());
    std::snprintf(cookie,sizeof(cookie),"haier_session=%s; Path=/; HttpOnly; SameSite=Strict; Max-Age=28800",token);
    httpd_resp_set_hdr(r,"Set-Cookie",cookie);
    Json result(cJSON_CreateObject(),cJSON_Delete);
    cJSON_AddStringToObject(result.get(),"token",token); cJSON_AddStringToObject(result.get(),"csrf",csrf);
    cJSON_AddNumberToObject(result.get(),"expires_in",28800); return send(r,result.get());
}
esp_err_t login(httpd_req_t *r) {
    if (!origin_ok(r)) return error(r,"403 Forbidden","Origin rejected");
    if (!throttle.allowed(now())) return error(r,"429 Too Many Requests","Wait before trying again");
    auto j=read_json(r);
    if (!j || cJSON_GetArraySize(j.get())!=1) return error(r,"400 Bad Request","Expected password");
    if (!password_matches(str(j.get(),"password"))) { throttle.failed(now()); return error(r,"401 Unauthorized","Incorrect password"); }
    throttle.success(); return issue_session(r);
}
esp_err_t setup(httpd_req_t *r) {
    if (!origin_ok(r) || device_configured() || !from_setup_ap(r)) return error(r,"403 Forbidden","Use the setup Wi-Fi for first setup");
    auto j=read_json(r);
    const char *ssid=j?str(j.get(),"ssid"):nullptr,*wifi=j?str(j.get(),"wifi_password"):nullptr,*password=j?str(j.get(),"password"):nullptr;
    if (!j || cJSON_GetArraySize(j.get())!=3 || !wifi_valid(ssid,wifi) || !security::password_valid(password))
        return error(r,"400 Bad Request","Invalid Wi-Fi details or device password");
    if (!network_begin_setup(ssid,wifi,password)) return error(r,"409 Conflict","A Wi-Fi connection attempt is already running");
    return connection_accepted(r);
}
esp_err_t scan_networks(httpd_req_t *r) {
    const bool mutation=r->method==HTTP_POST;
    const bool first_setup=!device_configured() && from_setup_ap(r);
    char token[65]{};
    if(!first_setup && !authorize(r,mutation,token)) return error(r,"401 Unauthorized","Log in again");
    if(mutation && !origin_ok(r)) return error(r,"403 Forbidden","Origin rejected");
    if(mutation && r->content_len) {
        auto body=read_json(r);
        if(!body || cJSON_GetArraySize(body.get())!=0) return error(r,"400 Bad Request","Expected an empty scan request");
    }
    if(mutation && !network_scan_start()) return error(r,"409 Conflict","Wi-Fi scan unavailable; retry");
    auto result=std::unique_ptr<WifiScan>(new(std::nothrow) WifiScan);
    if(!result) return error(r,"503 Service Unavailable","Insufficient memory");
    network_scan_results(*result);
    Json j(cJSON_CreateObject(),cJSON_Delete);
    cJSON_AddBoolToObject(j.get(),"scanning",result->scanning);
    cJSON_AddBoolToObject(j.get(),"ready",result->ready);
    cJSON_AddNumberToObject(j.get(),"error",result->error);
    auto *networks=cJSON_AddArrayToObject(j.get(),"networks");
    for(size_t i=0;i<result->count;++i) {
        auto *entry=cJSON_CreateObject(); cJSON_AddItemToArray(networks,entry);
        cJSON_AddStringToObject(entry,"ssid",result->networks[i].ssid);
        cJSON_AddNumberToObject(entry,"rssi",result->networks[i].rssi);
        cJSON_AddBoolToObject(entry,"secured",result->networks[i].secured);
    }
    if(mutation) httpd_resp_set_status(r,"202 Accepted");
    return send(r,j.get());
}
void nullable(cJSON *j,const char *key,bool valid,int value) {
    if(valid) cJSON_AddNumberToObject(j,key,value); else cJSON_AddNullToObject(j,key);
}
esp_err_t status(httpd_req_t *r,bool raw) {
    auto trace=std::unique_ptr<BusTrace>(new(std::nothrow) BusTrace);
    if(!trace) return error(r,"503 Service Unavailable","Insufficient memory");
    bus_trace(*trace); const auto &v=trace->view; const auto &s=v.snapshot;
    // View timestamps stop advancing if the bus worker stalls. Use wall uptime
    // for freshness so a stalled worker cannot leave the UI looking healthy.
    const auto time=now();
    Json j(cJSON_CreateObject(),cJSON_Delete);
    cJSON_AddStringToObject(j.get(),"version",esp_app_get_description()->version);
    cJSON_AddStringToObject(j.get(),"hostname",network_hostname());
    char ip[20]; network_address(ip,sizeof(ip)); cJSON_AddStringToObject(j.get(),"ip",ip);
    cJSON_AddNumberToObject(j.get(),"uptime_ms",time);
    cJSON_AddNumberToObject(j.get(),"heap",esp_get_free_heap_size());
    cJSON_AddNumberToObject(j.get(),"min_heap",esp_get_minimum_free_heap_size());
    cJSON_AddNumberToObject(j.get(),"largest_heap_block",heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
    cJSON_AddNumberToObject(j.get(),"bus_stack_free_bytes",bus_stack_free_bytes());
    cJSON_AddNumberToObject(j.get(),"http_stack_free_bytes",uxTaskGetStackHighWaterMark(nullptr));
    cJSON_AddNumberToObject(j.get(),"reset_reason",esp_reset_reason());
    cJSON_AddBoolToObject(j.get(),"data_fresh",s.complete(time,10000));
    cJSON_AddBoolToObject(j.get(),"online",v.online);
    cJSON_AddBoolToObject(j.get(),"writes_enabled",bus_writes_enabled());
    cJSON_AddBoolToObject(j.get(),"writable",v.writable && s.complete(time,10000) && !updating);
    cJSON_AddNumberToObject(j.get(),"phase",unsigned(v.phase));
    cJSON_AddNumberToObject(j.get(),"result",unsigned(v.diagnostics.result));
    cJSON_AddNumberToObject(j.get(),"writes_sent",v.diagnostics.sent);
    cJSON_AddNumberToObject(j.get(),"confirmed",v.diagnostics.confirmed);
    cJSON_AddNumberToObject(j.get(),"failed",v.diagnostics.failed);
    cJSON_AddNumberToObject(j.get(),"parser_errors",v.crc_errors);
    cJSON_AddNumberToObject(j.get(),"uart_parity_errors",trace->parity_errors);
    cJSON_AddNumberToObject(j.get(),"uart_framing_errors",trace->framing_errors);
    cJSON_AddNumberToObject(j.get(),"uart_overflows",trace->overflows);
    cJSON_AddNumberToObject(j.get(),"rx_bytes",trace->rx_bytes);
    const auto tn=tailnet_status();
    auto *vpn=cJSON_AddObjectToObject(j.get(),"tailscale");
    cJSON_AddBoolToObject(vpn,"enabled",tn.enabled);
    cJSON_AddBoolToObject(vpn,"has_key",tn.has_key);
    cJSON_AddStringToObject(vpn,"state",tn.state);
    cJSON_AddStringToObject(vpn,"ip",tn.ip);
    cJSON_AddNumberToObject(vpn,"slot_limit",4);
    auto *preferred=cJSON_AddArrayToObject(vpn,"preferred_peers");
    for(auto ip:tn.preferred) {
        char text[16]{};
        if(ip) std::snprintf(text,sizeof(text),"%u.%u.%u.%u",unsigned(ip>>24),unsigned((ip>>16)&255),unsigned((ip>>8)&255),unsigned(ip&255));
        cJSON_AddItemToArray(preferred,cJSON_CreateString(text));
    }
    auto *peer_slots=cJSON_AddArrayToObject(vpn,"peer_slots");
    for(unsigned i=0;i<tn.peer_count;++i) {
        auto *p=cJSON_CreateObject(); cJSON_AddItemToArray(peer_slots,p);
        cJSON_AddStringToObject(p,"ip",tn.peers[i].ip); cJSON_AddStringToObject(p,"name",tn.peers[i].name);
        cJSON_AddBoolToObject(p,"online",tn.peers[i].online); cJSON_AddBoolToObject(p,"preferred",tn.peers[i].preferred);
    }
    cJSON_AddNumberToObject(j.get(),"uart_rx_gpio",board::rx);
    cJSON_AddNumberToObject(j.get(),"uart_tx_gpio",board::tx);
    cJSON_AddNumberToObject(j.get(),"uart_rx_high_samples",trace->rx_high_samples);
    cJSON_AddNumberToObject(j.get(),"uart_rx_low_samples",trace->rx_low_samples);
    cJSON_AddNumberToObject(j.get(),"valid_frames",trace->valid_frames);
    cJSON_AddNumberToObject(j.get(),"ignored_frames",trace->ignored_frames);
    wifi_ap_record_t ap{}; nullable(j.get(),"wifi_rssi",esp_wifi_sta_get_ap_info(&ap)==ESP_OK,ap.rssi);
    auto *o=cJSON_AddObjectToObject(j.get(),"observed");
    const auto mode=s.mode();
    if(s.fresh(0,time,10000) && mode!=haier::Mode::Unknown)
        cJSON_AddStringToObject(o,"mode",mode==haier::Mode::Off?"off":mode==haier::Mode::Heat?"heat":"cool");
    else cJSON_AddNullToObject(o,"mode");
    nullable(o,"water_target_centiC",s.fresh(0,time,10000) && mode!=haier::Mode::Unknown,s.target());
    nullable(o,"inlet_centiC",s.fresh(1,time,10000) && s.inlet()!=INT16_MIN,s.inlet());
    nullable(o,"outlet_centiC",s.fresh(1,time,10000) && s.outlet()!=INT16_MIN,s.outlet());
    if(s.fresh(2,time,10000) && s.preset()<3) cJSON_AddStringToObject(o,"preset",s.preset()==0?"eco":s.preset()==1?"quiet":"turbo");
    else cJSON_AddNullToObject(o,"preset");
    nullable(j.get(),"heat_target_centiC",v.heat!=INT16_MIN,v.heat);
    nullable(j.get(),"cool_target_centiC",v.cool!=INT16_MIN,v.cool);
    auto *events=cJSON_AddArrayToObject(j.get(),"events");
    for(size_t i=0;i<trace->event_count;++i) {
        auto *e=cJSON_CreateObject(); cJSON_AddItemToArray(events,e); const auto &event=trace->events[i];
        cJSON_AddNumberToObject(e,"at_ms",event.at); cJSON_AddNumberToObject(e,"phase",event.phase);
        cJSON_AddNumberToObject(e,"result",event.result); cJSON_AddNumberToObject(e,"sent",event.sent);
        cJSON_AddNumberToObject(e,"confirmed",event.confirmed); cJSON_AddNumberToObject(e,"failed",event.failed);
    }
    if(raw) {
        char hex[BusTrace::capacity*2+1];
        for(size_t i=0;i<trace->size;++i) std::snprintf(hex+2*i,3,"%02x",trace->bytes[i]);
        hex[trace->size*2]=0; cJSON_AddStringToObject(j.get(),"rx_hex",hex);
        auto *times=cJSON_AddArrayToObject(j.get(),"rx_times_ms");
        for(size_t i=0;i<trace->size;++i) cJSON_AddItemToArray(times,cJSON_CreateNumber(trace->times[i]));
        auto *registers=cJSON_AddArrayToObject(j.get(),"registers");
        auto *ages=cJSON_AddArrayToObject(j.get(),"block_age_ms");
        cJSON_AddNumberToObject(j.get(),"snapshot_valid",s.valid);
        for(size_t b=0;b<4;++b) {
            cJSON_AddItemToArray(ages,cJSON_CreateNumber(time-s.at[b]));
            auto *block=cJSON_CreateArray(); cJSON_AddItemToArray(registers,block);
            for(size_t i=0;i<haier::counts[b];++i) cJSON_AddItemToArray(block,cJSON_CreateNumber(s.blocks[b][i]));
        }
    }
    return send(r,j.get());
}
esp_err_t upload(httpd_req_t *r) {
    const auto *partition=esp_ota_get_next_update_partition(nullptr);
    if(!partition || !firmware::valid_size(r->content_len,partition->size)) return error(r,"400 Bad Request","Firmware size rejected");
    if(!quiesce()) return error(r,"503 Service Unavailable","Bus not quiescent");
    updating=true;
    struct Guard { ~Guard() { if(!restart_pending) { updating=false; bus_end_maintenance(); } } } guard;
    uint8_t buffer[1024]; size_t received=0;
    const uint64_t deadline=now()+180000;
    constexpr size_t prefix=firmware::prefix_size;
    static_assert(prefix==sizeof(esp_image_header_t)+sizeof(esp_image_segment_header_t)+sizeof(esp_app_desc_t));
    while(received<prefix) {
        int n=httpd_req_recv(r,reinterpret_cast<char *>(buffer)+received,prefix-received);
        if(n<=0 || now()>deadline) return error(r,"400 Bad Request","Upload interrupted or timed out");
        received+=n;
    }
    if(!firmware::valid_prefix(buffer,received))
        return error(r,"400 Bad Request","Expected a hashed HaierSAC3 ESP32-C3 image");
    esp_ota_handle_t handle;
    if(esp_ota_begin(partition,r->content_len,&handle)!=ESP_OK) return error(r,"500 Internal Server Error","OTA begin failed");
    if(esp_ota_write(handle,buffer,received)!=ESP_OK) { esp_ota_abort(handle); return error(r,"500 Internal Server Error","OTA write failed"); }
    while(received<r->content_len) {
        int n=httpd_req_recv(r,reinterpret_cast<char *>(buffer),std::min(sizeof(buffer),size_t(r->content_len-received)));
        if(n<=0 || now()>deadline) { esp_ota_abort(handle); return error(r,"400 Bad Request","Upload interrupted or timed out"); }
        if(esp_ota_write(handle,buffer,n)!=ESP_OK) { esp_ota_abort(handle); return error(r,"500 Internal Server Error","OTA write failed"); }
        received+=n; vTaskDelay(1);
    }
    if(esp_ota_end(handle)!=ESP_OK) return error(r,"400 Bad Request","Firmware integrity check failed");
    if(esp_ota_set_boot_partition(partition)!=ESP_OK) return error(r,"500 Internal Server Error","Cannot activate firmware");
    restart_at=now()+1500; restart_pending=true; return accepted(r);
}
esp_err_t api(httpd_req_t *r) {
    if(restart_pending) return error(r,"503 Service Unavailable","Rebooting");
    char token[65]{}; const bool mutation=r->method!=HTTP_GET;
    const auto *session=authorize(r,mutation,token);
    if(!session && !mutation && !std::strcmp(r->uri,"/api/session") && device_configured() && !device_password_required())
        return issue_session(r);
    if(!session) return error(r,"401 Unauthorized","Log in again");
    if(mutation && firmware_busy()) return error(r,"409 Conflict","Firmware maintenance in progress");
    if(!mutation) {
        if(!std::strcmp(r->uri,"/api/session")) {
            Json j(cJSON_CreateObject(),cJSON_Delete); cJSON_AddStringToObject(j.get(),"csrf",session->csrf); return send(r,j.get());
        }
        return status(r,!std::strcmp(r->uri,"/api/trace"));
    }
    if(!std::strcmp(r->uri,"/api/logout")) {
        if(r->content_len) {
            auto body=read_json(r);
            if(!body || cJSON_GetArraySize(body.get())!=0) return error(r,"400 Bad Request","Expected an empty logout request");
        }
        sessions.revoke(token); httpd_resp_set_hdr(r,"Set-Cookie","haier_session=; Path=/; HttpOnly; SameSite=Strict; Max-Age=0"); return accepted(r);
    }
    if(!std::strcmp(r->uri,"/api/firmware")) return upload(r);
    auto j=read_json(r); if(!j) return error(r,"400 Bad Request","Malformed JSON");
    if(!std::strcmp(r->uri,"/api/command")) {
        if(cJSON_GetArraySize(j.get())!=2) return error(r,"400 Bad Request","Expected control and value");
        auto *value=cJSON_GetObjectItemCaseSensitive(j.get(),"value"); haier::Command command;
        if(!value || !haier::api_command(str(j.get(),"control"),cJSON_IsString(value)?value->valuestring:nullptr,
            cJSON_IsNumber(value),value->valuedouble,board::protocol(),command)) return error(r,"400 Bad Request","Unsupported command or value");
        if(!bus_command(command.kind,command.value)) return error(r,"409 Conflict","Writes disabled, busy, offline or pump data stale");
    } else if(!std::strcmp(r->uri,"/api/settings/writes")) {
        auto *enabled=cJSON_GetObjectItemCaseSensitive(j.get(),"enabled");
        if(cJSON_GetArraySize(j.get())!=1 || !cJSON_IsBool(enabled)) return error(r,"400 Bad Request","Expected boolean enabled");
        if(!quiesce()) return error(r,"503 Service Unavailable","Bus not quiescent");
        bus_enable(cJSON_IsTrue(enabled)); bus_end_maintenance();
    } else if(!std::strcmp(r->uri,"/api/settings/wifi")) {
        const char *ssid=str(j.get(),"ssid"),*password=str(j.get(),"wifi_password");
        if(cJSON_GetArraySize(j.get())!=2 || !wifi_valid(ssid,password)) return error(r,"400 Bad Request","Invalid Wi-Fi configuration");
        if(!network_apply(ssid,password)) return error(r,"409 Conflict","Network settings busy");
        return connection_accepted(r);
    } else if(!std::strcmp(r->uri,"/api/settings/tailscale") || !std::strcmp(r->uri,"/api/settings/tailscale/peers")) {
        // Enrollment credentials may only be changed via a physical LAN/AP
        // address, never over the VPN being configured.
        sockaddr_storage address{}; socklen_t length=sizeof(address);
        if(getsockname(httpd_req_to_sockfd(r),reinterpret_cast<sockaddr *>(&address),&length)!=0)
            return error(r,"403 Forbidden","Configure Tailscale from the local network");
        uint8_t local[4]{}; bool known=false;
        if(address.ss_family==AF_INET)
            known=setup_address::ipv4(reinterpret_cast<const uint8_t *>(&reinterpret_cast<sockaddr_in *>(&address)->sin_addr),4,local);
        else if(address.ss_family==AF_INET6)
            known=setup_address::ipv4(reinterpret_cast<const uint8_t *>(&reinterpret_cast<sockaddr_in6 *>(&address)->sin6_addr),16,local);
        if(!known || (local[0]==100 && (local[1]&0xc0)==64))
            return error(r,"403 Forbidden","Configure Tailscale from the local network");
        if(!std::strcmp(r->uri,"/api/settings/tailscale/peers")) {
            auto *list=cJSON_GetObjectItemCaseSensitive(j.get(),"preferred_peers"); uint32_t peers[4]{};
            if(cJSON_GetArraySize(j.get())!=1 || !cJSON_IsArray(list) || cJSON_GetArraySize(list)>4)
                return error(r,"400 Bad Request","Expected up to four preferred_peers");
            for(int i=0;i<cJSON_GetArraySize(list);++i) {
                auto *item=cJSON_GetArrayItem(list,i);
                if(!cJSON_IsString(item) || !tailnet_policy::address(item->valuestring,peers[i]))
                    return error(r,"400 Bad Request","Use Tailscale IPv4 addresses (100.64-127.x.x)");
            }
            uint32_t self=0; const auto current=tailnet_status(); tailnet_policy::address(current.ip,self);
            for(auto peer:peers) if(peer && peer==self)
                return error(r,"400 Bad Request","Choose your phone/computer IP, not the controller IP");
            if(!tailnet_save_peers(peers)) return error(r,"400 Bad Request","Duplicate peer or settings storage failed");
        } else {
            auto *enabled=cJSON_GetObjectItemCaseSensitive(j.get(),"enabled");
            auto *forget=cJSON_GetObjectItemCaseSensitive(j.get(),"forget");
            const char *key=str(j.get(),"auth_key");
            if(cJSON_GetArraySize(j.get())!=3 || !cJSON_IsBool(enabled) || !cJSON_IsBool(forget) || !key)
                return error(r,"400 Bad Request","Expected enabled, auth_key and forget");
            if(!tailnet_save(cJSON_IsTrue(enabled),key,cJSON_IsTrue(forget)))
                return error(r,"400 Bad Request","Invalid Tailscale key or settings could not be saved");
        }
        restart_at=now()+1500; restart_pending=true;
    } else if(!std::strcmp(r->uri,"/api/settings/password")) {
        const char *password=str(j.get(),"password");
        if(cJSON_GetArraySize(j.get())!=1 || !security::password_valid(password)) return error(r,"400 Bad Request","Invalid password");
        if(!quiesce()) return error(r,"503 Service Unavailable","Bus not quiescent");
        const bool saved=server_password_set(password); bus_end_maintenance();
        if(!saved) return error(r,"500 Internal Server Error","Password storage failed");
    } else return error(r,"404 Not Found","Unknown endpoint");
    return accepted(r);
}
void supervisor(void *) {
    bool pending=boot_pending.load();
    const uint64_t boot=now();
    for(;;) {
        if(restart_pending && now()>=uint64_t(restart_at.load())) esp_restart();
        if(pending && now()-boot>=30000) {
            const View v=bus_view();
            // A disconnected pump/router is not a firmware failure. Require a
            // live bus worker, allocated server and viable heap, not fresh pump data.
            if(serving && v.now && now()-v.now<2000 && esp_get_free_heap_size()>24000) {
                if(esp_ota_mark_app_valid_cancel_rollback()==ESP_OK) { pending=false; boot_pending=false; bus_end_maintenance(); }
            }
            if(pending && now()-boot>=60000) esp_ota_mark_app_invalid_rollback_and_reboot();
        }
        vTaskDelay(pdMS_TO_TICKS(200));
    }
}
} // namespace
bool server_password_set(const char *password) {
    if(!security::password_valid(password)) return false;
    uint8_t salt[16]{},hash[32]{};
    const bool enabled=password[0]!=0;
    if(enabled) { esp_fill_random(salt,sizeof(salt)); if(!hash_password(password,salt,hash)) return false; }
    nvs_handle_t h; if(nvs_open("auth",NVS_READWRITE,&h)!=ESP_OK) return false;
    bool ok=true;
    if(enabled) ok=nvs_set_blob(h,"salt",salt,sizeof(salt))==ESP_OK && nvs_set_blob(h,"hash",hash,sizeof(hash))==ESP_OK;
    else {
        const auto a=nvs_erase_key(h,"salt"),b=nvs_erase_key(h,"hash");
        ok=(a==ESP_OK || a==ESP_ERR_NVS_NOT_FOUND) && (b==ESP_OK || b==ESP_ERR_NVS_NOT_FOUND);
    }
    ok=ok && nvs_set_u8(h,"no_password",!enabled)==ESP_OK && nvs_set_u8(h,"configured",1)==ESP_OK && nvs_commit(h)==ESP_OK;
    nvs_close(h); server_forget_sessions(); return ok;
}
void server_forget_sessions() { invalidate=true; }
bool firmware_busy() { return updating || restart_pending || boot_pending; }
void server_start() {
    esp_ota_img_states_t state;
    boot_pending=esp_ota_get_state_partition(esp_ota_get_running_partition(),&state)==ESP_OK && state==ESP_OTA_IMG_PENDING_VERIFY;
    if(boot_pending) ESP_ERROR_CHECK(bus_begin_maintenance()?ESP_OK:ESP_FAIL);
    httpd_config_t config=HTTPD_DEFAULT_CONFIG(); config.server_port=80; config.stack_size=12288;
    config.max_uri_handlers=24; config.max_open_sockets=7; config.lru_purge_enable=true;
    config.recv_wait_timeout=5; config.send_wait_timeout=5;
    httpd_handle_t server=nullptr; ESP_ERROR_CHECK(httpd_start(&server,&config));
    auto route=[&](const char *uri,httpd_method_t method,esp_err_t(*handler)(httpd_req_t *)) {
        httpd_uri_t descriptor{}; descriptor.uri=uri; descriptor.method=method; descriptor.handler=handler;
        ESP_ERROR_CHECK(httpd_register_uri_handler(server,&descriptor));
    };
    route("/",HTTP_GET,home); route("/manifest.webmanifest",HTTP_GET,manifest); route("/icon.svg",HTTP_GET,icon);
    route("/api/info",HTTP_GET,info);
    route("/api/setup",HTTP_POST,setup); route("/api/login",HTTP_POST,login);
    route("/api/wifi/networks",HTTP_GET,scan_networks); route("/api/wifi/networks",HTTP_POST,scan_networks);
    for(const char *uri:{"/api/session","/api/status","/api/trace"}) route(uri,HTTP_GET,api);
    for(const char *uri:{"/api/logout","/api/command","/api/settings/writes","/api/settings/wifi","/api/settings/password","/api/settings/tailscale","/api/settings/tailscale/peers","/api/firmware"}) route(uri,HTTP_POST,api);
    ESP_ERROR_CHECK(httpd_register_err_handler(server,HTTPD_404_NOT_FOUND,captive_or_not_found));
    ESP_ERROR_CHECK(httpd_register_err_handler(server,HTTPD_405_METHOD_NOT_ALLOWED,captive_or_not_found));
    serving=true;
    ESP_ERROR_CHECK(xTaskCreate(supervisor,"boot_guard",4096,nullptr,3,nullptr)==pdPASS?ESP_OK:ESP_ERR_NO_MEM);
}
