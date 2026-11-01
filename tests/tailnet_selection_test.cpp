#include "tailnet_policy.hpp"
#include "../components/microlink/include/ml_haier_peer_policy.h"
#include <cassert>
int main() {
    uint32_t ip=0;
    assert(tailnet_policy::address("",ip) && ip==0);
    assert(tailnet_policy::address("100.66.97.119",ip) && ip==0x64426177);
    assert(!tailnet_policy::address("192.168.0.10",ip));
    assert(!tailnet_policy::address("100.128.0.1",ip));
    assert(!tailnet_policy::address("100.64.0.256",ip));
    assert(!tailnet_policy::address("100.64.0.1junk",ip));
    uint32_t picks[4]={0x64426177,0,0,0}; assert(tailnet_policy::valid(picks));
    picks[1]=picks[0]; assert(!tailnet_policy::valid(picks));
    picks[1]=0; picks[3]=0xc0a80001; assert(!tailnet_policy::valid(picks));
    ml_haier_slot slots[]={{true,true,true,1},{true,false,true,2},
                           {true,false,false,10},{true,true,false,3}};
    assert(ml_haier_victim(slots,4,true,false)==2); // automatic prefers online
    assert(ml_haier_victim(slots,4,false,false)==-1); // offline doesn't displace
    assert(ml_haier_victim(slots,4,false,true)==2); // offline chosen device wins
    slots[2].priority=true;
    assert(ml_haier_victim(slots,4,true,false)==-1); // chosen offline remains
    assert(ml_haier_victim(slots,4,false,true)==3);
    slots[3].priority=true;
    assert(ml_haier_victim(slots,4,true,true)==-1); // all four choices protected
}
