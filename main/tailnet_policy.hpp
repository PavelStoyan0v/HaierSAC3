#pragma once
#include <cstdint>
namespace tailnet_policy {
inline bool address(const char *s,uint32_t &out) {
    if(!s) return false;
    if(!*s) { out=0; return true; }
    uint32_t value=0;
    for(int part=0;part<4;++part) {
        unsigned octet=0,digits=0;
        while(*s>='0' && *s<='9') {
            if(++digits>3) return false;
            octet=octet*10+unsigned(*s++-'0');
        }
        if(!digits || octet>255) return false;
        value=(value<<8)|octet;
        if(part<3) { if(*s++!='.') return false; }
        else if(*s) return false;
    }
    if((value&0xffc00000U)!=0x64400000U) return false;
    out=value; return true;
}
inline bool valid(const uint32_t peers[4]) {
    for(int i=0;i<4;++i) {
        if(peers[i] && (peers[i]&0xffc00000U)!=0x64400000U) return false;
        for(int j=0;j<i;++j) if(peers[i] && peers[i]==peers[j]) return false;
    }
    return true;
}
}
