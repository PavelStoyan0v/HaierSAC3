#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace setup_address {
inline bool ipv4(const uint8_t *address,size_t length,uint8_t out[4]) {
    if(length==4) { std::memcpy(out,address,4); return true; }
    static constexpr uint8_t prefix[12]={0,0,0,0,0,0,0,0,0,0,0xff,0xff};
    if(length!=16 || std::memcmp(address,prefix,12)!=0) return false;
    std::memcpy(out,address+12,4); return true;
}
// lwIP's dual-stack HTTP listener returns IPv4-mapped IPv6 local addresses
// even when a browser connects to the numeric IPv4 setup address.
inline bool matches(const uint8_t *address,size_t length,const uint8_t *ap_ipv4) {
    if(length==4) return std::memcmp(address,ap_ipv4,4)==0;
    if(length!=16) return false;
    static constexpr uint8_t mapped_prefix[12]={0,0,0,0,0,0,0,0,0,0,0xff,0xff};
    return std::memcmp(address,mapped_prefix,12)==0 && std::memcmp(address+12,ap_ipv4,4)==0;
}
}
