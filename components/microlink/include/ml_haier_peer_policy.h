#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef struct { bool active,online,priority; uint64_t last_activity; } ml_haier_slot;
/* Keep the peer bound, but do not let offline cached nodes starve online users. */
static inline int ml_haier_victim(const ml_haier_slot *slots,size_t count,
                                  bool incoming_online,bool incoming_priority) {
    if(!incoming_online && !incoming_priority) return -1;
    int victim=-1; uint64_t oldest=UINT64_MAX;
    for(size_t i=0;i<count;++i) {
        if(!slots[i].active || slots[i].priority) continue;
        if(!incoming_priority && slots[i].online) continue;
        if(victim<0 || (slots[victim].online && !slots[i].online) ||
           (slots[victim].online==slots[i].online && slots[i].last_activity<oldest)) {
            victim=(int)i; oldest=slots[i].last_activity;
        }
    }
    return victim;
}
