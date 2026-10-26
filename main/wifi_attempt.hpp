#pragma once
#include <cstdint>
namespace wifi_flow {
enum class Phase { Idle, Connecting, Connected, Failed };
enum class Error { None, Authentication, NotFound, Timeout, Storage, Busy };
inline Error disconnect_error(int reason) {
    if(reason==2 || reason==15 || reason==202 || reason==204) return Error::Authentication;
    if(reason==201 || reason==210 || reason==211 || reason==212) return Error::NotFound;
    return Error::None;
}
class Attempt {
    uint64_t started_=0;
public:
    Phase phase=Phase::Idle;
    Error error=Error::None;
    void start(uint64_t now) { started_=now; phase=Phase::Connecting; error=Error::None; }
    void fail(Error why) { phase=Phase::Failed; error=why; }
    bool verified(uint64_t now,bool associated,bool has_ip,bool correct_network,int reason) {
        if(phase!=Phase::Connecting) return false;
        if(associated && has_ip && correct_network) return true;
        const auto why=disconnect_error(reason);
        if(why!=Error::None) fail(why);
        else if(now-started_>=30000) fail(Error::Timeout);
        return false;
    }
    void committed() { phase=Phase::Connected; error=Error::None; }
};
inline const char *phase_name(Phase phase) {
    switch(phase) { case Phase::Idle:return "idle";case Phase::Connecting:return "connecting";case Phase::Connected:return "connected";default:return "failed"; }
}
inline const char *error_name(Error error) {
    switch(error) {case Error::None:return "";case Error::Authentication:return "authentication_failed";case Error::NotFound:return "network_not_found";case Error::Timeout:return "connection_timeout";case Error::Storage:return "storage_failed";default:return "busy";}
}
}
