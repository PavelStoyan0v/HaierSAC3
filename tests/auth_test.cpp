#include "auth.hpp"
#include <cassert>
#include <cstdio>
#include <string>
using namespace security;
int main() {
    assert(password_valid("")); assert(password_valid("x"));
    assert(password_valid(std::string(128,'a').c_str()));
    assert(!password_valid(std::string(129,'a').c_str())); assert(!password_valid(nullptr));
    const std::string a(64,'a'),b(64,'b'),c(64,'c');
    assert(token_valid(a.c_str())); assert(!token_valid("")); assert(!token_valid(nullptr));
    assert(!token_valid(std::string(65,'a').c_str())); assert(!token_valid(std::string(64,'g').c_str()));
    assert(!token_valid(std::string(64,'A').c_str()));
    assert(equal(a.c_str(),a.c_str(),64)); assert(!equal(a.c_str(),b.c_str(),64));
    Sessions sessions;
    assert(!sessions.find(a.c_str(),100));
    sessions.create(a.c_str(),b.c_str(),100);
    auto *s=sessions.find(a.c_str(),101); assert(s && equal(s->csrf,b.c_str(),64));
    assert(!equal(s->csrf,c.c_str(),64)); assert(!sessions.find(b.c_str(),101));
    assert(sessions.find(a.c_str(),100+Sessions::lifetime_ms-1));
    assert(!sessions.find(a.c_str(),100+Sessions::lifetime_ms));
    sessions.create(a.c_str(),b.c_str(),200); sessions.revoke(a.c_str()); assert(!sessions.find(a.c_str(),201));
    sessions.create(a.c_str(),b.c_str(),300); sessions.clear(); assert(!sessions.find(a.c_str(),301));
    for(int i=0;i<5;++i) { std::string token(64,char('a'+i)); sessions.create(token.c_str(),b.c_str(),400+i); }
    assert(!sessions.find(a.c_str(),500)); // bounded session eviction
    assert(sessions.find(std::string(64,'e').c_str(),500));
    Throttle throttle; assert(throttle.allowed(0)); throttle.failed(100);
    assert(!throttle.allowed(1099)); assert(throttle.allowed(1100)); throttle.failed(1100);
    assert(!throttle.allowed(3099)); assert(throttle.allowed(3100)); throttle.success(); assert(throttle.allowed(1101));
    std::puts("Authentication tokens, CSRF comparison, session expiry/eviction/revocation and throttling passed");
}
