/* C-core counterpart of harness/run_script.py: same script, same dump format.
 *   run_script SCRIPT.txt  > OUT.json
 * SCRIPT.txt: first line the dump_at list, second line the keys (space
 * separated integers, -1 = no key). Time is ignored: the game runs step by
 * step, so the countdown timer never expires. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/core/drash.h"

static int *keys, nkeys, *dumps, ndumps, done, timed;
static drash G;

static void dump_state(drash *g, int n, int first)
{
    const screen_t *s = &g->m.scr;
    printf("%s{\"get\": %d, \"line\": %d, \"t\": %.6f, \"screen\": \"", first ? "" : ", ", n, g->line,
           (double)g->m.cycle / NTSC_CPU_HZ);
    for (int i = 0; i < 506; i++) printf("%02x", screen_peek((screen_t *)s, (uint16_t)(0x1000 + i)));
    printf("\", \"color\": \"");
    for (int i = 0; i < 506; i++) printf("%02x", screen_peek((screen_t *)s, (uint16_t)(0x9400 + i)) & 15);
    printf("\", \"rnd\": \"");
    for (int i = 0; i < 5; i++) printf("%02x", g->fp.zp[ZP_RNDX + i]);
    printf("\", \"vars\": {\"X\": %d, \"Y\": %d, \"F\": %d, \"LV\": %d, \"P\": %d, \"SI\": %d, "
           "\"DD\": %d, \"SS\": %d, \"CT\": %d, \"XP\": %d, \"XM\": %d, \"PP\": %d, \"MP\": %d}",
           g->x, g->y, g->f, g->lv, g->p, g->si, g->dd, g->ss, g->ct, g->xp, g->xm, g->pp, g->mp);
    printf(", \"MX\": [");
    for (int i = 0; i < 20; i++) printf("%s%d", i ? ", " : "", g->mx[i]);
    printf("], \"MY\": [");
    for (int i = 0; i < 20; i++) printf("%s%d", i ? ", " : "", g->my[i]);
    printf("], \"Z\": [");
    for (int x = 0; x < 13; x++) {
        printf("%s[", x ? ", " : "");
        for (int y = 0; y < 13; y++) printf("%s%d", y ? ", " : "", g->z[x][y]);
        printf("]");
    }
    printf("]}");
}

static int ndumped;

static int hook(drash *g, int line)
{
    (void)line;
    int n = (int)g->get_calls - 1;           /* index of this GET */
    for (int i = 0; i < ndumps; i++)
        if (dumps[i] == n)
            dump_state(g, n, ndumped++ == 0);
    if (n >= nkeys) {
        dump_state(g, n, ndumped++ == 0);
        done = 1;
        return -1;
    }
    if (timed && g->m.tm && g->m.tm < 60)
        g->m.tm = 0x65;                      /* like run_script.py --hold-timer */
    if (keys[n] < 0) {
        g->m.ndx = 0;
        return -2;                           /* "" */
    }
    return keys[n];
}

static int *read_ints(char *line, int *count)
{
    int cap = 64, n = 0, *v = malloc(cap * sizeof *v);
    for (char *t = strtok(line, " \t\r\n"); t; t = strtok(NULL, " \t\r\n")) {
        if (n == cap) v = realloc(v, (cap *= 2) * sizeof *v);
        v[n++] = atoi(t);
    }
    *count = n;
    return v;
}

int main(int argc, char **argv)
{
    static char l1[1 << 16], l2[1 << 20];
    FILE *f = fopen(argv[1], "r");
    if (!f || !fgets(l1, sizeof l1, f) || !fgets(l2, sizeof l2, f)) {
        fprintf(stderr, "bad script\n");
        return 1;
    }
    fclose(f);
    dumps = read_ints(l1, &ndumps);
    keys = read_ints(l2, &nkeys);
    drash_init(&G);
    G.get_hook = hook;
    printf("[");
    long steps = 0;
    timed = argc > 2 && !strcmp(argv[2], "--timed");
    if (timed) {
        while (!done && !G.halted && steps < 100000000) {
            drash_tick(&G);
            steps++;
        }
    } else {
        while (!done && !G.halted && steps < 50000000) {
            drash_step(&G);
            G.debt = 0;
            steps++;
        }
    }
    printf("]\n");
    if (G.halted) fprintf(stderr, "halted at line %d\n", G.line);
    return 0;
}
