#include "machine.h"

#include <string.h>
#include "drash_data.h"

#define DRASH1_BASE 0x3400

static uint8_t drash1(uint16_t addr)
{
    return drash1_bin[(uint16_t)(addr - DRASH1_BASE) % 0xC00];
}

static void snd_write(machine *m, int reg, uint8_t v)
{
    m->vic[0x0A + reg] = v;
    if (m->nsnd < SND_EVENTS_MAX) {
        snd_event *e = &m->snd[m->nsnd++];
        e->cycle = m->cycle;
        e->reg = (uint8_t)reg;
        e->val = v;
    }
}

void m_init(machine *m)
{
    memset(m, 0, sizeof *m);
    screen_init(&m->scr);
    /* VIC registers after KERNAL init for the 8K-expansion layout (NTSC) */
    static const uint8_t vic_init[16] = {
        0x05, 0x19, 0x16, 0x2E, 0x00, 0xC0, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1B,
    };
    memcpy(m->vic, vic_init, sizeof vic_init);
    m->cpu_hz = NTSC_CPU_HZ;
    m->jiffy_cycles = NTSC_JIFFY_CYCLES;
    m->timer_mult = 1;
    m->xmax = 10;
    m->delay = 10;
    m->kount = 4;
    m->lstx = 64;
    /* DRASH1's initial bytes for the IRQ variables */
    m->colour_cnt = drash1(0x3F99);
    m->tm = drash1(0x3FE7);
    m->tm_prescale = drash1(0x3FE8);
    m->pf = drash1(0x3F61);
    m->pf_playing = drash1(0x3F62);
    m->song_ptr = (uint16_t)(drash1(0x3F4D) | drash1(0x3F4E) << 8);
    for (int v = 0; v < 3; v++) {
        m->voice_cnt[v] = drash1((uint16_t)(0x3F5E + v));
        m->digits[v] = drash1((uint16_t)(0x3FEC + v));
    }

    /* DRASH BOOT, lines 150-180: the state the loader leaves behind */
    m->vic[0] = (m->vic[0] & 0x80) | 5;   /* POKE36864,PEEK(36864)AND128OR5 */
    m->rptflg = 128;                       /* POKE650,128 */
    m->vic[0] = 4;                         /* POKE36864,4 */
    m->vic[0x0E] = 4;                      /* POKE36878,4 */
    m->vic[0x0F] = 13;                     /* POKE36879,13 */
    screen_chrout(&m->scr, 0x90);          /* line 140 leaves the text colour black */
}

/* ---- game IRQ ($3EF4) -------------------------------------------------- */

static uint8_t song_byte(machine *m)          /* $3F4C */
{
    return drash1(m->song_ptr++);
}

static void music(machine *m)                 /* $3F03 */
{
    uint8_t x = m->pf;
    uint8_t changed = x != m->pf_playing;
    m->pf_playing = x;
    if (changed) {
        m->song_ptr = (uint16_t)(drash1(0x3F63 + x) | drash1(0x3F73 + x) << 8);
        for (int v = 2; v >= 0; v--) {
            snd_write(m, v, 0);
            m->voice_cnt[v] = 0;
        }
    }
    for (int v = 2; v >= 0; v--) {
        if (m->voice_cnt[v]) {
            if (--m->voice_cnt[v] == 0)
                snd_write(m, v, 0);
            continue;
        }
        uint8_t dur = song_byte(m);
        if (dur == 0) {
            m->pf_playing--;                   /* restart this song next time */
            return;
        }
        m->voice_cnt[v] = dur;
        snd_write(m, v, song_byte(m));
    }
}

static void exit_colour(machine *m)           /* $3F8A */
{
    m->colour_cnt++;
    screen_poke(&m->scr, 0x9422, (uint8_t)((m->colour_cnt >> 3) | 8));
}

static void countdown(machine *m)             /* $3F9A */
{
    if (m->tm != 0) {
        if (--m->tm_prescale != 0)
            return;
        uint8_t a = --m->tm;
        static const uint8_t place[3] = {1, 10, 100};
        for (int x = 2; x >= 1; x--) {
            uint8_t d = 0;
            while (a >= place[x]) {
                a -= place[x];
                d++;
            }
            m->digits[x] = d;
        }
        screen_poke(&m->scr, 0x10E5, (uint8_t)(a | 0x30));
        int carry = 0;
        uint8_t h = m->digits[2];
        if (h) {
            carry = 1;
            h |= 0x30;
        }
        screen_poke(&m->scr, 0x10E3, (uint8_t)(h | 0x20));
        uint8_t t = m->digits[1];
        if (t || carry)
            t |= 0x30;
        screen_poke(&m->scr, 0x10E4, (uint8_t)(t | 0x20));
    }
    m->tm_prescale = (uint16_t)(0x78 * (m->timer_mult ? m->timer_mult : 1));
}

/* ---- KERNAL IRQ: keyboard scan ($EB1E) ----------------------------------- */

/* Matrix code of a key: any value != 64 identifies it; the game only needs
 * "same key as last time" to work, so the PETSCII value stands in for it. */
static void scan_keyboard(machine *m)
{
    uint8_t sfdx = m->key_down ? m->key_down : 64;
    uint8_t ch = m->key_down ? m->key_down : 0xFF;
    if (m->key_down) {
        if (sfdx == m->lstx) {               /* same key held: $EB84 */
            uint8_t a = ch & 0x7F;
            if (!(m->rptflg & 0x80)) {
                if (m->rptflg & 0x40)
                    return;                  /* no keys repeat */
                if (a != 0x7F && a != 0x14 && a != 0x20 && a != 0x1D && a != 0x11)
                    return;
            }
            if (m->delay) {
                if (--m->delay)
                    return;
            }
            if (--m->kount)
                return;
            m->kount = 4;
            if (m->ndx)
                return;                      /* only repeat into an empty buffer */
        } else {
            m->delay = 0x10;                 /* new key: $EB7D */
        }
    }
    m->lstx = sfdx;                          /* $EBBA */
    if (ch == 0xFF)
        return;
    if (m->ndx >= m->xmax)
        return;
    m->keyd[m->ndx++] = ch;
}

void m_irq(machine *m)
{
    if (m->irq_installed) {
        music(m);
        exit_colour(m);
        countdown(m);
    }
    m->jiffies++;
    scan_keyboard(m);
}

/* ---- memory map ---------------------------------------------------------- */

void m_poke(machine *m, uint16_t addr, uint8_t v)
{
    if (addr >= 0x900A && addr <= 0x900E) {
        snd_write(m, addr - 0x900A, v);
    } else if (addr >= 0x9000 && addr <= 0x900F) {
        m->vic[addr - 0x9000] = v;
    } else if ((addr >= 0x1000 && addr < 0x1200) || (addr >= 0x9400 && addr < 0x9600)) {
        screen_poke(&m->scr, addr, v);
    } else if (addr == 0x3F61) {
        m->pf = v;
    } else if (addr == 0x3FE7) {
        m->tm = v;
    } else if (addr == 198) {
        m->ndx = v;
    } else if (addr == 649) {
        m->xmax = v;
    } else if (addr == 650) {
        m->rptflg = v;
    }
}

uint8_t m_peek(machine *m, uint16_t addr)
{
    if (addr == 0x3FE7)
        return m->tm;
    if (addr >= 0x9000 && addr <= 0x900F)
        return m->vic[addr - 0x9000];
    if ((addr >= 0x1000 && addr < 0x1200) || (addr >= 0x9400 && addr < 0x9600))
        return screen_peek(&m->scr, addr);
    return 0;
}

void m_chrout(machine *m, uint8_t c)
{
    screen_chrout(&m->scr, c);
}

void m_sys_install(machine *m)                /* $3EC0 */
{
    m->irq_installed = 1;
    m->pf = 0;
    m->pf_playing = 1;
}

void m_sys_clear(machine *m)                  /* $3FF2 */
{
    for (int x = 0xC6; x >= 1; x--)
        screen_poke(&m->scr, (uint16_t)(0x1107 + x), 0x20);
}

int m_get(machine *m)                         /* GETIN from the keyboard buffer */
{
    if (m->ndx == 0)
        return -1;
    uint8_t c = m->keyd[0];
    for (int i = 0; i < m->ndx - 1; i++)
        m->keyd[i] = m->keyd[i + 1];
    m->ndx--;
    return c;
}

void m_set_key(machine *m, uint8_t petscii)
{
    m->key_down = petscii;
}
