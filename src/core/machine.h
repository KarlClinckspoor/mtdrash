/*
 * The parts of the VIC-20 the game touches, other than the screen editor:
 * VIC registers (including sound), the game's interrupt routine from DRASH1
 * (music player, countdown timer, exit-tile colour), the KERNAL keyboard scan
 * and buffer, and the memory-mapped addresses the BASIC POKEs and PEEKs.
 */
#ifndef MACHINE_H
#define MACHINE_H

#include <stdint.h>
#include "screen.h"

#define NTSC_CPU_HZ 1022727
#define NTSC_JIFFY_CYCLES 17035      /* VIA timer latch $4289 + 2 */
#define PAL_CPU_HZ 1108405
#define PAL_JIFFY_CYCLES 18472       /* VIA timer latch $4826 + 2 */

#define SND_EVENTS_MAX 4096

typedef struct {
    uint64_t cycle;                  /* machine cycle of the write */
    uint8_t reg;                     /* 0..4 = $900A..$900E */
    uint8_t val;
} snd_event;

typedef struct {
    screen_t scr;
    uint8_t vic[16];                 /* $9000-$900F */

    /* game IRQ ($3EC0 installs it; state lives in DRASH1's memory) */
    int irq_installed;
    uint8_t pf, pf_playing;          /* $3F61, $3F62 */
    uint16_t song_ptr;               /* operand of LDA at $3F4C ($3F4D/$3F4E) */
    uint8_t voice_cnt[3];            /* $3F5E-$3F60 */
    uint8_t colour_cnt;              /* $3F99 */
    uint8_t tm;                      /* $3FE7 */
    uint16_t tm_prescale;            /* $3FE8 (wider for the longer-timer option) */
    uint8_t digits[3];               /* $3FEC-$3FEE */

    /* KERNAL keyboard */
    uint8_t keyd[10];                /* $0277 keyboard buffer */
    uint8_t ndx;                     /* $C6 chars in buffer */
    uint8_t xmax;                    /* $0289 buffer size */
    uint8_t rptflg;                  /* $028A */
    uint8_t kount, delay;            /* $028B, $028C */
    uint8_t lstx;                    /* $C5 last key (matrix code, 64 = none) */
    uint8_t key_down;                /* PETSCII of the key held now, 0 = none */
    uint32_t jiffies;                /* TI */

    uint64_t cycle;                  /* machine time in CPU cycles */
    uint32_t cpu_hz, jiffy_cycles;   /* NTSC (default) or PAL */

    /* optional settings, all off by default (the original game) */
    uint8_t timer_mult;              /* countdown runs this many times slower */
    uint8_t opt_fast_combat;         /* a key cuts the combat delay short */
    snd_event snd[SND_EVENTS_MAX];
    int nsnd;
} machine;

void m_init(machine *m);              /* power-on + BASIC ready + loader POKEs */
void m_irq(machine *m);               /* one jiffy of interrupt work */
void m_poke(machine *m, uint16_t addr, uint8_t v);
uint8_t m_peek(machine *m, uint16_t addr);
void m_chrout(machine *m, uint8_t c);
void m_sys_install(machine *m);       /* SYS 16064 */
void m_sys_clear(machine *m);         /* SYS CS ($3FF2) */
int m_get(machine *m);                /* GET: PETSCII or -1 if buffer empty */

/* host input: the key currently held (PETSCII), or 0 for none */
void m_set_key(machine *m, uint8_t petscii);

#endif
