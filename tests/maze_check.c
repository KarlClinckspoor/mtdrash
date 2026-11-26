/* Generate a level from a given RND seed and print it as JSON:
 *   maze_check SEEDHEX10 LV S
 * Output: {"Z": [[...13] x13], "MX": [...], "MY": [...], "seed_after": "..."} */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/core/drash.h"

int main(int argc, char **argv)
{
    drash g;
    memset(&g, 0, sizeof g);
    cbm_fp_init(&g.fp);
    drash_init_tables(&g);
    if (argc > 1) {
        for (int i = 0; i < 5; i++) {
            unsigned b;
            sscanf(argv[1] + 2 * i, "%2x", &b);
            g.fp.zp[ZP_RNDX + i] = (uint8_t)b;
        }
    }
    if (argc > 2) {
        g.lv = atoi(argv[2]);
        g.ct = (g.lv + 1) / 2;
    }
    if (argc > 3)
        g.s = atoi(argv[3]);

    drash_make_maze(&g);
    drash_place_monsters(&g);

    printf("{\"Z\": [");
    for (int x = 0; x < 13; x++) {
        printf("%s[", x ? ", " : "");
        for (int y = 0; y < 13; y++)
            printf("%s%d", y ? ", " : "", g.z[x][y]);
        printf("]");
    }
    printf("], \"MX\": [");
    for (int i = 0; i <= g.ct; i++)
        printf("%s%d", i ? ", " : "", g.mx[i]);
    printf("], \"MY\": [");
    for (int i = 0; i <= g.ct; i++)
        printf("%s%d", i ? ", " : "", g.my[i]);
    printf("], \"seed_after\": \"");
    for (int i = 0; i < 5; i++)
        printf("%02x", g.fp.zp[ZP_RNDX + i]);
    printf("\"}\n");
    return 0;
}
