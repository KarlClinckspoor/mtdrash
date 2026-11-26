/*
 * DRASH2 translated line by line. Each `case NNNNN:` is BASIC line NNNNN.
 * A line runs as one step, except where a delay loop or GOSUB sits in the
 * middle of it: there `g->st` numbers the resume points. Time is charged in
 * CPU cycles (timing.h) and paid off by drash_tick() before the next step
 * runs, so output after a delay appears when it did on the VIC-20.
 */
#include "drash.h"

#include <string.h>
#include "basicexpr.h"
#include "drash_data.h"
#include "timing.h"

/* statement charges: ST(k) for statement k of the current line, IFS(k, c)
 * for an IF statement (its cost depends on the outcome; returns c) */
#define ST(k) stmt(g, ln, (k), -1)
#define IFS(k, c) stmt_if(g, ln, (k), (c))
#define STN(k, n) stmt_n(g, ln, (k), (n))

#define B(x) ((bstr_t){(x).p, (x).n})
#define GOTO(ln) do { g->line = (ln); g->st = 0; return; } while (0)
#define RESUME(s) do { g->st = (s); return; } while (0)

/* ---- time ---------------------------------------------------------------- */

static void charge(drash *g, long cycles) { g->debt += cycles - cycles / T_VICE_SCALE_DIV; }
static void stmt(drash *g, int line, int k, int outcome) { charge(g, t_stmt(line, k, outcome)); }
static int stmt_if(drash *g, int line, int k, int c) { stmt(g, line, k, c ? 1 : 0); return c; }
/* n executions of the same statement (the NEXT of a delay loop) */
static void stmt_n(drash *g, int line, int k, long n) { charge(g, (n < 1 ? 1 : n) * t_stmt(line, k, -1)); }

/* ---- PRINT ---------------------------------------------------------------- */

static void out(drash *g, uint8_t c)
{
    charge(g, t_char(c));
    m_chrout(&g->m, c);
}

static void pr(drash *g, bstr_t s)
{
    for (int i = 0; i < s.n; i++)
        out(g, s.p[i]);
}

static void pr_left(drash *g, bstr_t s, int n)        /* LEFT$(s,n) */
{
    if (n < 0) n = 0;
    if (n > s.n) n = s.n;
    for (int i = 0; i < n; i++)
        out(g, s.p[i]);
}

static void pr_mid(drash *g, bstr_t s, int start, int n)  /* MID$(s,start,n) */
{
    for (int i = start - 1; i < s.n && i < start - 1 + n; i++)
        out(g, s.p[i]);
}

static void pr_num(drash *g, int v)                   /* PRINT of a number */
{
    char buf[12];
    int k = 0;
    unsigned u = (unsigned)(v < 0 ? -v : v);
    do { buf[k++] = (char)('0' + u % 10); u /= 10; } while (u);
    out(g, v < 0 ? '-' : ' ');
    while (k)
        out(g, (uint8_t)buf[--k]);
    out(g, 0x1D);                                     /* OUTSPC: cursor right on screen */
}

static void pr_cr(drash *g) { out(g, 0x0D); }

/* PRINT LEFT$(V$,row) LEFT$(H$,col): the game's cursor positioning idiom */
static void at(drash *g, int row, int col)
{
    pr_left(g, g->v_s, row);
    pr_left(g, g->h_s, col);
}

/* ---- statements ------------------------------------------------------------ */

static void poke(drash *g, int addr, int v) { m_poke(&g->m, (uint16_t)addr, (uint8_t)v); }
static int peek(drash *g, int addr) { return m_peek(&g->m, (uint16_t)addr); }

static bstr_t read_data(drash *g)
{
    const bstr *d = &drash_data_items[g->data_ptr++];
    return (bstr_t){d->p, d->n};
}

static void gosub(drash *g, int target, int ret_line, int ret_st)
{
    g->gstack[g->gsp].line = ret_line;
    g->gstack[g->gsp].st = ret_st;
    g->gsp++;
    g->line = target;
    g->st = 0;
}

static void do_return(drash *g)
{
    g->gsp--;
    g->line = g->gstack[g->gsp].line;
    g->st = g->gstack[g->gsp].st;
}

static void do_get(drash *g, int ln)
{
    g->get_calls++;
    if (g->get_hook) {
        int k = g->get_hook(g, ln);
        if (k >= 0) {
            g->c_s = k;
            return;
        }
    }
    g->c_s = m_get(&g->m);
}

static int rnd_int(drash *g, const uint8_t lit[7])    /* INT(RND(1)*lit) */
{
    bx_rnd(&g->fp);
    BX_BINOP_LIT(&g->fp, cbm_fmultt, lit);
    return bx_int(&g->fp);
}

static int div3_int(drash *g, int v)                  /* INT(v/3) */
{
    bx_ivar(&g->fp, v);
    BX_BINOP_LIT(&g->fp, cbm_fdivt, L_3);
    return bx_int(&g->fp);
}

static void run2(drash *g)                            /* RUN 2: CLR, restart */
{
    /* Clear every BASIC variable but keep the machine. The machine is cleared
     * around, not copied: with its sound log it is about 64 KB, as big as the
     * whole default stack of the WebAssembly build. */
    cbm_fp keep_fp = g->fp;
    uint32_t calls = g->get_calls;
    int (*hook)(drash *, int) = g->get_hook;
    int stop = g->stop;
    long budget = g->budget, debt = g->debt;
    char *base = (char *)g, *m0 = (char *)&g->m, *m1 = m0 + sizeof g->m;
    memset(base, 0, (size_t)(m0 - base));
    memset(m1, 0, (size_t)(base + sizeof *g - m1));
    g->debt = debt;
    g->fp = keep_fp;
    g->get_calls = calls;
    g->get_hook = hook;
    g->budget = budget;
    g->stop = stop;
    g->c_s = -1;
    g->line = 2;                                       /* lines 2-60 are DATA */
}

static void stmt_hook(drash *g, int line, int k, int outcome) { stmt(g, line, k, outcome); }

static void monster_placed(drash *g, int i)           /* 63035 */
{
    const int ln = 63035;
    if (IFS(0, g->lv < 9)) {
        ST(1);
        at(g, g->my[i], g->mx[i] + 10);
        pr(g, B(S_63035_0));
    }
}

/* ---- the program ------------------------------------------------------------ */

void drash_step(drash *g)
{
    const int ln = g->line;

    switch (ln) {
    case 0:
        ST(0); pr(g, B(S_0_0));
        ST(1); g->dd = 1;
        ST(2); poke(g, 649, 1);
        ST(3); m_sys_install(&g->m);
        GOTO(2);

    /* DATA lines: executed as no-ops on the way to line 110 */
    case 2: ST(0); GOTO(3);
    case 3: ST(0); GOTO(4);
    case 4: ST(0); GOTO(5);
    case 5: ST(0); GOTO(6);
    case 6: ST(0); GOTO(7);
    case 7: ST(0); GOTO(8);
    case 8: ST(0); GOTO(11);
    case 11: ST(0); GOTO(12);
    case 12: ST(0); GOTO(13);
    case 13: ST(0); GOTO(14);
    case 14: ST(0); GOTO(15);
    case 15: ST(0); GOTO(16);
    case 16: ST(0); GOTO(50);
    case 50: ST(0); GOTO(55);
    case 55: ST(0); GOTO(60);
    case 60: ST(0); GOTO(110);

    case 110:                                          /* DIM: arrays start at zero */
        ST(0);
        GOTO(118);
    case 118:
        ST(0); g->q_s = B(S_118_0);
        GOTO(119);
    case 119:
        ST(0); g->dx[1] = 1;
        ST(1); g->dx[3] = -1;
        ST(2); g->dy[0] = -1;
        ST(3); g->dy[2] = 1;
        ST(4); g->l = 36878;
        ST(5); g->n = g->l - 1;
        ST(6); g->c = 36865;
        ST(7); g->lv = 1;
        ST(8); g->ct = 1;
        ST(9); g->p = 3;
        GOTO(120);
    case 120:
        ST(0); g->cs = 16370;
        ST(1); g->tm = 16359;
        ST(2); g->pf = 16225;
        ST(3); g->q = 36869;
        ST(4); g->sn = 36879;
        GOTO(121);
    case 121: {
        int k = 0;
        ST(0); g->s_buf[k++] = S_121_0.p[0];
        ST(1);
        for (g->i = 0; g->i <= 9; g->i++) {
            ST(2);
            memcpy(g->s_buf + k, S_121_1.p, S_121_1.n);
            k += S_121_1.n;
            g->s_buf[k++] = 141;
            ST(3);
        }
        g->s_s = (bstr_t){g->s_buf, k};
        GOTO(122);
    }
    case 122: {
        int k = 0;
        ST(0); g->s2_buf[k++] = S_122_0.p[0];
        ST(1);
        for (g->i = 0; g->i <= 10; g->i++) {
            ST(2);
            memcpy(g->s2_buf + k, S_122_1.p, S_122_1.n);
            k += S_122_1.n;
            g->s2_buf[k++] = 141;
            ST(3);
        }
        g->s2_s = (bstr_t){g->s2_buf, k};
        GOTO(125);
    }
    case 125:
        ST(0);
        for (g->i = 0; g->i <= 12; g->i++) { ST(1); g->mt_s[g->i] = read_data(g); ST(2); }
        ST(3);
        for (g->i = 0; g->i <= 3; g->i++) { ST(4); g->f_s[g->i] = read_data(g); ST(5); }
        ST(6);
        for (g->i = 0; g->i <= 4; g->i++) { ST(7); g->mn_s[g->i] = read_data(g); ST(8); }
        GOTO(140);
    case 140:
        ST(0);
        for (g->i = 0; g->i <= 12; g->i++) {
            ST(1); g->z[0][g->i] = 1;
            ST(2); g->z[g->i][0] = 1;
            ST(3); g->z[12][g->i] = 1;
            ST(4); g->z[g->i][12] = 1;
            ST(5);
        }
        ST(6);
        for (g->i = 0; g->i <= 5; g->i++) { ST(7); g->r_s[g->i] = read_data(g); ST(8); }
        GOTO(160);
    case 160:
        ST(0); g->h_s = B(S_160_0);
        GOTO(170);
    case 170:
        ST(0); g->v_s = B(S_170_0);
        GOTO(190);
    case 190:
        ST(0); poke(g, g->pf, 5);
        ST(1); g->fl = 1;
        ST(2); g->hf = 1;
        if (IFS(3, g->dd == 1)) {
            ST(4);
            pr_left(g, g->h_s, 11);
            pr(g, B(S_190_0));
            out(g, 13);
            pr(g, g->q_s);
        }
        GOTO(200);
    case 200:
        ST(0);
        GOTO(10000);

    /* ---- monsters move (one turn) ---- */
    case 3100:
        if (IFS(0, g->ss != 0)) {
            ST(1); g->ss--;
            ST(2); GOTO(30000);
        }
        GOTO(3101);
    case 3101:
        if (g->st == 0) {
            ST(0); g->fl = g->hf;
            ST(1); g->j = 0; g->for_max = g->ct;
        }
        if (IFS(2, g->mx[g->j] == 0))
            GOTO(3200);
        GOTO(3105);
    case 3105:
        ST(0); g->mxs = g->mx[g->j];
        ST(1); g->mys = g->my[g->j];
        ST(2); g->x1 = g->mxs + 10;
        ST(3); g->y1 = g->mys;
        GOTO(3110);
    case 3110:
        ST(0); g->px = (g->x > g->mxs) - (g->x < g->mxs);
        ST(1); g->py = (g->y > g->mys) - (g->y < g->mys);
        if (IFS(2, g->px == 0 && g->py == 0))
            GOTO(3195);
        GOTO(3115);
    case 3115:
        if (IFS(0, g->px == 0))
            GOTO(3130);
        GOTO(3120);
    case 3120:
        ST(0); g->v = g->z[g->mxs + g->px][g->mys];
        if (IFS(1, g->v == 1 || g->v == 2)) {
            ST(2); g->mxs += g->px;
            ST(3); GOTO(3140);
        }
        GOTO(3125);
    case 3125:
        if (IFS(0, g->py == 0))
            GOTO(3140);
        GOTO(3130);
    case 3130:
        ST(0); g->v = g->z[g->mxs][g->mys + g->py];
        if (IFS(1, g->v == 1 || g->v == 2)) {
            ST(2); g->mys += g->py;
        }
        GOTO(3140);
    case 3140:
        if (IFS(0, g->lv > 8))
            GOTO(3200);
        GOTO(3145);
    case 3145:
        if (IFS(0, g->lv > 6))
            GOTO(3160);
        GOTO(3150);
    case 3150:
        if (IFS(0, g->z[g->mxs][g->mys] == 1)) {
            ST(1); at(g, g->y1, g->x1); pr(g, B(S_3150_0));
            ST(2); GOTO(3180);
        }
        GOTO(3160);
    case 3160:
        ST(0); at(g, g->y1, g->x1); pr(g, B(S_3160_0));
        GOTO(3180);
    case 3180:
        ST(0); at(g, g->mys, g->mxs + 10); pr(g, B(S_3180_0));
        GOTO(3190);
    case 3190:
        if (IFS(0, !(g->mxs == g->x && g->mys == g->y)))
            GOTO(3198);
        GOTO(3195);
    case 3195:
        if (g->st == 0) {
            ST(0); g->hf = g->fl;
            ST(1); poke(g, g->pf, 6);
            ST(2); gosub(g, 51000, 3195, 1);
            return;
        }
        ST(3); poke(g, g->pf, g->hf);
        GOTO(3198);
    case 3198:
        ST(0); g->mx[g->j] = g->mxs;
        ST(1); g->my[g->j] = g->mys;
        GOTO(3200);
    case 3200:                                         /* NEXT (J) : GOTO 30000 */
        ST(0);
        g->j++;
        if (g->j <= g->for_max) {
            g->line = 3101;
            g->st = 1;
            return;
        }
        ST(1);
        GOTO(30000);

    /* ---- time out, losing a life ---- */
    case 5000:
        ST(0); at(g, 11, 0); pr(g, B(S_5000_0));
        ST(1); GOTO(5020);
    case 5010:
        if (IFS(0, g->p == 1))
            GOTO(5020);
        GOTO(5011);
    case 5011:
        ST(0); g->p--;
        ST(1);
        pr_left(g, g->v_s, 12);
        pr_left(g, g->h_s, 9 + g->p);
        pr(g, B(S_5011_0));
        if (IFS(2, g->p == 2)) {
            ST(3); g->p_s = B(S_5011_1);
            ST(4); GOTO(5013);
        }
        GOTO(5012);
    case 5012:
        ST(0); g->p_s = B(S_5012_0);
        GOTO(5013);
    case 5013:
        ST(0); pr_left(g, g->v_s, 23); pr(g, B(S_5013_0)); pr(g, g->p_s);
        ST(1); GOTO(51210);
    case 5020:
        ST(0); pr_left(g, g->v_s, 23); pr(g, B(S_5020_0));
        GOTO(5030);
    case 5030:
        if (g->st == 0) {
            ST(0); poke(g, g->tm, 0);
            ST(1); STN(2, 4000); g->i = 4001;
            RESUME(1);
        }
        ST(3); poke(g, g->pf, 5);
        ST(4); pr(g, B(S_5030_0)); pr_cr(g);
        ST(5); pr(g, g->q_s);
        ST(6); run2(g);
        return;

    /* ---- winning ---- */
    case 8000:
        switch (g->st) {
        case 0:
            ST(0); g->i = 1;
            /* fall through */
        case 1:
            ST(1); poke(g, g->sn, 25);
            ST(2); poke(g, g->q, 110);
            ST(3); STN(4, 201 - g->i);                 /* FOR J=I TO 200 */
            RESUME(2);
        case 2:
            ST(5); poke(g, g->sn, 13);
            ST(6); poke(g, g->q, 192);
            ST(7); STN(8, 200);
            RESUME(3);
        default:
            ST(9);
            g->i++;
            if (g->i <= 10)
                RESUME(1);
            GOTO(8010);
        }
    case 8010:
        ST(0); poke(g, g->pf, 5);
        GOTO(8020);
    case 8020:
        switch (g->st) {
        case 0:
            ST(0); g->i = 22;
            /* fall through */
        case 1:
            ST(1); poke(g, 36866, g->i);
            ST(2); STN(3, 100);
            RESUME(2);
        default:
            ST(4);
            g->i--;
            if (g->i >= 0)
                RESUME(1);
            ST(5); poke(g, g->tm, 0);
            ST(6); pr(g, B(S_8020_0));
            GOTO(8050);
        }
    case 8050:
        ST(0); pr_left(g, g->v_s, 8); pr(g, B(S_8050_0));
        GOTO(8051);
    case 8051:
        ST(0); pr(g, B(S_8051_0));
        GOTO(8060);
    case 8060:
        switch (g->st) {
        case 0:
            ST(0); g->i = 0;
            /* fall through */
        case 1:
            ST(1); poke(g, 36866, g->i);
            ST(2); STN(3, 75);
            RESUME(2);
        case 2:
            ST(4);
            g->i++;
            if (g->i <= 22)
                RESUME(1);
            ST(5); STN(6, 9999); g->i = 10000;
            RESUME(3);
        default:
            ST(7); pr(g, B(S_8060_0)); pr_cr(g);
            GOTO(8070);
        }
    case 8070:
        ST(0); run2(g);
        return;

    /* ---- new level ---- */
    case 10000:
        g->on_stmt = stmt_hook;
        drash_make_maze(g);                            /* lines 10000-10095 */
        if (g->lv == 15)
            GOTO(11000);
        GOTO(10100);
    case 10100:
        if (IFS(0, g->lv == 1)) {
            ST(1); pr(g, B(S_10100_0)); pr_cr(g);
            ST(2);
            for (g->i = 0; g->i <= 10; g->i++) {
                ST(3); poke(g, 37909 + 22 * g->i, 2);
                ST(4); poke(g, 4117 + 22 * g->i, 160);
                ST(5);
            }
        }
        GOTO(10101);
    case 10101:
        if (IFS(0, g->lv == 1)) {
            ST(1);
            pr_left(g, g->v_s, 12);
            pr(g, B(S_10101_0));
            pr_mid(g, g->v_s, 2, 9);
            pr(g, B(S_10101_1));
        }
        GOTO(10102);
    case 10102:
        if (IFS(0, g->lv == 7)) {
            ST(1);
            for (g->i = 0; g->i <= 10; g->i++) {
                ST(2); poke(g, 37909 + 22 * g->i, 0);
                ST(3); poke(g, 37899 + 22 * g->i, 0);
                ST(4);
            }
            ST(5); pr(g, g->s2_s); pr_cr(g);
        }
        GOTO(10103);
    case 10103:
        if (IFS(0, g->lv > 6)) {
            ST(1); pr(g, g->s2_s);
            ST(2); GOTO(10110);
        }
        GOTO(10104);
    case 10104:
        ST(0); pr(g, g->s2_s); pr(g, B(S_10104_0));
        ST(1);
        for (g->i = 1; g->i <= 11; g->i++) {
            ST(2); pr(g, B(S_10104_1)); pr_cr(g);
            ST(3);
        }
        GOTO(10110);
    case 10110:
        ST(0); at(g, 2, 12); pr(g, B(S_10110_0));
        GOTO(10120);
    case 10120:
        if (IFS(0, g->lv > 4)) {
            ST(1);
            at(g, 2, 20); pr(g, B(S_10120_0));
            at(g, 10, 12); pr(g, B(S_10120_1));
            ST(2); g->z[2][10] = 3;
            ST(3); g->z[10][2] = 3;
        }
        GOTO(10130);
    case 10130:
        ST(0); g->ss = 0;
        ST(1); g->si = 3;
        ST(2); g->dd = -1;
        if (IFS(3, g->lv > 4)) {
            ST(4); g->dd = 0;
            if (IFS(5, g->lv > 12)) {
                ST(6); g->dd = 1;
            }
        }
        GOTO(10135);
    case 10135:
        ST(0);                                         /* GOSUB 63000 */
        g->monster_placed = monster_placed;
        g->on_stmt = stmt_hook;
        drash_place_monsters(g);
        g->i = g->ct + 1;
        GOTO(10140);
    case 10140:
        if (g->st == 0) {
            ST(0); poke(g, g->tm, 101);
            ST(1); g->x = 10;
            ST(2); g->y = 10;
            ST(3); g->f = 0;
            ST(4); g->z[g->x][g->y] = 2;
            ST(5); g->z[2][2] = 4;
            ST(6); poke(g, 198, 0);
            ST(7); gosub(g, 10170, 10140, 1);
            return;
        }
        if (IFS(8, g->lv > 10))
            GOTO(20000);
        GOTO(10150);
    case 10150:
        ST(0);
        GOTO(40003);

    /* ---- status panel (subroutine) ---- */
    case 10170:
        if (g->st == 0) {
            ST(0); STN(1, 901); g->i = 901;
            RESUME(1);
        }
        ST(2); pr_left(g, g->v_s, 23); pr(g, B(S_10170_0));
        ST(3); m_sys_clear(&g->m);
        GOTO(10175);
    case 10175:
        if (g->st == 0) {
            ST(0); pr_left(g, g->v_s, 14); pr(g, B(S_10175_0)); pr_cr(g);
            ST(1); g->i = 0;
        }
        if (IFS(2, div3_int(g, g->lv - 1) == g->i)) {
            ST(3); pr(g, B(S_10175_1));
            ST(4); GOTO(10177);
        }
        GOTO(10176);
    case 10176:
        ST(0); pr(g, B(S_10176_0));
        GOTO(10177);
    case 10177:
        ST(0);
        pr_left(g, g->v_s, 16 + g->i);
        pr(g, B(S_10177_0));
        pr(g, g->r_s[g->i]);
        pr_cr(g);
        ST(1);
        g->i++;                                        /* NEXT I */
        if (g->i <= 5) {
            g->line = 10175;
            g->st = 1;
            return;
        }
        GOTO(10180);
    case 10180:
        ST(0); pr_left(g, g->v_s, 23); pr(g, B(S_10180_0)); pr_num(g, g->lv);
        ST(1); do_return(g);
        return;

    /* ---- level 15 ---- */
    case 11000:
        ST(0);
        for (g->i = 2; g->i <= 10; g->i++) {
            ST(1);
            for (g->j = 2; g->j <= 10; g->j += 2) {
                ST(2); g->z[g->i][g->j] = 1;
                ST(3);
            }
            ST(4);
        }
        GOTO(11010);
    case 11010:
        ST(0); g->z[2][5] = 1;
        ST(1); g->z[2][9] = 1;
        ST(2); g->z[10][3] = 1;
        ST(3); g->z[10][7] = 1;
        GOTO(11020);
    case 11020:
        ST(0); g->dd = -1;
        ST(1); g->si = 0;
        ST(2); g->lv = 15;
        ST(3); pr(g, g->s2_s); at(g, 2, 12); pr(g, B(S_11020_0));
        ST(4); GOTO(10135);

    /* ---- draw the 3D view ---- */
    case 20000:
        ST(0); poke(g, g->pf, g->fl);
        if (IFS(1, g->z[g->x][g->y] == 4 && g->dd < 0))
            GOTO(20090);
        GOTO(20001);
    case 20001:
        if (IFS(0, g->lv == 13)) {
            ST(1); pr_left(g, g->v_s, 11); pr(g, B(S_20001_0));
        }
        GOTO(20002);
    case 20002:
        ST(0); g->dxs = g->dx[g->f];
        ST(1); g->dys = g->dy[g->f];
        if (IFS(2, g->lv < 12)) {
            ST(3); pr_left(g, g->v_s, 11); pr(g, B(S_20002_0)); pr(g, g->f_s[g->f]);
        }
        GOTO(20003);
    case 20003:
        ST(0); pr(g, g->s_s);
        GOTO(20004);
    case 20004:
        ST(0); g->di = 0;
        GOTO(20005);
    case 20005:
        ST(0); g->a = g->x + g->di * g->dxs;
        ST(1); g->b = g->y + g->di * g->dys;
        GOTO(20006);
    case 20006:
        ST(0); g->s = g->z[g->a][g->b];
        if (IFS(1, g->s == 1)) {
            ST(2); g->z[g->a][g->b] = 2;
            ST(3); at(g, g->b, g->a + 10); pr(g, B(S_20006_0));
        }
        GOTO(20007);
    case 20007:
        if (g->st == 0) {
            if (IFS(0, g->s == 0)) {
                ST(1); gosub(g, 50010, 20007, 1);
                return;
            }
            GOTO(20010);
        }
        ST(2); GOTO(3100);
    case 20010:
        if (IFS(0, g->f == 0 || g->f == 2))
            GOTO(20050);
        GOTO(20020);
    case 20020:
        ST(0); g->b = g->y - g->dxs;
        ST(1); g->s = g->z[g->a][g->b];
        ST(2); g->lr = 0;
        ST(3); gosub(g, 50000, 20030, 0);
        return;
    case 20030:
        ST(0); g->b = g->y + g->dxs;
        ST(1); g->s = g->z[g->a][g->b];
        ST(2); g->lr = 1;
        ST(3); gosub(g, 50000, 20040, 0);
        return;
    case 20040:
        ST(0); GOTO(20070);
    case 20050:
        ST(0); g->a = g->x + g->dys;
        ST(1); g->b = g->y + g->di * g->dys;
        ST(2); g->s = g->z[g->a][g->b];
        ST(3); g->lr = 0;
        ST(4); gosub(g, 50000, 20060, 0);
        return;
    case 20060:
        ST(0); g->a = g->x - g->dys;
        ST(1); g->s = g->z[g->a][g->b];
        ST(2); g->lr = 1;
        ST(3); gosub(g, 50000, 20070, 0);
        return;
    case 20070:                                        /* NEXT (DI) : GOTO 3100 */
        ST(0);
        g->di++;
        if (g->di <= 2)
            GOTO(20005);
        ST(1); GOTO(3100);

    /* ---- next level ---- */
    case 20090:
        if (IFS(0, g->lv == 15))
            GOTO(8000);
        GOTO(20100);
    case 20100:
        ST(0); g->lv++;
        ST(1); g->ct = (g->lv + 1) / 2;
        ST(2); g->fl = g->lv - 4 * ((g->lv - 1) / 4);
        ST(3); g->hf = g->fl;
        GOTO(20101);
    case 20101:
        ST(0); poke(g, g->tm, 0);
        ST(1); pr(g, g->s_s); pr(g, B(S_20101_0)); pr_num(g, g->lv); pr(g, B(S_20101_1));
        ST(2); poke(g, g->pf, g->fl);
        ST(3); GOTO(10000);

    /* ---- input ---- */
    case 30000:
        ST(0); do_get(g, 30000);
        ST(1); g->t = peek(g, g->tm);
        if (IFS(2, g->t == 0))
            GOTO(5000);
        GOTO(30005);
    case 30005:
        if (IFS(0, g->c_s != 13))
            GOTO(30020);
        GOTO(30010);
    case 30010:
        if (g->st == 0) {
            if (IFS(0, g->sw == 1)) {
                ST(1); gosub(g, 30070, 30010, 1);
                return;
            }
            GOTO(30015);
        }
        ST(2); GOTO(20000);
    case 30015:
        if (g->st == 0) {
            ST(0); g->px = g->x;
            ST(1); g->x += g->dx[g->f];
            ST(2); g->py = g->y;
            ST(3); g->y += g->dy[g->f];
            ST(4); gosub(g, 30070, 30015, 1);
            return;
        }
        ST(5); GOTO(40000);
    case 30020:
        if (IFS(0, g->c_s == 0x1D)) {
            ST(1); g->f = (g->f + 1) * (g->f != 3);
            ST(2); GOTO(20000);
        }
        GOTO(30030);
    case 30030:
        if (IFS(0, g->c_s == 0x11)) {
            ST(1); g->f = (g->f - 1) * (g->f != 0) + 3 * (g->f == 0);
            ST(2); GOTO(20000);
        }
        GOTO(30035);
    case 30035:
        if (IFS(0, g->c_s == 'X')) {
            ST(1); g->f = (g->f + 2) * (g->f < 2) + (g->f - 2) * (g->f > 1);
            ST(2); GOTO(20000);
        }
        GOTO(30039);
    case 30039:
        if (IFS(0, g->si == 0 && (g->c_s == 'B' || g->c_s == 'T' || g->c_s == 'S')))
            GOTO(20000);
        GOTO(30040);
    case 30040:
        if (IFS(0, g->c_s == 'B' && g->x % 2 == 0 && g->y % 2 == 0 &&
                   g->a > 1 && g->a < 11 && g->b > 1 && g->b < 11)) {
            ST(1); g->z[g->a][g->b] = 1;
            ST(2); g->si--;
            ST(3); g->w = 1;
        }
        GOTO(30041);
    case 30041:
        if (g->st == 0) {
            if (IFS(0, g->w == 1)) {
                ST(1); g->w = 0;
                ST(2); gosub(g, 30090, 30041, 1);
                return;
            }
            GOTO(30045);
        }
        ST(3); GOTO(20000);
    case 30045:
        if (IFS(0, g->c_s == 'B')) {
            ST(1); g->si--;
            ST(2); GOTO(20000);
        }
        GOTO(30050);
    case 30050:
        if (IFS(0, g->c_s == 'T')) {
            ST(1); g->px = g->x;
            ST(2); g->x = rnd_int(g, L_3) * 2 + 4;
            ST(3); g->py = g->y;
            ST(4); g->y = rnd_int(g, L_5) * 2 + 2;
            ST(5); g->z[g->x][g->y] = 2;
            ST(6); g->si--;
            ST(7); GOTO(40000);
        }
        GOTO(30060);
    case 30060:
        if (IFS(0, g->c_s == 'S')) {
            ST(1); g->ss = 3;
            ST(2); g->si--;
            if (IFS(3, g->fl != 7)) {
                ST(4); g->hf = g->fl;
            }
        }
        GOTO(30061);
    case 30061:
        if (IFS(0, g->c_s == 'S')) {
            ST(1); g->fl = 7;
            ST(2); poke(g, g->pf, 7);
        }
        GOTO(30069);
    case 30069:
        ST(0); GOTO(30000);

    /* ---- sound effects (subroutines) ---- */
    case 30070:
        ST(0); poke(g, g->l, 8);
        ST(1); poke(g, g->n, 200);
        ST(2); GOTO(30100);
    case 30090:
        switch (g->st) {
        case 0:
            ST(0); poke(g, g->n, 180);
            ST(1); g->t = 8;
            /* fall through */
        case 1:
            ST(2); poke(g, g->c, 27);
            ST(3); STN(4, 9);
            RESUME(2);
        case 2:
            ST(5); poke(g, g->c, 25);
            ST(6); STN(7, 9);
            RESUME(3);
        default:
            ST(8); poke(g, g->l, g->t);
            ST(9);
            g->t--;
            if (g->t >= 0)
                RESUME(1);
            GOTO(30100);
        }
    case 30100:
        ST(0); poke(g, g->n, 0);
        ST(1); poke(g, g->l, 4);
        ST(2); do_return(g);
        return;

    /* ---- move the player marker on the map ---- */
    case 40000:
        if (IFS(0, g->lv > 10))
            GOTO(40004);
        GOTO(40001);
    case 40001:
        if (IFS(0, g->z[g->lx][g->ly] == 4)) {
            ST(1); g->b_s = B(S_40001_0);
        }
        GOTO(40002);
    case 40002:
        ST(0); at(g, g->ly, g->lx + 10); pr(g, g->b_s);
        GOTO(40003);
    case 40003:
        ST(0); at(g, g->y, g->x + 10); pr(g, B(S_40003_0));
        ST(1); g->lx = g->x;
        ST(2); g->ly = g->y;
        GOTO(40004);
    case 40004:
        if (IFS(0, g->z[g->x][g->y] == 3)) {
            ST(1); g->dd--;
            ST(2); g->z[g->x][g->y] = 2;
            if (IFS(3, g->lv > 10)) {
                ST(4); at(g, g->y, g->x + 10); pr(g, B(S_40004_0));
            }
        }
        GOTO(40006);
    case 40006:
        ST(0); g->b_s = B(S_40006_0);
        ST(1); GOTO(20000);

    /* ---- 3D view pieces (subroutines) ---- */
    case 50000:
        if (IFS(0, g->s == 1)) {
            ST(1); at(g, g->b, g->a + 10); pr(g, B(S_50000_0));
            ST(2); g->z[g->a][g->b] = 2;
        }
        GOTO(50004);
    case 50004:
        if (IFS(0, g->s > 1)) {
            ST(1); g->s = 1;
        }
        GOTO(50006);
    case 50006:
        ST(0); g->h = 1 + g->di + g->lr * 3 + g->s * 6;
        ST(1); g->sw = 0;
        GOTO(50008);
    case 50008: {
        static const int target[12] = {50100, 50110, 50120, 50130, 50140, 50150,
                                       50160, 50170, 50180, 50190, 50200, 50210};
        ST(0);
        if (g->h >= 1 && g->h <= 12)
            GOTO(target[g->h - 1]);
        GOTO(50010);
    }
    case 50010:
        ST(0);
        if (g->di == 1) GOTO(50220);
        if (g->di == 2) GOTO(50230);
        GOTO(50100);                                   /* ON 0 GOTO falls through */
    case 50100: ST(0); pr(g, B(S_50100_0)); ST(1); do_return(g); return;
    case 50110: ST(0); pr(g, B(S_50110_0)); ST(1); do_return(g); return;
    case 50120: ST(0); pr(g, B(S_50120_0)); ST(1); do_return(g); return;
    case 50130: ST(0); pr(g, B(S_50130_0)); ST(1); do_return(g); return;
    case 50140: ST(0); pr(g, B(S_50140_0)); ST(1); do_return(g); return;
    case 50150: ST(0); pr(g, B(S_50150_0)); ST(1); do_return(g); return;
    case 50160: ST(0); pr(g, B(S_50160_0)); ST(1); do_return(g); return;
    case 50170: ST(0); pr(g, B(S_50170_0)); ST(1); do_return(g); return;
    case 50180: ST(0); pr(g, B(S_50180_0)); ST(1); do_return(g); return;
    case 50190: ST(0); pr(g, B(S_50190_0)); ST(1); do_return(g); return;
    case 50200: ST(0); pr(g, B(S_50200_0)); ST(1); do_return(g); return;
    case 50210: ST(0); pr(g, B(S_50210_0)); ST(1); do_return(g); return;
    case 50220:
        ST(0); pr(g, B(S_50220_0));
        GOTO(50221);
    case 50221:
        ST(0); pr(g, B(S_50221_0));
        ST(1); g->sw = 1;
        ST(2); do_return(g);
        return;
    case 50230:
        ST(0); pr(g, B(S_50230_0));
        ST(1); do_return(g);
        return;

    /* ---- combat (subroutine) ---- */
    case 51000:
        ST(0); g->xp = 2;
        ST(1); g->xm = 18;
        ST(2); g->pp = 1;
        ST(3); g->mp = 0;
        ST(4); g->ht = peek(g, g->tm);
        GOTO(51001);
    case 51001:
        ST(0);
        bx_rnd(&g->fp);
        BX_BINOP_IVAR(&g->fp, cbm_fmultt, g->ct);
        BX_BINOP_LIT(&g->fp, cbm_faddt, L_2);
        g->mt = bx_int(&g->fp) * 2 - 1;
        if (IFS(1, g->mt > 11))
            GOTO(51001);
        GOTO(51003);
    case 51003:
        ST(0); g->mm = (g->mt - 3) / 2;
        ST(1); pr_left(g, g->v_s, 23); pr(g, B(S_51003_0));
        GOTO(51004);
    case 51004:
        ST(0);
        pr_left(g, g->v_s, 23);
        pr_left(g, g->h_s, (21 - g->mn_s[g->mm].n) / 2);
        pr(g, B(S_51004_0));
        pr(g, g->mn_s[g->mm]);
        GOTO(51010);
    case 51010:
        ST(0); g->d = g->xm - g->xp - 6;
        if (IFS(1, g->pp == 2)) {
            ST(2); g->d--;
        }
        GOTO(51020);
    case 51020:
        if (IFS(0, g->d < 0 && g->mp == 1))
            GOTO(5010);
        GOTO(51030);
    case 51030:
        if (IFS(0, g->d == 3 && g->pp == 2))
            GOTO(51200);
        GOTO(51040);
    case 51040: {
        ST(0); g->mp = 0;
        bx_rnd(&g->fp);
        BX_BINOP_LIT(&g->fp, cbm_fmultt, L_9);
        int c = bx_gt_ivar(&g->fp, g->d);
        if (IFS(1, c)) {
            ST(2); g->mp = 1;
        }
        GOTO(51050);
    }
    case 51050:
        ST(0); do_get(g, 51050);
        ST(1); poke(g, g->tm, g->ht);
        GOTO(51060);
    case 51060:
        if (IFS(0, g->c_s == 0x1D)) {
            ST(1); g->pp = 1;
            if (IFS(2, g->xp < 13)) {
                ST(3); g->xp++;
            }
        }
        GOTO(51070);
    case 51070:
        if (IFS(0, g->c_s == 0x11)) {
            ST(1); g->pp = 1;
            if (IFS(2, g->xp > 2)) {
                ST(3); g->xp--;
            }
        }
        GOTO(51080);
    case 51080:
        if (IFS(0, g->c_s == 'C')) { ST(1); g->pp = 2; }
        GOTO(51090);
    case 51090:
        if (IFS(0, g->c_s == 'X')) { ST(1); g->pp = 1; }
        GOTO(51100);
    case 51100:
        if (IFS(0, g->c_s == 'Z')) { ST(1); g->pp = 0; }
        GOTO(51110);
    case 51110:
        ST(0); g->xm--;
        if (IFS(1, g->d < 2 && g->pp == 0 && g->xm < 18)) {
            ST(2); g->xm += 2;
        }
        GOTO(51120);
    case 51120:
        if (IFS(0, g->d > 1 && g->d < 4 && g->pp == 1 && g->xm < 18)) {
            ST(1); g->xm += 2;
        }
        GOTO(51130);
    case 51130:
        if (IFS(0, g->d == 4 && g->pp == 2 && g->xm < 18)) {
            ST(1); g->xm += 2;
        }
        GOTO(51150);
    case 51150:
        ST(0); m_sys_clear(&g->m);
        ST(1);
        at(g, 16, g->xp);
        pr(g, g->mt_s[g->pp]);
        at(g, 15, g->xm);
        pr(g, g->mt_s[g->mt + g->mp]);
        GOTO(51175);
    case 51175:
        g->zz = 900 - g->ct * 150;
        ST(0); STN(1, g->zz);
        g->zz = (g->zz < 1 ? 1 : g->zz) + 1;
        GOTO(51180);
    case 51180:
        ST(0); GOTO(51010);
    case 51200:
        ST(0); m_sys_clear(&g->m);
        ST(1); pr_left(g, g->v_s, 23); pr(g, B(S_51200_0));
        GOTO(51210);
    case 51210:
        if (g->st == 0) {
            ST(0); g->mxs = 0;
            ST(1); gosub(g, 10170, 51210, 1);
            return;
        }
        if (IFS(2, g->lv < 11)) {
            ST(3); at(g, g->y, g->x + 10); pr(g, B(S_51210_0));
        }
        GOTO(51220);
    case 51220:
        ST(0); do_return(g);
        return;

    default:
        g->halted = 1;                                 /* undefined line */
        return;
    }
}

/* ---- scheduler -------------------------------------------------------------- */

void drash_init(drash *g)
{
    memset(g, 0, sizeof *g);
    m_init(&g->m);
    cbm_fp_init(&g->fp);
    g->c_s = -1;
    g->line = 0;
}

void drash_tick(drash *g)
{
    long irq = g->m.key_down ? T_IRQ_KEY : T_IRQ_IDLE;
    m_irq(&g->m);
    g->budget += (long)g->m.jiffy_cycles - irq;
    /* optional "responsive combat": a key press ends the delay loop of line
     * 51175 early, so the next GET sees it (the PC port reads keys every frame) */
    if (g->m.opt_fast_combat && g->line == 51180 && g->m.ndx > 0)
        g->debt = 0;
    while (g->budget > 0 && !g->halted && !g->stop) {
        if (g->debt > 0) {
            long take = g->debt < g->budget ? g->debt : g->budget;
            g->debt -= take;
            g->budget -= take;
            g->m.cycle += (uint64_t)take;
            continue;
        }
        drash_step(g);
    }
    g->m.cycle += (uint64_t)irq;
}
