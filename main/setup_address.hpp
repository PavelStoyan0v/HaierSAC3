#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace setup_address {
// lwIP's dual-stack HTTP listener returns IPv4-mapped IPv6 local addresses
// even when a browser connects to the numeric IPv4 setup address.
inline bool matches(const uint8_t *address,size_t length,const uint8_t *ap_ipv4) {
    if(length==4) return std::memcmp(address,ap_ipv4,4)==0;
    if(length!=16) return false;
    static constexpr uint8_t mapped_prefix[12]={0,0,0,0,0,0,0,0,0,0,0xff,0xff};
    return std::memcmp(address,mapped_prefix,12)==0 && std::memcmp(address+12,ap_ipv4,4)==0;
}
}
