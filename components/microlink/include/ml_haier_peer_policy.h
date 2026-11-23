#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    bool active;
    bool online;
    bool session_up;
    uint64_t last_activity;
} ml_haier_slot;

/* Choose an active WireGuard slot to fill or evict when admitting a peer.
 * - Passive admission (on_demand == false, e.g. netmap preload):
 *     uses any free slot, or replaces an offline sessionless slot (tier 0)
 *     when the incoming peer is online. Never evicts an online or active peer.
 * - On-demand admission (on_demand == true, peer is actively talking to us
 *     via DISCO or WireGuard handshake):
 *     always yields a slot, preferring:
 *       tier 0: offline without a live WireGuard session
 *       tier 1: online without a live WireGuard session (idle tailnet peers)
 *       tier 2: live WireGuard session (least-recently-active LRU)
 *     within the lowest tier, evicts the smallest last_activity. */
static inline int ml_haier_victim(const ml_haier_slot *slots, size_t count,
                                  bool incoming_online, bool on_demand) {
    if (!on_demand && !incoming_online) return -1;
    int victim = -1;
    int best_tier = 99;
    uint64_t oldest = UINT64_MAX;
    for (size_t i = 0; i < count; ++i) {
        if (!slots[i].active) return (int)i;
        int tier = slots[i].session_up ? 2 : (slots[i].online ? 1 : 0);
        if (!on_demand && tier > 0) continue;
        if (victim < 0 || tier < best_tier ||
            (tier == best_tier && slots[i].last_activity < oldest)) {
            victim = (int)i;
            best_tier = tier;
            oldest = slots[i].last_activity;
        }
    }
    return victim;
}
