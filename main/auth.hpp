#pragma once
#include <array>
#include <cstdint>
#include <cstring>
namespace security {
inline bool password_valid(const char *password) { return password && std::strlen(password)<=128; }
inline bool equal(const char *a, const char *b, size_t n) {
    volatile unsigned difference = 0;
    for (size_t i=0; i<n; ++i) difference |= unsigned(uint8_t(a[i]) ^ uint8_t(b[i]));
    return difference == 0;
}
inline bool token_valid(const char *s) {
    if (!s || std::strlen(s)!=64) return false;
    for (size_t i=0;i<64;++i) if (!((s[i]>='0'&&s[i]<='9')||(s[i]>='a'&&s[i]<='f'))) return false;
    return true;
}
struct Session { char token[65]{}, csrf[65]{}; uint64_t expires=0; };
class Sessions {
    std::array<Session,4> slots_{};
public:
    static constexpr uint64_t lifetime_ms=8*60*60*1000ULL;
    const Session &create(const char *token, const char *csrf, uint64_t now) {
        auto *slot=&slots_[0];
        for (auto &s:slots_) if (s.expires < slot->expires) slot=&s;
        std::strcpy(slot->token,token); std::strcpy(slot->csrf,csrf);
        slot->expires=now+lifetime_ms; return *slot;
    }
    const Session *find(const char *token, uint64_t now) const {
        if (!token_valid(token)) return nullptr;
        for (const auto &s:slots_) if (now<s.expires && equal(token,s.token,64)) return &s;
        return nullptr;
    }
    void revoke(const char *token) {
        if (!token_valid(token)) return;
        for (auto &s:slots_) if (equal(token,s.token,64)) s={};
    }
    void clear() { slots_={}; }
};
class Throttle {
    unsigned failures_=0;
    uint64_t after_=0;
public:
    bool allowed(uint64_t now) const { return now>=after_; }
    void failed(uint64_t now) { if (failures_<6) ++failures_; after_=now+(1000ULL<<(failures_-1)); }
    void success() { failures_=0; after_=0; }
};
} // namespace security
