#include "../components/microlink/include/ml_haier_ingress.h"
#include "../components/microlink/include/ml_haier_peer_policy.h"
#include <cassert>
int main() {
    ml_haier_slot slots[]={{true,true,false,1},{true,true,false,2},
                           {true,false,false,10},{true,false,false,5}};
    assert(ml_haier_victim(slots,4,true,false)==3);
    assert(ml_haier_victim(slots,4,false,false)==-1);
    slots[3].session_up=true;
    assert(ml_haier_victim(slots,4,true,false)==2);
    slots[2].online=true;
    assert(ml_haier_victim(slots,4,true,false)==-1);
    assert(ml_haier_victim(slots,4,true,true)==0);
    uint8_t p[80]{}; p[0]=0x45; p[9]=6;
    p[16]=100; p[17]=64; p[18]=1; p[19]=2; p[23]=80;
    assert(ml_haier_http_packet(p,40,0x64400102));
    assert(!ml_haier_http_packet(p,39,0x64400102));
    assert(!ml_haier_http_packet(p,40,0x64400103));
    p[23]=22; assert(!ml_haier_http_packet(p,40,0x64400102)); p[23]=80;
    p[9]=17; assert(!ml_haier_http_packet(p,40,0x64400102)); p[9]=6;
    p[6]=0x20; assert(!ml_haier_http_packet(p,40,0x64400102)); p[6]=0;
    p[7]=1; assert(!ml_haier_http_packet(p,40,0x64400102)); p[7]=0;
    p[0]=0x65; assert(!ml_haier_http_packet(p,40,0x64400102));
    p[0]=0x44; assert(!ml_haier_http_packet(p,40,0x64400102));
    p[0]=0x46; p[23]=0; p[27]=80;
    assert(ml_haier_http_packet(p,44,0x64400102));
    assert(!ml_haier_http_packet(p,40,0x64400102));
}
