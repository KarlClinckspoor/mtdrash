/*
 * VIC-20 KERNAL screen editor, output side. See screen.h.
 *
 * Each function models the KERNAL routine named in its comment and keeps
 * the ROM's data flow, including the places where a register value carries
 * from one routine into the next (the X returned by $E8FA, the A left by
 * HOME, the colour pointer $F3/$F4 that DELETE at column 0 uses without
 * refreshing it). Labels in screen_chrout are the ROM addresses.
 *
 * Link table: entry r ($D9+r) holds the high byte of row r's address in its
 * low two bits; bit 7 set means row r starts a logical line, clear means it
 * continues the line above. A logical line is at most 4 rows (88 columns).
 */
#include "screen.h"

#include <string.h>

#define Z(a) (s->lo[(a)])
#define LINK(x) (s->lo[(uint8_t)(SCR_LDTB1 + (uint8_t)(x))])   /* $D9,X */

/* ---- memory ----------------------------------------------------------- */

static uint8_t rd(screen_t *s, uint16_t a)
{
    if ((unsigned)(a - SCR_BASE) < SCR_SIZE)
        return s->screen[a - SCR_BASE];
    if ((unsigned)(a - SCR_COLBASE) < SCR_SIZE)
        return s->colour[a - SCR_COLBASE];
    s->stray++;
    return 0;
}

static void wr(screen_t *s, uint16_t a, uint8_t v)
{
    if ((unsigned)(a - SCR_BASE) < SCR_SIZE)
        s->screen[a - SCR_BASE] = v;
    else if ((unsigned)(a - SCR_COLBASE) < SCR_SIZE)
        s->colour[a - SCR_COLBASE] = v & 0x0F;
    else if ((unsigned)(a - SCR_COLBASE) >= 0x400)
        s->stray++;
    /* else: colour RAM past the visible area ($95FA-$97FF), reached through
     * the stale $F3/$F4 pointer by DEL at column 0; never read back */
}

/* (zp),Y */
static uint16_t ind(const screen_t *s, uint8_t zp, uint8_t y)
{
    return (uint16_t)((s->lo[zp] | (s->lo[(uint8_t)(zp + 1)] << 8)) + y);
}

/* $EDFD,X: low byte of the address of row x */
static uint8_t row_lo(screen_t *s, uint8_t x)
{
    if (x >= SCR_ROWS)
        s->stray++;              /* past the table in ROM; not reached */
    return (uint8_t)(x * SCR_COLS);
}

static const uint8_t colour_codes[8] = {
    0x90, 0x05, 0x1C, 0x9F, 0x9C, 0x1E, 0x1F, 0x9E   /* black .. yellow */
};

/* ---- small helpers ---------------------------------------------------- */

static void set_pnt(screen_t *s, uint8_t x)        /* $EA7E */
{
    Z(SCR_PNT) = row_lo(s, x);
    Z(SCR_PNT + 1) = (LINK(x) & 3) | Z(SCR_HIBASE);
}

static void set_user(screen_t *s)                  /* $EAB2 */
{
    Z(SCR_USER) = Z(SCR_PNT);
    Z(SCR_USER + 1) = (Z(SCR_PNT + 1) & 3) | 0x94;
}

static void clear_row(screen_t *s, uint8_t x)      /* $EA8D */
{
    set_pnt(s, x);
    set_user(s);
    for (int y = 0x15; y >= 0; y--) {
        wr(s, ind(s, SCR_PNT, (uint8_t)y), 0x20);
        wr(s, ind(s, SCR_USER, (uint8_t)y), 0x01);
    }
}

/* $EA56: copy the row whose low address byte is src_lo and link entry is
 * link into the row at ($D1), screen and colour */
static void copy_row(screen_t *s, uint8_t src_lo, uint8_t link)
{
    uint16_t src = (uint16_t)(src_lo | (((link & 3) | Z(SCR_HIBASE)) << 8));
    uint16_t csrc = (uint16_t)(src_lo | (((link & 3) | 0x94) << 8));   /* $EA6E */
    set_user(s);
    for (int y = 0x15; y >= 0; y--) {
        wr(s, ind(s, SCR_PNT, (uint8_t)y), rd(s, (uint16_t)(src + y)));
        wr(s, ind(s, SCR_USER, (uint8_t)y), rd(s, (uint16_t)(csrc + y)));
    }
}

static void put_char(screen_t *s, uint8_t a, uint8_t x)   /* $EAA1 */
{
    Z(SCR_BLNCT) = 2;
    set_user(s);
    wr(s, ind(s, SCR_PNT, Z(SCR_PNTR)), a);
    wr(s, ind(s, SCR_USER, Z(SCR_PNTR)), x);
}

static void set_colour(screen_t *s, uint8_t a)     /* $E912 */
{
    for (int x = 7; x >= 0; x--)
        if (a == colour_codes[x]) {
            Z(SCR_COLOR) = (uint8_t)x;
            return;
        }
}

static uint8_t quote_test(screen_t *s, uint8_t a)  /* $E6B8 */
{
    if (a == 0x22)
        Z(SCR_QTSW) ^= 1;
    return a;
}

/* ---- line pointers ---------------------------------------------------- */

/* $E587: from the cursor row, find the start of its logical line (adding 22
 * to the column for each continuation row passed), set $D1/$D2 and the line
 * length $D5. Returns A (= $D5). */
static uint8_t find_line(screen_t *s)
{
    uint8_t x = Z(SCR_TBLX), a = Z(SCR_PNTR);
    while (!(LINK(x) & 0x80)) {
        a = (uint8_t)(a + 22);
        Z(SCR_PNTR) = a;
        x--;
        if (x & 0x80)
            break;
    }
    Z(SCR_PNT + 1) = (LINK(x) & 3) | Z(SCR_HIBASE);    /* $E597 */
    Z(SCR_PNT) = row_lo(s, x);
    a = 0x15;
    x++;
    while (!(LINK(x) & 0x80)) {
        a = (uint8_t)(a + 22);
        x++;
        if (x & 0x80)
            break;
    }
    Z(SCR_LNMX) = a;
    return a;
}

static uint8_t home(screen_t *s)                   /* $E581 */
{
    Z(SCR_PNTR) = 0;
    Z(SCR_TBLX) = 0;
    return find_line(s);
}

static void clear_screen(screen_t *s)              /* $E55F */
{
    uint8_t y = Z(SCR_HIBASE) | 0x80, a = 0;
    for (uint8_t x = 0; x != 24; x++) {
        LINK(x) = y;
        unsigned r = (unsigned)a + 22;
        a = (uint8_t)r;
        if (r > 0xFF)
            y++;
    }
    LINK(24) = 0xFF;
    for (int x = 22; x >= 0; x--)
        clear_row(s, (uint8_t)x);
    home(s);
}

/* ---- scrolling -------------------------------------------------------- */

/* $E975: scroll the screen up one row, repeated until row 0 starts a logical
 * line (a logical line leaves the screen whole). The cursor row moves up
 * with the text, but one row less than the number of rows scrolled. Returns
 * X (= $D6). */
static uint8_t scroll_up(screen_t *s)
{
    uint8_t x;
    do {
        Z(SCR_TBLX)--;                              /* $E981 */
        Z(SCR_LXSP)--;
        Z(SCR_TEMP)--;
        for (x = 0;; x++) {
            set_pnt(s, x);
            if (x >= 22)
                break;
            copy_row(s, row_lo(s, (uint8_t)(x + 1)), LINK(x + 1));
        }
        clear_row(s, x);
        for (x = 0; x != 22; x++)                   /* $E9A0 */
            LINK(x) = (LINK(x) & 0x7F) | (LINK(x + 1) & 0x80);
        LINK(22) |= 0x80;
    } while (!(LINK(0) & 0x80));
    Z(SCR_TBLX)++;
    Z(SCR_TEMP)++;
    /* $E9C1: CTRL held would slow the scroll and flush the keyboard queue;
     * no key is pressed here. */
    return Z(SCR_TBLX);
}

/* $E70E: make row x continue the logical line above it and row x+1 start a
 * new one; extend $D5 by a row and point $D1/$D2 at the line start. */
static void link_row(screen_t *s, uint8_t x)
{
    LINK(x) &= 0x7F;
    LINK(x + 1) |= 0x80;                           /* $ED5B */
    Z(SCR_LNMX) = (uint8_t)(Z(SCR_LNMX) + 22);      /* $E715 */
    while (!(LINK(x) & 0x80)) {                     /* $E719 */
        x--;
        if (x == 0)
            break;
    }
    set_pnt(s, x);
}

/* $E9F0 (entry $E9EE with x = $D6): open a blank row after the logical line
 * that contains row x by scrolling the rows below it down (the bottom row is
 * lost), or by scrolling the screen up when the line ends on the bottom row,
 * and link it to the line. */
static void insert_row(screen_t *s, uint8_t x)
{
    do
        x++;
    while (!(LINK(x) & 0x80));
    Z(SCR_TEMP) = x;
    if (x > 22) {
        scroll_up(s);
        x = (uint8_t)(Z(SCR_TEMP) - 1);
        Z(SCR_TBLX)--;
        link_row(s, x);
        return;
    }
    for (x = 23;;) {                               /* $EA14 */
        x--;
        set_pnt(s, x);
        if (x <= Z(SCR_TEMP))
            break;
        copy_row(s, row_lo(s, (uint8_t)(x - 1)), LINK(x - 1));
    }
    clear_row(s, x);
    for (x = 0x15; x >= Z(SCR_TEMP);) {             /* $EA2F */
        LINK(x + 1) = (LINK(x + 1) & 0x7F) | (LINK(x) & 0x80);
        x--;
        if (x == 0)
            break;
    }
    link_row(s, Z(SCR_TEMP));
}

/* $E8C3: move the cursor to the first row of the next logical line,
 * scrolling up when that is past the bottom. */
static void next_line(screen_t *s)
{
    Z(SCR_LXSP) >>= 1;
    uint8_t x = Z(SCR_TBLX);
    do {
        x++;
        if (x == 23)
            x = scroll_up(s);
    } while (!(LINK(x) & 0x80));
    Z(SCR_TBLX) = x;
    find_line(s);
}

/* ---- cursor ----------------------------------------------------------- */

/* $E8FA: if the cursor is in the last column of a physical row, move the
 * row down (not past row 23). Returns X: the old row, or 0. */
static uint8_t row_down_at_edge(screen_t *s)
{
    uint8_t a = 0x15;
    for (uint8_t x = 4; x; x--) {
        if (a == Z(SCR_PNTR)) {
            x = Z(SCR_TBLX);
            if (x != 23)
                Z(SCR_TBLX)++;
            return x;
        }
        a = (uint8_t)(a + 22);
    }
    return 0;
}

/* $E8E8: if the cursor is in the first column of a physical row, move the
 * row up. */
static void row_up_at_edge(screen_t *s)
{
    uint8_t a = 0;
    for (uint8_t x = 4; x; x--) {
        if (a == Z(SCR_PNTR)) {
            Z(SCR_TBLX)--;
            return;
        }
        a = (uint8_t)(a + 22);
    }
}

/* $E72D: cursor left from column 0 of a logical line: to the last column of
 * the line above. Returns 0 at the top row (the ROM then drops its return
 * address and exits the print routine). */
static int back_to_prev_line(screen_t *s)
{
    uint8_t x = Z(SCR_TBLX);
    if (x == 0) {
        Z(SCR_PNTR) = 0;
        return 0;
    }
    Z(SCR_TBLX) = (uint8_t)(x - 1);
    find_line(s);
    Z(SCR_PNTR) = Z(SCR_LNMX);
    return 1;
}

/* $E6EA: advance the cursor after a character was put. Past the end of the
 * logical line: a 4-row line goes on to the next line; a shorter one takes
 * in the next row (inserting a blank row first when $0292 is set, otherwise
 * taking the row over as it is), scrolling up first at the bottom. */
static void advance(screen_t *s)
{
    uint8_t x = row_down_at_edge(s);
    Z(SCR_PNTR)++;
    if (Z(SCR_LNMX) >= Z(SCR_PNTR))
        return;
    if (Z(SCR_LNMX) == 0x57) {                      /* $E723 */
        Z(SCR_TBLX)--;
        next_line(s);
        Z(SCR_PNTR) = 0;
        return;
    }
    if (Z(SCR_AUTODN)) {
        insert_row(s, x);
        return;
    }
    x = Z(SCR_TBLX);                                /* $E701 */
    if (x >= 23) {
        scroll_up(s);
        Z(SCR_TBLX)--;
        x = Z(SCR_TBLX);
    }
    link_row(s, x);
}

/* ---- CHROUT ----------------------------------------------------------- */

void screen_chrout(screen_t *s, uint8_t c)          /* $E742 */
{
    uint8_t a = c, y;

    Z(SCR_DATA) = c;
    Z(SCR_CRSW) = 0;
    y = Z(SCR_PNTR);
    if (a & 0x80)
        goto e800;
    if (a == 0x0D)
        goto e8d8;
    if (a >= 0x20) {
        a = a < 0x60 ? a & 0x3F : a & 0xDF;
        a = quote_test(s, a);
        goto e6c7;
    }
    /* $E771: unshifted control codes */
    if (Z(SCR_INSRT))
        goto e6cb;
    if (a == 0x14) {                                /* DEL */
        if (y == 0) {
            if (!back_to_prev_line(s))
                goto e6dc;
            y = Z(SCR_LNMX);
            goto e79f;                              /* colour via stale $F3 */
        }
        row_up_at_edge(s);
        y--;
        Z(SCR_PNTR) = y;
        set_user(s);
        do {
            y++;
            wr(s, ind(s, SCR_PNT, (uint8_t)(y - 1)), rd(s, ind(s, SCR_PNT, y)));
            wr(s, ind(s, SCR_USER, (uint8_t)(y - 1)), rd(s, ind(s, SCR_USER, y)));
        } while (y != Z(SCR_LNMX));
e79f:
        wr(s, ind(s, SCR_PNT, y), 0x20);
        a = Z(SCR_COLOR);
        wr(s, ind(s, SCR_USER, y), a);
        if (!(a & 0x80))
            goto e6dc;
    }
    /* $E7AA */
    if (Z(SCR_QTSW))
        goto e6cb;
    if (a == 0x12)
        Z(SCR_RVS) = a;
    if (a == 0x13)
        a = home(s);
    if (a == 0x1D) {                                /* cursor right */
        y++;
        row_down_at_edge(s);
        Z(SCR_PNTR) = y;
        y--;
        if (y >= Z(SCR_LNMX)) {
            Z(SCR_TBLX)--;
            next_line(s);
            Z(SCR_PNTR) = 0;
        }
        goto e6dc;
    }
    if (a == 0x11) {                                /* cursor down */
        a = (uint8_t)(y + 22);
        y = a;
        Z(SCR_TBLX)++;
        if (a <= Z(SCR_LNMX)) {
            Z(SCR_PNTR) = y;
            goto e6dc;
        }
        Z(SCR_TBLX)--;
        while (a >= 22) {                           /* $E7EC */
            a = (uint8_t)(a - 22);
            Z(SCR_PNTR) = a;
            if (a == 0)
                break;
        }
        next_line(s);
        goto e6dc;
    }
    set_colour(s, a);                               /* $E7FA */
    if (a == 0x0E) {                                /* $ED21 lower case */
        s->vic9005 |= 0x02;
        goto e6dc;
    }
    goto ed30;

e800:                                               /* shifted codes */
    a &= 0x7F;
    if (a == 0x7F)
        a = 0x5E;
    if (a >= 0x20)
        goto e6c5;
    if (a == 0x0D)
        goto e8d8;
    if (Z(SCR_QTSW))
        goto e874;
    if (a == 0x14) {                                /* INST */
        y = Z(SCR_LNMX);
        if (!(rd(s, ind(s, SCR_PNT, y)) == 0x20 && y != Z(SCR_PNTR))) {
            if (y == 0x57)
                goto e6dc;                          /* line full */
            insert_row(s, Z(SCR_TBLX));
        }
        y = Z(SCR_LNMX);                            /* $E84C */
        set_user(s);
        do {
            y--;
            wr(s, ind(s, SCR_PNT, (uint8_t)(y + 1)), rd(s, ind(s, SCR_PNT, y)));
            wr(s, ind(s, SCR_USER, (uint8_t)(y + 1)), rd(s, ind(s, SCR_USER, y)));
        } while (y != Z(SCR_PNTR));
        wr(s, ind(s, SCR_PNT, y), 0x20);
        wr(s, ind(s, SCR_USER, y), Z(SCR_COLOR));
        Z(SCR_INSRT)++;
        goto e6dc;
    }
    if (Z(SCR_INSRT))
        goto e874;
    if (a == 0x11) {                                /* cursor up */
        if (Z(SCR_TBLX) == 0)
            goto e6dc;
        Z(SCR_TBLX)--;
        if (Z(SCR_PNTR) >= 22) {
            a = (uint8_t)(Z(SCR_PNTR) - 22);
            Z(SCR_PNTR) = a;
            if (!(a & 0x80))
                goto e6dc;
        }
        find_line(s);
        goto e6dc;
    }
    if (a == 0x12) {                                /* RVS off */
        Z(SCR_RVS) = 0;
        a = 0;
    }
    if (a == 0x1D) {                                /* cursor left */
        if (y == 0) {
            back_to_prev_line(s);
            goto e6dc;
        }
        row_up_at_edge(s);
        y--;
        Z(SCR_PNTR) = y;
        goto e6dc;
    }
    if (a == 0x13) {                                /* CLR */
        clear_screen(s);
        goto e6dc;
    }
    a |= 0x80;
    set_colour(s, a);
ed30:
    if (a == 0x8E)                                  /* upper case */
        s->vic9005 &= 0xFD;
    else if (a == 0x08)
        Z(SCR_MODE) |= 0x80;
    else if (a == 0x09)
        Z(SCR_MODE) &= 0x7F;
    goto e6dc;

e874:
    a |= 0x40;
    goto e6cb;
e6c5:
    a |= 0x40;
e6c7:
    if (Z(SCR_RVS))
e6cb:
        a |= 0x80;
    if (Z(SCR_INSRT))
        Z(SCR_INSRT)--;
    put_char(s, a, Z(SCR_COLOR));
    advance(s);
e6dc:
    if (Z(SCR_INSRT))
        Z(SCR_QTSW) >>= 1;
    return;

e8d8:                                               /* RETURN */
    Z(SCR_INSRT) = 0;
    Z(SCR_RVS) = 0;
    Z(SCR_QTSW) = 0;
    Z(SCR_PNTR) = 0;
    next_line(s);
    goto e6dc;
}

void screen_write(screen_t *s, const uint8_t *buf, size_t n)
{
    for (size_t i = 0; i < n; i++)
        screen_chrout(s, buf[i]);
}

/* ---- init and access -------------------------------------------------- */

void screen_init(screen_t *s)
{
    memset(s, 0, sizeof *s);
    memset(s->screen, 0x20, sizeof s->screen);
    Z(SCR_HIBASE) = 0x10;
    /* CINT $E518 */
    Z(0x9A) = 3;                                    /* output to the screen */
    Z(0x99) = 0;
    s->vic9005 = (uint8_t)(((Z(SCR_HIBASE) & 0xFD) << 2) | 0x80);
    Z(SCR_MODE) = 0;
    Z(0xCF) = 0;
    Z(0x28F) = 0xDC;                                /* keyboard decode vector */
    Z(0x290) = 0xEB;
    Z(0x289) = 10;
    Z(0x28C) = 10;
    Z(SCR_COLOR) = 6;
    Z(0x28B) = 4;
    Z(SCR_BLNCT) = 12;
    Z(0xCC) = 12;
    clear_screen(s);
}

uint8_t screen_peek(const screen_t *s, uint16_t addr)
{
    if (addr < sizeof s->lo)
        return s->lo[addr];
    if ((unsigned)(addr - SCR_BASE) < SCR_SIZE)
        return s->screen[addr - SCR_BASE];
    if ((unsigned)(addr - SCR_COLBASE) < SCR_SIZE)
        return s->colour[addr - SCR_COLBASE];
    if (addr == SCR_VIC_CHARSET)
        return s->vic9005;
    return 0;
}

void screen_poke(screen_t *s, uint16_t addr, uint8_t v)
{
    if (addr < sizeof s->lo)
        s->lo[addr] = v;
    else if ((unsigned)(addr - SCR_BASE) < SCR_SIZE)
        s->screen[addr - SCR_BASE] = v;
    else if ((unsigned)(addr - SCR_COLBASE) < SCR_SIZE)
        s->colour[addr - SCR_COLBASE] = v & 0x0F;
    else if (addr == SCR_VIC_CHARSET)
        s->vic9005 = v;
}

const uint8_t *screen_chars(const screen_t *s) { return s->screen; }
const uint8_t *screen_colours(const screen_t *s) { return s->colour; }
int screen_cursor_row(const screen_t *s) { return s->lo[SCR_TBLX]; }
int screen_cursor_col(const screen_t *s) { return s->lo[SCR_PNTR] % SCR_COLS; }
