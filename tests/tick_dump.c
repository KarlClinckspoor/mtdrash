/* Run the timed core for N jiffies with no input; print screen and colour
 * as hex, then the BASIC line and level. Used to check the WASM build. */
#include <stdio.h>
#include <stdlib.h>
#include "../src/core/drash.h"

int main(int argc, char **argv)
{
    static drash g;
    int n = argc > 1 ? atoi(argv[1]) : 600;
    drash_init(&g);
    for (int i = 0; i < n; i++)
        drash_tick(&g);
    for (int i = 0; i < 506; i++)
        printf("%02x", screen_chars(&g.m.scr)[i]);
    printf(" ");
    for (int i = 0; i < 506; i++)
        printf("%02x", screen_colours(&g.m.scr)[i]);
    printf(" %d %d\n", g.line, g.lv);
    return 0;
}
