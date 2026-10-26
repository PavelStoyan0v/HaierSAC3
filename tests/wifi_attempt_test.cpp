#include "wifi_attempt.hpp"
#include <cassert>
#include <cstdio>
using namespace wifi_flow;
int main() {
    Attempt attempt; attempt.start(100);
    assert(!attempt.verified(200,false,false,false,0));
    assert(!attempt.verified(300,true,false,true,0)); // association is not DHCP success
    assert(!attempt.verified(400,true,true,false,0)); // wrong/previous network cannot succeed
    assert(attempt.verified(500,true,true,true,0));
    assert(attempt.phase==Phase::Connecting); // persistence must still succeed
    attempt.committed(); assert(attempt.phase==Phase::Connected);
    attempt.start(1000); assert(!attempt.verified(4000,false,false,false,15));
    assert(attempt.phase==Phase::Failed && attempt.error==Error::Authentication);
    attempt.start(1000); attempt.verified(2000,false,false,false,201);
    assert(attempt.phase==Phase::Failed && attempt.error==Error::NotFound);
    attempt.start(1000); attempt.verified(30999,true,false,true,0);
    assert(attempt.phase==Phase::Connecting);
    attempt.verified(31000,true,false,true,0); assert(attempt.error==Error::Timeout);
    attempt.start(32000); assert(attempt.phase==Phase::Connecting && attempt.error==Error::None);
    assert(attempt.verified(33000,true,true,true,0)); attempt.fail(Error::Storage);
    assert(attempt.phase==Phase::Failed && attempt.error==Error::Storage);
    std::puts("Wi-Fi attempts: no false success on acceptance/association; DHCP, target, failures, timeout and retry passed");
}
