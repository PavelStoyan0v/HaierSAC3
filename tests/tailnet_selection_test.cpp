#include "tailnet_policy.hpp"
#include "../components/microlink/include/ml_haier_peer_policy.h"
#include <cassert>

int main() {
    uint32_t ip = 0;
    assert(tailnet_policy::address("", ip) && ip == 0);
    assert(tailnet_policy::address("100.66.97.119", ip) && ip == 0x64426177);
    assert(!tailnet_policy::address("192.168.0.10", ip));
    assert(!tailnet_policy::address("100.128.0.1", ip));
    assert(!tailnet_policy::address("100.64.0.256", ip));
    assert(!tailnet_policy::address("100.64.0.1junk", ip));

    // Free slot is always chosen first (both passive and on-demand).
    ml_haier_slot with_free[] = {
        {true, true, true, 100},
        {false, false, false, 0},
        {true, false, false, 1},
    };
    assert(ml_haier_victim(with_free, 3, true, false) == 1);
    assert(ml_haier_victim(with_free, 3, false, true) == 1);

    // Full table with mixed tiers:
    //   slot 0: live WG session, activity 500 (tier 2)
    //   slot 1: online idle (no WG session), activity 20 (tier 1)
    //   slot 2: offline idle, activity 10 (tier 0)
    //   slot 3: offline idle, activity 5 (tier 0, oldest)
    ml_haier_slot mixed[] = {
        {true, true, true, 500},
        {true, true, false, 20},
        {true, false, false, 10},
        {true, false, false, 5},
    };
    // Passive netmap add: offline incoming never evicts; online replaces oldest offline idle.
    assert(ml_haier_victim(mixed, 4, false, false) == -1);
    assert(ml_haier_victim(mixed, 4, true, false) == 3);
    // On-demand incoming packet also prefers oldest offline idle first.
    assert(ml_haier_victim(mixed, 4, true, true) == 3);

    // When all slots are online (no tier 0):
    //   passive netmap add must NOT churn online slots;
    //   on-demand incoming packet evicts oldest online idle (tier 1) ahead of live sessions!
    ml_haier_slot all_online[] = {
        {true, true, true, 10},   // live WG session (tier 2)
        {true, true, false, 200}, // idle server (tier 1)
        {true, true, false, 50},  // older idle server (tier 1)
        {true, true, true, 300},  // live WG session (tier 2)
    };
    assert(ml_haier_victim(all_online, 4, true, false) == -1);
    assert(ml_haier_victim(all_online, 4, true, true) == 2);

    // When every slot has a live WG session (all tier 2):
    //   on-demand incoming packet evicts least-recently-used (oldest activity).
    ml_haier_slot all_active[] = {
        {true, true, true, 400},
        {true, true, true, 100},
        {true, true, true, 900},
        {true, true, true, 250},
    };
    assert(ml_haier_victim(all_active, 4, true, false) == -1);
    assert(ml_haier_victim(all_active, 4, true, true) == 1);
}
