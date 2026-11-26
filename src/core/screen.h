/*
 * VIC-20 KERNAL screen editor, output side (CHROUT to device 3).
 *
 * A byte-level model of the screen print routine at $E742 and everything it
 * calls: cursor movement, the line link table, line wrap, scrolling (up at
 * the bottom, down when a line is inserted), clear/home, reverse, colour
 * codes, quote and insert mode, and PETSCII to screen code conversion. It
 * follows the NTSC KERNAL 901486-06 routine by routine, so the screen,
 * colour RAM and editor variables end up exactly as the ROM leaves them; it
 * is checked against the ROM by tests/test_screen.py.
 *
 * Configuration: 8K expansion layout (HIBASE $0288 = $10), screen RAM at
 * $1000, colour RAM at $9400, 22 columns x 23 rows. No cursor blink, no
 * keyboard (the CTRL slow-scroll key reads as not pressed).
 *
 * The editor variables live in `lo`, an image of $0000-$02FF at the ROM's own
 * addresses (see the SCR_* names below). Colour RAM is 4 bits wide: only the
 * low nibble is stored.
 */
#ifndef SCREEN_H
#define SCREEN_H

#include <stddef.h>
#include <stdint.h>

enum {
    SCR_COLS = 22,
    SCR_ROWS = 23,
    SCR_SIZE = SCR_COLS * SCR_ROWS,  /* 506 */
    SCR_BASE = 0x1000,               /* screen RAM */
    SCR_COLBASE = 0x9400,            /* colour RAM */
    SCR_VIC_CHARSET = 0x9005,        /* VIC register: bit 1 = lower-case set */
};

/* editor variables (addresses in `lo`) */
enum {
    SCR_RVS = 0xC7,            /* reverse on (non-zero) */
    SCR_LXSP = 0xC9,           /* input cursor row (only touched: LSR / DEC) */
    SCR_BLNCT = 0xCD,          /* blink countdown (set to 2 by each char put) */
    SCR_CRSW = 0xD0,           /* input-from-screen flag (cleared by CHROUT) */
    SCR_PNT = 0xD1,            /* $D1/$D2 start of the current logical line */
    SCR_PNTR = 0xD3,           /* cursor column within the logical line, 0-87 */
    SCR_QTSW = 0xD4,           /* quote mode */
    SCR_LNMX = 0xD5,           /* last column of the logical line: 21/43/65/87 */
    SCR_TBLX = 0xD6,           /* cursor physical row */
    SCR_DATA = 0xD7,           /* last character printed */
    SCR_INSRT = 0xD8,          /* insert count */
    SCR_LDTB1 = 0xD9,          /* $D9-$F1 line link table, rows 0-24 */
    SCR_TEMP = 0xF2,           /* row scratch used by scroll/insert */
    SCR_USER = 0xF3,           /* $F3/$F4 colour RAM pointer (can be stale) */
    SCR_COLOR = 0x286,         /* current colour */
    SCR_HIBASE = 0x288,        /* screen page ($10) */
    SCR_MODE = 0x291,          /* shift-C= lock ($08/$09) */
    SCR_AUTODN = 0x292,        /* auto scroll-down on wrap (0 while a program runs) */
};

typedef struct {
    uint8_t lo[0x300];         /* $0000-$02FF image */
    uint8_t screen[SCR_SIZE];  /* $1000-$11F9 */
    uint8_t colour[SCR_SIZE];  /* $9400-$95F9, low nibble */
    uint8_t vic9005;           /* $9005 */
    unsigned stray;            /* accesses outside the modelled memory (stays 0) */
} screen_t;

/* State after power-on (RAMTAS zeroes low memory, HIBASE = $10) and CINT
 * ($E518): screen cleared to spaces in white, colour blue, cursor home, as
 * when BASIC says READY. */
void screen_init(screen_t *s);

/* CHROUT with the screen as output device ($E742). */
void screen_chrout(screen_t *s, uint8_t petscii);
void screen_write(screen_t *s, const uint8_t *buf, size_t n);

/* PEEK/POKE for $0000-$02FF, screen RAM, colour RAM and $9005. Other
 * addresses read 0 and ignore writes. Colour RAM keeps the low nibble. */
uint8_t screen_peek(const screen_t *s, uint16_t addr);
void screen_poke(screen_t *s, uint16_t addr, uint8_t v);

const uint8_t *screen_chars(const screen_t *s);    /* 506 screen codes */
const uint8_t *screen_colours(const screen_t *s);  /* 506 colours, 0-15 */
int screen_cursor_row(const screen_t *s);          /* physical row, 0-22 */
int screen_cursor_col(const screen_t *s);          /* physical column, 0-21 */

#endif
