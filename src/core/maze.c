/*
 * Level generation: DRASH2 lines 10000-10095 (maze) and 63000-63040
 * (monster start positions). Comments give the BASIC line each block
 * comes from. ST/IFS report each executed statement to g->on_stmt (the
 * timing model); display side effects are left to g->monster_placed.
 */
#include "drash.h"
#include "basicexpr.h"

#define ST(ln, k) do { if (g->on_stmt) g->on_stmt(g, (ln), (k), -1); } while (0)

static int ifs(drash *g, int ln, int k, int c)
{
    if (g->on_stmt)
        g->on_stmt(g, ln, k, c ? 1 : 0);
    return c;
}
#define IFS(ln, k, c) ifs(g, (ln), (k), (c))

/* INT(RND(1)*lit) */
static int rnd_times(cbm_fp *f, const uint8_t lit[7])
{
    bx_rnd(f);
    BX_BINOP_LIT(f, cbm_fmultt, lit);
    return bx_int(f);
}

void drash_make_maze(drash *g)
{
    int i, j;

    /* 10000 FOR I=1 TO 11: FOR J=1 TO 11: Z%(I,J)=0: NEXT: NEXT: IF LV=15 THEN 11000 */
    ST(10000, 0);
    for (i = 1; i <= 11; i++) {
        ST(10000, 1);
        for (j = 1; j <= 11; j++) {
            ST(10000, 2);
            g->z[i][j] = 0;
            ST(10000, 3);
        }
        ST(10000, 4);
    }
    if (IFS(10000, 5, g->lv == 15))
        return;                                  /* the caller goes to 11000 */

    /* 10010 */
    ST(10010, 0); g->px = 4;
    ST(10010, 1); g->py = 6;
    ST(10010, 2); g->z[g->px][g->py] = 1;

l10020:
    if (IFS(10020, 0, g->z[g->px - 2][g->py] + g->z[g->px + 2][g->py] +
                      g->z[g->px][g->py - 2] + g->z[g->px][g->py + 2] < 4))
        goto l10070;
l10030:
    if (IFS(10030, 0, g->s == 1)) {
        ST(10030, 1); g->px = 0;
        ST(10030, 2); g->py = 2;
        ST(10030, 3); g->s = 0;
    }
l10040:
    ST(10040, 0); g->px += 2;
    if (IFS(10040, 1, g->px > 10)) {
        ST(10040, 2); g->px = 2;
        ST(10040, 3); g->py += 2;
        if (IFS(10040, 4, g->py > 10))
            return;                              /* GOTO 10100 */
    }
    /* 10050 */
    if (IFS(10050, 0, g->z[g->px][g->py] != 1))
        goto l10040;
    /* 10060 */
    ST(10060, 0);
    goto l10020;

l10070:
    ST(10070, 0);
    g->f = rnd_times(&g->fp, L_4);
    if (IFS(10070, 1, g->z[g->px + 2 * g->dx[g->f]][g->py + 2 * g->dy[g->f]] == 1))
        goto l10070;
    /* 10080 */
    ST(10080, 0); g->z[g->px + g->dx[g->f]][g->py + g->dy[g->f]] = 1;
    ST(10080, 1); g->px += 2 * g->dx[g->f];
    ST(10080, 2); g->py += 2 * g->dy[g->f];
    ST(10080, 3); g->z[g->px][g->py] = 1;
    ST(10080, 4); g->s = 1;
    /* 10090: IF RND(1)>.8 THEN 10030 */
    bx_rnd(&g->fp);
    if (IFS(10090, 0, bx_gt_lit(&g->fp, L_POINT8)))
        goto l10030;
    /* 10095 */
    ST(10095, 0);
    goto l10020;
}

void drash_place_monsters(drash *g)
{
    /* 63000 FOR I=0 TO CT */
    ST(63000, 0);
    for (int i = 0; i <= g->ct; i++) {
        /* 63010 */
        ST(63010, 0); g->mx[i] = rnd_times(&g->fp, L_4) * 2 + 2;
        ST(63010, 1); g->my[i] = rnd_times(&g->fp, L_4) * 2 + 2;
        if (IFS(63010, 2, g->mx[i] == 2 && g->my[i] == 2)) {
            ST(63010, 3); g->mx[i] = 4;
        }
        /* 63035: IF LV<9 THEN PRINT ... (display) */
        if (g->monster_placed)
            g->monster_placed(g, i);
        ST(63040, 0);                            /* NEXT */
    }
    ST(63040, 1);                                /* RETURN */
}

void drash_init_tables(drash *g)
{
    int i;
    /* 119 */
    g->dx[0] = 0; g->dx[1] = 1; g->dx[2] = 0; g->dx[3] = -1;
    g->dy[0] = -1; g->dy[1] = 0; g->dy[2] = 1; g->dy[3] = 0;
    g->lv = 1;
    g->ct = 1;
    /* 140: the border of Z% is open ground */
    for (i = 0; i <= 12; i++) {
        g->z[0][i] = 1;
        g->z[i][0] = 1;
        g->z[12][i] = 1;
        g->z[i][12] = 1;
    }
}
