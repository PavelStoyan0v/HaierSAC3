#pragma once
#include <stdint.h>
#include <stddef.h>
/* Keep the embedded node an HTTP endpoint, never a router. Header bytes are
 * copied from a chained pbuf by the caller. Reject fragments and IPv6. */
static inline int ml_haier_http_packet(const uint8_t *h,size_t n,uint32_t own_ip) {
    if(n<40 || (h[0]>>4)!=4) return 0;
    const size_t ihl=(h[0]&15)*4;
    if(ihl<20 || ihl+20>n || h[9]!=6 || (h[6]&0x3f)!=0 || h[7]!=0) return 0;
    const uint32_t dst=((uint32_t)h[16]<<24)|((uint32_t)h[17]<<16)|((uint32_t)h[18]<<8)|h[19];
    return own_ip && dst==own_ip && h[ihl+2]==0 && h[ihl+3]==80;
}
