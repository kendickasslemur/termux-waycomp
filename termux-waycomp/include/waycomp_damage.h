#ifndef WAYCOMP_DAMAGE_H
#define WAYCOMP_DAMAGE_H

#include "waycomp_ipc.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct waycomp_damage_ring {
    waycomp_rect_t rects[WAYCOMP_MAX_DAMAGE_RECTS];
    uint32_t count;
    bool full_damage;
    bool coalesced;
    int32_t surface_width;
    int32_t surface_height;
} waycomp_damage_ring_t;

void waycomp_damage_init(waycomp_damage_ring_t *ring, int32_t width, int32_t height);
void waycomp_damage_reset(waycomp_damage_ring_t *ring);
void waycomp_damage_add(waycomp_damage_ring_t *ring, int32_t x, int32_t y, int32_t w, int32_t h);
void waycomp_damage_mark_full(waycomp_damage_ring_t *ring);
uint32_t waycomp_damage_export(const waycomp_damage_ring_t *ring,
                               waycomp_rect_t *out_rects,
                               uint32_t max_rects);

#ifdef __cplusplus
}
#endif

#endif /* WAYCOMP_DAMAGE_H */
