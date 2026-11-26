/* Escape from Mt. Drash game core. Variable names follow the BASIC. */
#ifndef DRASH_H
#define DRASH_H

#include <stdint.h>
#include "cbmfloat.h"

typedef struct {
    cbm_fp fp;                 /* float accumulator and RND seed */
    int16_t z[13][13];         /* Z%(12,12): 0 wall, 1 open, 2 seen, 3 key, 4 exit */
    int dx[4], dy[4];          /* DX(3), DY(3) */
    int mx[20], my[20];        /* MX(19), MY(19) monster positions */
    int lv, ct;                /* LV level, CT monster count - 1 */
    int px, py, f, s;          /* PX, PY, F, S */
} drash;

void drash_init_tables(drash *g);
void drash_make_maze(drash *g);
void drash_place_monsters(drash *g);

#endif
