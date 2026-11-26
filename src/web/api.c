/*
 * Entry points for the browser front end (compiled with Emscripten).
 * The front end calls api_run() with the number of jiffies that are due,
 * then reads the screen, colour RAM and VIC registers to draw a frame and
 * the sound-register writes of that batch to feed the audio worklet.
 */
#include <string.h>
#include <emscripten/emscripten.h>

#include "../core/drash.h"
#include "chargen.h"

static drash G;
static int pal;
static int timer_mult = 1;
static int fast_combat;

/* sound writes of the last api_run: cycle offset from the batch start, reg, value */
typedef struct { uint32_t offset; uint8_t reg, val, pad[2]; } api_snd;
static api_snd snd_out[SND_EVENTS_MAX];
static int nsnd_out;
static uint64_t batch_start;
static int send_state;          /* report the sound registers' state in the next batch */
static uint8_t reset_regs[5];   /* $900A-$900E right after reset */

static void apply_options(void)
{
    G.m.cpu_hz = pal ? PAL_CPU_HZ : NTSC_CPU_HZ;
    G.m.jiffy_cycles = pal ? PAL_JIFFY_CYCLES : NTSC_JIFFY_CYCLES;
    G.m.timer_mult = (uint8_t)timer_mult;
    G.m.opt_fast_combat = (uint8_t)fast_combat;
}

/* Power on and start the game (the loader has run, DRASH2 is about to RUN). */
EMSCRIPTEN_KEEPALIVE void api_reset(void)
{
    drash_init(&G);
    apply_options();
    nsnd_out = 0;
    send_state = 1;             /* the loader set the volume without a write event */
    memcpy(reset_regs, &G.m.vic[0x0A], 5);
}

/* pal: 0 NTSC (reference), 1 PAL. timer: countdown slow-down factor (1 = original).
 * combat: 1 = a key ends the combat delay early. */
EMSCRIPTEN_KEEPALIVE void api_options(int pal_, int timer, int combat)
{
    pal = pal_;
    timer_mult = timer < 1 ? 1 : timer > 9 ? 9 : timer;
    fast_combat = combat;
    apply_options();
}

/* The key held now, as PETSCII (0 = none). The KERNAL scan in the core
 * turns it into buffered characters with the original repeat timing. */
EMSCRIPTEN_KEEPALIVE void api_key(int petscii) { m_set_key(&G.m, (uint8_t)petscii); }

/* Run n jiffies. Returns the number of sound-register writes in the batch. */
EMSCRIPTEN_KEEPALIVE int api_run(int n)
{
    batch_start = G.m.cycle;
    G.m.nsnd = 0;
    for (int i = 0; i < n; i++)
        drash_tick(&G);
    nsnd_out = 0;
    if (send_state) {                    /* registers as they were at reset */
        for (int r = 0; r < 5; r++) {
            snd_out[nsnd_out].offset = 0;
            snd_out[nsnd_out].reg = (uint8_t)r;
            snd_out[nsnd_out].val = reset_regs[r];
            nsnd_out++;
        }
        send_state = 0;
    }
    for (int i = 0; i < G.m.nsnd && nsnd_out < SND_EVENTS_MAX; i++) {
        snd_out[nsnd_out].offset = (uint32_t)(G.m.snd[i].cycle - batch_start);
        snd_out[nsnd_out].reg = G.m.snd[i].reg;
        snd_out[nsnd_out].val = G.m.snd[i].val;
        nsnd_out++;
    }
    return nsnd_out;
}

EMSCRIPTEN_KEEPALIVE const uint8_t *api_screen(void) { return screen_chars(&G.m.scr); }
EMSCRIPTEN_KEEPALIVE const uint8_t *api_colour(void) { return screen_colours(&G.m.scr); }
EMSCRIPTEN_KEEPALIVE const uint8_t *api_vic(void) { return G.m.vic; }
EMSCRIPTEN_KEEPALIVE const uint8_t *api_chargen(void) { return vic_chargen; }
EMSCRIPTEN_KEEPALIVE const api_snd *api_sound(void) { return snd_out; }
EMSCRIPTEN_KEEPALIVE int api_cpu_hz(void) { return (int)G.m.cpu_hz; }
EMSCRIPTEN_KEEPALIVE int api_jiffy_cycles(void) { return (int)G.m.jiffy_cycles; }
EMSCRIPTEN_KEEPALIVE int api_line(void) { return G.line; }
EMSCRIPTEN_KEEPALIVE int api_level(void) { return G.lv; }
