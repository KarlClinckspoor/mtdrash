/* Escape from Mt. Drash game core. Variable names follow the BASIC. */
#ifndef DRASH_H
#define DRASH_H

#include <stdint.h>
#include "cbmfloat.h"

#ifndef DRASH_NO_MACHINE
#include "machine.h"
#endif

typedef struct { const uint8_t *p; int n; } bstr_t;

typedef struct { int line, st; } drash_ret;

typedef struct drash drash;

struct drash {
    cbm_fp fp;                 /* float accumulator and RND seed */
    int16_t z[13][13];         /* Z%(12,12): 0 wall, 1 open, 2 seen, 3 key, 4 exit */
    int dx[4], dy[4];          /* DX(3), DY(3) */
    int mx[20], my[20];        /* MX(19), MY(19) monster positions */
    int lv, ct;                /* LV level, CT monster count - 1 */
    int px, py, f, s;          /* PX, PY, F, S */
    void (*monster_placed)(drash *g, int i);   /* line 63035 display hook */
    void (*on_stmt)(drash *g, int line, int stmt, int outcome);  /* timing: statement executed */

#ifndef DRASH_NO_MACHINE
    machine m;

    /* remaining BASIC variables */
    int dd, l, n, c, p, cs, tm, pf, q, sn, i, j, fl, hf, ss, x, y;
    int mxs, mys, x1, y1, v, si, a, b, di, lr, dxs, dys, sw, t, w, u;
    int lx, ly, h, xp, xm, pp, mp, ht, mt, mm, d, zz;
    bstr_t mt_s[13], f_s[4], mn_s[5], r_s[6];  /* MT$() F$() MN$() R$() */
    bstr_t q_s, p_s, b_s, h_s, v_s, s_s, s2_s; /* Q$ P$ B$ H$ V$ S$ S2$ */
    int c_s;                   /* C$: PETSCII code, -1 for "" */
    uint8_t s_buf[128], s2_buf[256];
    int data_ptr;

    /* interpreter state */
    int line, st;              /* next line and statement to execute */
    drash_ret gstack[16];
    int gsp;
    int for_max;               /* limit of the FOR loop spanning lines */
    long debt;                 /* cycles still owed by the last step */
    long budget;
    int halted;
    int stop;                  /* tests/replays: pause the program before the next step */
    uint32_t get_calls;        /* GET statements executed (for tests) */
    int (*get_hook)(drash *g, int line);  /* tests: supply the key for a GET */
#endif
};

void drash_init_tables(drash *g);
void drash_make_maze(drash *g);
void drash_place_monsters(drash *g);

#ifndef DRASH_NO_MACHINE
void drash_init(drash *g);
void drash_tick(drash *g);             /* advance one jiffy (1/60 s) */
void drash_step(drash *g);             /* execute one step (tests) */
#endif

#endif
