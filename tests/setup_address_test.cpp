#include "setup_address.hpp"
#include <cassert>
#include <cstdio>
int main() {
    const uint8_t ap[]={192,168,4,1},station[]={192,168,1,50};
    uint8_t out[4]{};
    uint8_t mapped[]={0,0,0,0,0,0,0,0,0,0,255,255,192,168,4,1};
    assert(setup_address::matches(ap,4,ap));
    assert(setup_address::matches(mapped,16,ap));
    assert(setup_address::ipv4(ap,4,out)); assert(std::memcmp(out,ap,4)==0);
    assert(setup_address::ipv4(mapped,16,out)); assert(std::memcmp(out,ap,4)==0);
    assert(!setup_address::ipv4(mapped,15,out));
    assert(!setup_address::matches(station,4,ap));
    mapped[15]=2; assert(!setup_address::matches(mapped,16,ap));
    mapped[15]=1; mapped[0]=0x20; assert(!setup_address::matches(mapped,16,ap));
    assert(!setup_address::ipv4(mapped,16,out));
    assert(!setup_address::matches(ap,0,ap)); assert(!setup_address::matches(mapped,15,ap));
    std::puts("Setup interface: IPv4 and mapped IPv6 accepted; other interfaces rejected");
}
