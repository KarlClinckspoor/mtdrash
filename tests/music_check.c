/* Print the sound register writes of the C music player for one song:
 *   music_check PF JIFFIES   ->  lines "jiffy reg value"
 *   music_check PF JIFFIES TM  ->  per jiffy "jiffy tm d0 d1 d2 colour" (timer, exit colour) */
#include <stdio.h>
#include <stdlib.h>
#include "../src/core/machine.h"

int main(int argc, char **argv)
{
    static machine m;
    int pf = atoi(argv[1]), n = atoi(argv[2]);
    m_init(&m);
    m_sys_install(&m);
    m.pf = (uint8_t)pf;
    if (argc > 3) {
        m.tm = (uint8_t)atoi(argv[3]);
        for (int j = 0; j < n; j++) {
            m_irq(&m);
            printf("%d %d %d %d %d %d\n", j, m.tm, screen_peek(&m.scr, 0x10E3), screen_peek(&m.scr, 0x10E4),
                   screen_peek(&m.scr, 0x10E5), screen_peek(&m.scr, 0x9422) & 15);
        }
        return 0;
    }
    for (int j = 0; j < n; j++) {
        m.nsnd = 0;
        m_irq(&m);
        for (int i = 0; i < m.nsnd; i++)
            printf("%d %d %d\n", j, m.snd[i].reg, m.snd[i].val);
    }
    return 0;
}
