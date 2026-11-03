/*
 * damage.h: partial damage reporting for the compositor.
 * Pure logic, no GL: row change detection by hash, a capped list of
 * framebuffer rects (top-left origin), the damage_tracking mode, and a
 * global generation counter that forces full damage after config changes.
 */
#pragma once
#include "data-types.h"

#define DAMAGE_MAX_RECTS 32

typedef enum { DAMAGE_MODE_YES, DAMAGE_MODE_NO, DAMAGE_MODE_LOG } DamageMode;

typedef struct {
    uint64_t *pending, *presented;
    unsigned count;
    bool all_dirty;
} DamageRows;

typedef struct { int x, y, w, h; } DamageRect;

typedef struct {
    DamageRect rects[DAMAGE_MAX_RECTS];
    unsigned count;
    int fb_w, fb_h;
    bool full;
    const char *full_reason;
} DamageList;

uint64_t damage_hash(const void *data, size_t len);

void damage_rows_resize(DamageRows *dr, unsigned count);
void damage_rows_set(DamageRows *dr, unsigned row, const void *data, size_t len);
void damage_rows_set_blank(DamageRows *dr, unsigned row);
bool damage_rows_is_dirty(const DamageRows *dr, unsigned row);
void damage_rows_commit(DamageRows *dr);
void damage_rows_free(DamageRows *dr);

void damage_list_reset(DamageList *dl, int fb_w, int fb_h);
void damage_list_full(DamageList *dl, const char *reason);
void damage_list_add(DamageList *dl, int x, int y, int w, int h);
uint64_t damage_list_area(const DamageList *dl);

extern uint64_t damage_generation;
void damage_invalidate_all(void);
DamageMode damage_mode(void);
void damage_log_frame(const DamageList *dl, monotonic_t now);
