/* C keyboard scan for a held-key pattern: key_check PATTERN DRAIN
 * PATTERN: string of 0/1 per jiffy (key up/down); DRAIN: GET every N jiffies (0 = never).
 * Prints per jiffy: "ndx got" (got = key read by the GET that jiffy, or -1). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/core/machine.h"

int main(int argc, char **argv)
{
    static machine m;
    const char *pat = argv[1];
    int drain = atoi(argv[2]);
    (void)argc;
    m_init(&m);
    m.xmax = 1;                              /* POKE649,1 */
    for (int j = 0; pat[j]; j++) {
        m_set_key(&m, pat[j] == '1' ? 0x0D : 0);
        m_irq(&m);
        int got = -1;
        if (drain && j % drain == 0)
            got = m_get(&m);
        printf("%d %d\n", m.ndx, got >= 0 ? 1 : 0);
    }
    return 0;
}
