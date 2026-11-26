/*
 * Level generation: DRASH2 lines 10000-10095 (maze) and 63000-63040
 * (monster start positions). Comments give the BASIC line each block
 * comes from. Display side effects (PRINTs) are left to the caller.
 */
#include "drash.h"
#include "basicexpr.h"

/* 10070: F=INT(RND(1)*4) */
static int rnd_times(cbm_fp *f, const uint8_t lit[7])
{
    bx_rnd(f);
    BX_BINOP_LIT(f, cbm_fmultt, lit);
    return bx_int(f);
}

void drash_make_maze(drash *g)
{
    int i, j;

    /* 10000 */
    for (i = 1; i <= 11; i++)
        for (j = 1; j <= 11; j++)
            g->z[i][j] = 0;
    /* IF LV=15 THEN 11000: the fixed last level is built elsewhere */

    /* 10010 */
    g->px = 4;
    g->py = 6;
    g->z[g->px][g->py] = 1;

l10020:
    if (g->z[g->px - 2][g->py] + g->z[g->px + 2][g->py] +
        g->z[g->px][g->py - 2] + g->z[g->px][g->py + 2] < 4)
        goto l10070;
l10030:
    if (g->s == 1) {
        g->px = 0;
        g->py = 2;
        g->s = 0;
    }
l10040:
    g->px += 2;
    if (g->px > 10) {
        g->px = 2;
        g->py += 2;
        if (g->py > 10)
            return;                          /* GOTO 10100 */
    }
    /* 10050 */
    if (g->z[g->px][g->py] != 1)
        goto l10040;
    /* 10060 */
    goto l10020;

l10070:
    g->f = rnd_times(&g->fp, L_4);
    if (g->z[g->px + 2 * g->dx[g->f]][g->py + 2 * g->dy[g->f]] == 1)
        goto l10070;
    /* 10080 */
    g->z[g->px + g->dx[g->f]][g->py + g->dy[g->f]] = 1;
    g->px += 2 * g->dx[g->f];
    g->py += 2 * g->dy[g->f];
    g->z[g->px][g->py] = 1;
    g->s = 1;
    /* 10090: IF RND(1)>.8 THEN 10030 */
    bx_rnd(&g->fp);
    if (bx_gt_lit(&g->fp, L_POINT8))
        goto l10030;
    /* 10095 */
    goto l10020;
}

void drash_place_monsters(drash *g)
{
    /* 63000 FOR I=0 TO CT */
    for (int i = 0; i <= g->ct; i++) {
        /* 63010 */
        g->mx[i] = rnd_times(&g->fp, L_4) * 2 + 2;
        g->my[i] = rnd_times(&g->fp, L_4) * 2 + 2;
        if (g->mx[i] == 2 && g->my[i] == 2)
            g->mx[i] = 4;
        /* 63035: IF LV<9 THEN PRINT ... (display) */
    }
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
