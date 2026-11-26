/*
 * Commodore BASIC V2 floating-point model. See cbmfloat.h.
 *
 * Each function follows the data flow of the ROM routine named in the
 * comment, including the carry flag that several routines leave behind for
 * the next one. Keeping the carry matters: the multiply loop handles a zero
 * multiplier byte with the general right-shift routine, and that routine's
 * result depends on the incoming carry. Every routine here is checked
 * against the ROM by tests/test_cbmfloat.py.
 */
#include "cbmfloat.h"

#include <setjmp.h>
#include <string.h>

#define Z (f->zp)

static jmp_buf *err_jmp;

static void fail(cbm_fp *f, int code)
{
    f->err = code;
    if (err_jmp)
        longjmp(*err_jmp, 1);
}

/* ---- 6502 primitives (carry in f->c) ---------------------------------- */

static uint8_t adc(cbm_fp *f, uint8_t a, uint8_t v)
{
    unsigned r = (unsigned)a + v + f->c;
    f->c = (uint8_t)(r >> 8);
    return (uint8_t)r;
}

static uint8_t sbc(cbm_fp *f, uint8_t a, uint8_t v)
{
    int r = (int)a - v - (1 - f->c);
    f->c = r >= 0;
    return (uint8_t)r;
}

static uint8_t asl(cbm_fp *f, uint8_t v) { f->c = v >> 7; return (uint8_t)(v << 1); }
static uint8_t lsr(cbm_fp *f, uint8_t v) { f->c = v & 1; return v >> 1; }

static uint8_t rol(cbm_fp *f, uint8_t v)
{
    uint8_t r = (uint8_t)((v << 1) | f->c);
    f->c = v >> 7;
    return r;
}

static uint8_t ror(cbm_fp *f, uint8_t v)
{
    uint8_t r = (uint8_t)((v >> 1) | (f->c << 7));
    f->c = v & 1;
    return r;
}

/* ---- shifts ----------------------------------------------------------- */

/* $D9A6/$D9B0: shift the 4-byte group at x+1..x+4 right by -y bits; the
 * first byte shifts arithmetically, and the bits shifted out go into a. */
static uint8_t shift_bits(cbm_fp *f, uint8_t x, uint8_t a, uint8_t y, int enter_b0)
{
    if (enter_b0)
        goto b0;
    for (;;) {
        Z[x + 1] = asl(f, Z[x + 1]);
        if (f->c)
            Z[x + 1]++;
        Z[x + 1] = ror(f, Z[x + 1]);
        Z[x + 1] = ror(f, Z[x + 1]);
b0:
        Z[x + 2] = ror(f, Z[x + 2]);
        Z[x + 3] = ror(f, Z[x + 3]);
        Z[x + 4] = ror(f, Z[x + 4]);
        a = ror(f, a);
        y++;
        if (y == 0)
            break;
    }
    f->c = 0;
    f->y = y;
    return a;
}

/* $D983/$D985/$D999: shift right by -a bits, whole bytes first (through
 * FACOV, filling from BITS), then the remaining bits. */
static uint8_t shift_right(cbm_fp *f, uint8_t x, uint8_t a, int enter_985)
{
    if (!enter_985)
        goto d999;
    for (;;) {
        Z[ZP_FACOV] = Z[x + 4];
        Z[x + 4] = Z[x + 3];
        Z[x + 3] = Z[x + 2];
        Z[x + 2] = Z[x + 1];
        Z[x + 1] = Z[ZP_BITS];
d999:
        a = adc(f, a, 8);
        if (!((a & 0x80) || a == 0))
            break;
    }
    a = sbc(f, a, 8);
    uint8_t y = a;
    a = Z[ZP_FACOV];
    if (f->c) {
        f->c = 0;
        f->y = y;
        return a;
    }
    return shift_bits(f, x, a, y, 0);
}

/* ---- FAC helpers ------------------------------------------------------ */

static void zero_fac(cbm_fp *f)              /* $D8F7 */
{
    Z[ZP_FACEXP] = 0;
    Z[ZP_FACSGN] = 0;
}

/* $D96F: increment the mantissa; returns nonzero unless FACHO wrapped. */
static int inc_mantissa(cbm_fp *f)
{
    if (++Z[ZP_FACLO]) return 1;
    if (++Z[ZP_FACMO]) return 1;
    if (++Z[ZP_FACMOH]) return 1;
    return ++Z[ZP_FACHO] != 0;
}

static void complement_mantissa(cbm_fp *f)   /* $D94D */
{
    Z[ZP_FACHO] ^= 0xFF;
    Z[ZP_FACMOH] ^= 0xFF;
    Z[ZP_FACMO] ^= 0xFF;
    Z[ZP_FACLO] ^= 0xFF;
    Z[ZP_FACOV] ^= 0xFF;
    if (++Z[ZP_FACOV])
        return;
    inc_mantissa(f);
}

static void negate_fac(cbm_fp *f)            /* $D947 */
{
    Z[ZP_FACSGN] ^= 0xFF;
    complement_mantissa(f);
}

static void carry_into_exponent(cbm_fp *f)   /* $D936/$D938 */
{
    if (!f->c)
        return;
    if (++Z[ZP_FACEXP] == 0)
        fail(f, CBM_ERR_OVERFLOW);
    Z[ZP_FACHO] = ror(f, Z[ZP_FACHO]);
    Z[ZP_FACMOH] = ror(f, Z[ZP_FACMOH]);
    Z[ZP_FACMO] = ror(f, Z[ZP_FACMO]);
    Z[ZP_FACLO] = ror(f, Z[ZP_FACLO]);
    Z[ZP_FACOV] = ror(f, Z[ZP_FACOV]);
}

static void normalize(cbm_fp *f)             /* $D8D7 */
{
    uint8_t a = 0;
    f->c = 0;
    while (Z[ZP_FACHO] == 0) {
        Z[ZP_FACHO] = Z[ZP_FACMOH];
        Z[ZP_FACMOH] = Z[ZP_FACMO];
        Z[ZP_FACMO] = Z[ZP_FACLO];
        Z[ZP_FACLO] = Z[ZP_FACOV];
        Z[ZP_FACOV] = 0;
        a = adc(f, a, 8);
        f->c = a >= 0x20;
        if (a == 0x20) {
            zero_fac(f);
            return;
        }
    }
    while (!(Z[ZP_FACHO] & 0x80)) {
        a = adc(f, a, 1);
        Z[ZP_FACOV] = asl(f, Z[ZP_FACOV]);
        Z[ZP_FACLO] = rol(f, Z[ZP_FACLO]);
        Z[ZP_FACMO] = rol(f, Z[ZP_FACMO]);
        Z[ZP_FACMOH] = rol(f, Z[ZP_FACMOH]);
        Z[ZP_FACHO] = rol(f, Z[ZP_FACHO]);
    }
    f->c = 1;
    a = sbc(f, a, Z[ZP_FACEXP]);
    if (f->c) {
        zero_fac(f);
        return;
    }
    a ^= 0xFF;
    a = adc(f, a, 1);
    Z[ZP_FACEXP] = a;
    carry_into_exponent(f);
}

/* $D8D2: negate first if carry is clear, then normalize. */
static void sign_normalize(cbm_fp *f)
{
    if (!f->c)
        negate_fac(f);
    normalize(f);
}

/* ---- moves ------------------------------------------------------------ */

void cbm_round(cbm_fp *f)                    /* $DC1B */
{
    if (Z[ZP_FACEXP] == 0)
        return;
    Z[ZP_FACOV] = asl(f, Z[ZP_FACOV]);
    if (!f->c)
        return;
    if (inc_mantissa(f))
        return;
    carry_into_exponent(f);                  /* carry is still set */
}

void cbm_movfm(cbm_fp *f, const cbm_packed s)        /* $DBA2 */
{
    Z[ZP_FACLO] = s[4];
    Z[ZP_FACMO] = s[3];
    Z[ZP_FACMOH] = s[2];
    Z[ZP_FACSGN] = s[1];
    Z[ZP_FACHO] = s[1] | 0x80;
    Z[ZP_FACEXP] = s[0];
    Z[ZP_FACOV] = 0;
}

void cbm_movmf(cbm_fp *f, cbm_packed d)              /* $DBD4 */
{
    cbm_round(f);
    d[4] = Z[ZP_FACLO];
    d[3] = Z[ZP_FACMO];
    d[2] = Z[ZP_FACMOH];
    d[1] = (Z[ZP_FACSGN] | 0x7F) & Z[ZP_FACHO];
    d[0] = Z[ZP_FACEXP];
    Z[ZP_FACOV] = 0;
}

void cbm_conupk(cbm_fp *f, const cbm_packed s)       /* $DA8C */
{
    Z[ZP_ARGLO] = s[4];
    Z[ZP_ARGMO] = s[3];
    Z[ZP_ARGMOH] = s[2];
    Z[ZP_ARGSGN] = s[1];
    Z[ZP_ARISGN] = s[1] ^ Z[ZP_FACSGN];
    Z[ZP_ARGHO] = s[1] | 0x80;
    Z[ZP_ARGEXP] = s[0];
}

static void movfa(cbm_fp *f)                 /* $DBFC: FAC = ARG */
{
    Z[ZP_FACSGN] = Z[ZP_ARGSGN];
    for (int x = 5; x >= 1; x--)
        Z[0x60 + x] = Z[0x68 + x];
    Z[ZP_FACOV] = 0;
}

void cbm_push(cbm_fp *f, cbm_saved *s)       /* $CE33 */
{
    s->sgn = Z[ZP_FACSGN];
    cbm_round(f);
    s->m[3] = Z[ZP_FACLO];
    s->m[2] = Z[ZP_FACMO];
    s->m[1] = Z[ZP_FACMOH];
    s->m[0] = Z[ZP_FACHO];
    s->exp = Z[ZP_FACEXP];
}

void cbm_pull_arg(cbm_fp *f, const cbm_saved *s)     /* $CE66 */
{
    Z[ZP_ARGEXP] = s->exp;
    Z[ZP_ARGHO] = s->m[0];
    Z[ZP_ARGMOH] = s->m[1];
    Z[ZP_ARGMO] = s->m[2];
    Z[ZP_ARGLO] = s->m[3];
    Z[ZP_ARGSGN] = s->sgn;
    Z[ZP_ARISGN] = s->sgn ^ Z[ZP_FACSGN];
}

void cbm_load_fac6(cbm_fp *f, const uint8_t v[7])
{
    Z[ZP_FACEXP] = v[0];
    Z[ZP_FACHO] = v[1];
    Z[ZP_FACMOH] = v[2];
    Z[ZP_FACMO] = v[3];
    Z[ZP_FACLO] = v[4];
    Z[ZP_FACSGN] = v[5];
    Z[ZP_FACOV] = v[6];
}

/* ---- add / subtract --------------------------------------------------- */

static void faddt(cbm_fp *f)                 /* $D86A */
{
    uint8_t a, x, y;

    if (Z[ZP_FACEXP] == 0) {
        movfa(f);
        return;
    }
    Z[ZP_OLDOV] = Z[ZP_FACOV];
    x = ZP_ARGEXP;
    a = Z[ZP_ARGEXP];
    y = a;
    if (a == 0)
        return;
    f->c = 1;
    a = sbc(f, a, Z[ZP_FACEXP]);
    if (a == 0)
        goto aligned;
    if (!f->c) {                             /* ARG smaller: shift ARG */
        Z[ZP_FACOV] = 0;
    } else {                                 /* FAC smaller: shift FAC */
        Z[ZP_FACEXP] = y;
        Z[ZP_FACSGN] = Z[ZP_ARGSGN];
        a ^= 0xFF;
        a = adc(f, a, 0);
        Z[ZP_OLDOV] = 0;
        x = ZP_FACEXP;
    }
    f->c = a >= 0xF9;
    if ((uint8_t)(a - 0xF9) & 0x80) {
        a = shift_right(f, x, a, 0);
    } else {
        y = a;
        a = Z[ZP_FACOV];
        Z[x + 1] = lsr(f, Z[x + 1]);
        a = shift_bits(f, x, a, y, 1);
    }
aligned:
    if (Z[ZP_ARISGN] & 0x80) {               /* signs differ: subtract */
        uint8_t yy = (x == ZP_ARGEXP) ? ZP_FACEXP : ZP_ARGEXP;
        f->c = 1;
        a ^= 0xFF;
        a = adc(f, a, Z[ZP_OLDOV]);
        Z[ZP_FACOV] = a;
        Z[ZP_FACLO] = sbc(f, Z[yy + 4], Z[x + 4]);
        Z[ZP_FACMO] = sbc(f, Z[yy + 3], Z[x + 3]);
        Z[ZP_FACMOH] = sbc(f, Z[yy + 2], Z[x + 2]);
        Z[ZP_FACHO] = sbc(f, Z[yy + 1], Z[x + 1]);
        if (!f->c)
            negate_fac(f);
        normalize(f);
        return;
    }
    a = adc(f, a, Z[ZP_OLDOV]);              /* signs equal: add */
    Z[ZP_FACOV] = a;
    Z[ZP_FACLO] = adc(f, Z[ZP_FACLO], Z[ZP_ARGLO]);
    Z[ZP_FACMO] = adc(f, Z[ZP_FACMO], Z[ZP_ARGMO]);
    Z[ZP_FACMOH] = adc(f, Z[ZP_FACMOH], Z[ZP_ARGMOH]);
    Z[ZP_FACHO] = adc(f, Z[ZP_FACHO], Z[ZP_ARGHO]);
    carry_into_exponent(f);
}

static void fsubt(cbm_fp *f)                 /* $D853 */
{
    Z[ZP_FACSGN] ^= 0xFF;
    Z[ZP_ARISGN] = Z[ZP_FACSGN] ^ Z[ZP_ARGSGN];
    faddt(f);
}

/* ---- multiply / divide ------------------------------------------------ */

/* $DAB7: combine exponents. Returns 0 if the result underflowed to zero
 * (the ROM drops its caller's return address and returns zero). */
static int muldiv(cbm_fp *f)
{
    uint8_t a = Z[ZP_ARGEXP];
    if (a == 0) {
        zero_fac(f);
        return 0;
    }
    f->c = 0;
    a = adc(f, a, Z[ZP_FACEXP]);
    if (!f->c) {
        if (!(a & 0x80)) {
            zero_fac(f);
            return 0;
        }
    } else {
        if (a & 0x80)
            fail(f, CBM_ERR_OVERFLOW);
        f->c = 0;
    }
    a = adc(f, a, 0x80);
    Z[ZP_FACEXP] = a;
    if (a == 0) {
        Z[ZP_FACSGN] = 0;                    /* $D8FB, then carries on */
        return 1;
    }
    Z[ZP_FACSGN] = Z[ZP_ARISGN];
    return 1;
}

/* $DA59/$DA5E: one multiplier byte. */
static void mult_byte(cbm_fp *f, uint8_t a, int always_bits)
{
    if (!always_bits && a == 0) {
        shift_right(f, ZP_RES - 1, a, 1);
        return;
    }
    a = lsr(f, a);
    a |= 0x80;
    do {
        uint8_t y = a;
        if (f->c) {
            f->c = 0;
            Z[0x29] = adc(f, Z[0x29], Z[ZP_ARGLO]);
            Z[0x28] = adc(f, Z[0x28], Z[ZP_ARGMO]);
            Z[0x27] = adc(f, Z[0x27], Z[ZP_ARGMOH]);
            Z[0x26] = adc(f, Z[0x26], Z[ZP_ARGHO]);
        }
        Z[0x26] = ror(f, Z[0x26]);
        Z[0x27] = ror(f, Z[0x27]);
        Z[0x28] = ror(f, Z[0x28]);
        Z[0x29] = ror(f, Z[0x29]);
        Z[ZP_FACOV] = ror(f, Z[ZP_FACOV]);
        a = lsr(f, y);
    } while (a != 0);
}

static void res_to_fac(cbm_fp *f)            /* $DB8F */
{
    Z[ZP_FACHO] = Z[0x26];
    Z[ZP_FACMOH] = Z[0x27];
    Z[ZP_FACMO] = Z[0x28];
    Z[ZP_FACLO] = Z[0x29];
    normalize(f);
}

static void fmultt(cbm_fp *f)                /* $DA2B */
{
    if (Z[ZP_FACEXP] == 0)
        return;
    if (!muldiv(f))
        return;
    Z[0x26] = Z[0x27] = Z[0x28] = Z[0x29] = 0;
    mult_byte(f, Z[ZP_FACOV], 0);
    mult_byte(f, Z[ZP_FACLO], 0);
    mult_byte(f, Z[ZP_FACMO], 0);
    mult_byte(f, Z[ZP_FACMOH], 0);
    mult_byte(f, Z[ZP_FACHO], 1);
    res_to_fac(f);
}

static void fdivt(cbm_fp *f)                 /* $DB12 */
{
    uint8_t a, x, saved_c;

    if (Z[ZP_FACEXP] == 0)
        fail(f, CBM_ERR_DIVZERO);
    cbm_round(f);
    f->c = 1;
    a = sbc(f, 0, Z[ZP_FACEXP]);
    Z[ZP_FACEXP] = a;
    if (!muldiv(f))
        return;
    if (++Z[ZP_FACEXP] == 0)
        fail(f, CBM_ERR_OVERFLOW);
    x = 0xFC;
    a = 1;
compare:
    f->c = Z[ZP_ARGHO] >= Z[ZP_FACHO];
    if (Z[ZP_ARGHO] == Z[ZP_FACHO]) {
        f->c = Z[ZP_ARGMOH] >= Z[ZP_FACMOH];
        if (Z[ZP_ARGMOH] == Z[ZP_FACMOH]) {
            f->c = Z[ZP_ARGMO] >= Z[ZP_FACMO];
            if (Z[ZP_ARGMO] == Z[ZP_FACMO])
                f->c = Z[ZP_ARGLO] >= Z[ZP_FACLO];
        }
    }
quotient_bit:
    saved_c = f->c;                          /* PHP */
    a = rol(f, a);
    if (f->c) {
        x++;
        Z[(uint8_t)(0x29 + x)] = a;
        if (x == 0) {
            a = 0x40;
        } else if (!(x & 0x80)) {
            a = (uint8_t)(a << 6);
            Z[ZP_FACOV] = a;
            f->c = saved_c;                  /* PLP */
            res_to_fac(f);
            return;
        } else {
            a = 1;
        }
    }
    f->c = saved_c;                          /* PLP */
    if (f->c) {
        uint8_t y = a;
        Z[ZP_ARGLO] = sbc(f, Z[ZP_ARGLO], Z[ZP_FACLO]);
        Z[ZP_ARGMO] = sbc(f, Z[ZP_ARGMO], Z[ZP_FACMO]);
        Z[ZP_ARGMOH] = sbc(f, Z[ZP_ARGMOH], Z[ZP_FACMOH]);
        Z[ZP_ARGHO] = sbc(f, Z[ZP_ARGHO], Z[ZP_FACHO]);
        a = y;
    }
    Z[ZP_ARGLO] = asl(f, Z[ZP_ARGLO]);
    Z[ZP_ARGMO] = rol(f, Z[ZP_ARGMO]);
    Z[ZP_ARGMOH] = rol(f, Z[ZP_ARGMOH]);
    Z[ZP_ARGHO] = rol(f, Z[ZP_ARGHO]);
    if (f->c)
        goto quotient_bit;
    if (Z[ZP_ARGHO] & 0x80)
        goto compare;
    goto quotient_bit;
}

/* ---- public arithmetic wrappers ---------------------------------------- */

#define GUARDED(body)                         \
    do {                                      \
        jmp_buf jb, *prev = err_jmp;          \
        f->err = 0;                           \
        err_jmp = &jb;                        \
        if (!setjmp(jb)) { body; }            \
        err_jmp = prev;                       \
        return f->err;                        \
    } while (0)

int cbm_faddt(cbm_fp *f) { GUARDED(faddt(f)); }
int cbm_fsubt(cbm_fp *f) { GUARDED(fsubt(f)); }
int cbm_fmultt(cbm_fp *f) { GUARDED(fmultt(f)); }
int cbm_fdivt(cbm_fp *f) { GUARDED(fdivt(f)); }
int cbm_fadd(cbm_fp *f, const cbm_packed m) { GUARDED(cbm_conupk(f, m); faddt(f)); }
int cbm_fsub(cbm_fp *f, const cbm_packed m) { GUARDED(cbm_conupk(f, m); fsubt(f)); }
int cbm_fmult(cbm_fp *f, const cbm_packed m) { GUARDED(cbm_conupk(f, m); fmultt(f)); }
int cbm_fdiv(cbm_fp *f, const cbm_packed m) { GUARDED(cbm_conupk(f, m); fdivt(f)); }

/* ---- compare, sign, INT ------------------------------------------------ */

uint8_t cbm_sign(cbm_fp *f)                  /* $DC2B */
{
    if (Z[ZP_FACEXP] == 0)
        return 0;
    return (Z[ZP_FACSGN] & 0x80) ? 0xFF : 0x01;
}

uint8_t cbm_fcomp(cbm_fp *f, const cbm_packed m)     /* $DC5B */
{
    uint8_t a;
    if (m[0] == 0)
        return cbm_sign(f);
    if ((m[1] ^ Z[ZP_FACSGN]) & 0x80)
        return (Z[ZP_FACSGN] & 0x80) ? 0xFF : 0x01;
    if (m[0] != Z[ZP_FACEXP]) {
        f->c = m[0] >= Z[ZP_FACEXP];
    } else if ((uint8_t)(m[1] | 0x80) != Z[ZP_FACHO]) {
        f->c = (uint8_t)(m[1] | 0x80) >= Z[ZP_FACHO];
    } else if (m[2] != Z[ZP_FACMOH]) {
        f->c = m[2] >= Z[ZP_FACMOH];
    } else if (m[3] != Z[ZP_FACMO]) {
        f->c = m[3] >= Z[ZP_FACMO];
    } else {
        f->c = 0x7F >= Z[ZP_FACOV];
        if (sbc(f, m[4], Z[ZP_FACLO]) == 0)
            return 0;
    }
    a = Z[ZP_FACSGN];
    if (f->c)
        a ^= 0xFF;
    return (a & 0x80) ? 0xFF : 0x01;
}

void cbm_qint(cbm_fp *f)                     /* $DC9B */
{
    uint8_t a = Z[ZP_FACEXP];
    if (a == 0) {
        Z[ZP_FACHO] = Z[ZP_FACMOH] = Z[ZP_FACMO] = Z[ZP_FACLO] = 0;
        f->y = 0;
        return;
    }
    f->c = 1;
    a = sbc(f, a, 0xA0);
    if (Z[ZP_FACSGN] & 0x80) {
        uint8_t x = a;
        Z[ZP_BITS] = 0xFF;
        complement_mantissa(f);
        a = x;
    }
    f->c = a >= 0xF9;
    if ((uint8_t)(a - 0xF9) & 0x80) {
        shift_right(f, ZP_FACEXP, a, 0);
        Z[ZP_BITS] = f->y;
        return;
    }
    uint8_t y = a;
    a = Z[ZP_FACSGN] & 0x80;
    Z[ZP_FACHO] = lsr(f, Z[ZP_FACHO]);
    a |= Z[ZP_FACHO];
    Z[ZP_FACHO] = a;
    shift_bits(f, ZP_FACEXP, a, y, 1);
    Z[ZP_BITS] = f->y;
}

void cbm_int(cbm_fp *f)                      /* $DCCC */
{
    if (Z[ZP_FACEXP] >= 0xA0)
        return;
    cbm_qint(f);
    uint8_t y = f->y;
    Z[ZP_FACOV] = y;
    uint8_t a = Z[ZP_FACSGN];
    Z[ZP_FACSGN] = y;
    a ^= 0x80;
    rol(f, a);
    Z[ZP_FACEXP] = 0xA0;
    Z[0x07] = Z[ZP_FACLO];
    sign_normalize(f);
}

/* ---- RND --------------------------------------------------------------- */

static const cbm_packed RMULZC = {0x98, 0x35, 0x44, 0x7A, 0x00};
static const cbm_packed RADDZC = {0x68, 0x28, 0xB1, 0x46, 0x00};

void cbm_rnd_pos(cbm_fp *f)                  /* $E0BB */
{
    uint8_t t;
    cbm_movfm(f, &Z[ZP_RNDX]);
    cbm_fmult(f, RMULZC);
    cbm_fadd(f, RADDZC);
    t = Z[ZP_FACLO]; Z[ZP_FACLO] = Z[ZP_FACHO]; Z[ZP_FACHO] = t;
    t = Z[ZP_FACMOH]; Z[ZP_FACMOH] = Z[ZP_FACMO]; Z[ZP_FACMO] = t;
    Z[ZP_FACSGN] = 0;
    Z[ZP_FACOV] = Z[ZP_FACEXP];
    Z[ZP_FACEXP] = 0x80;
    normalize(f);
    cbm_movmf(f, &Z[ZP_RNDX]);
}

/* ---- conversions ------------------------------------------------------- */

void cbm_from_int16(cbm_fp *f, int v)        /* $D391 GIVAYF */
{
    uint16_t u = (uint16_t)v;
    Z[ZP_FACHO] = (uint8_t)(u >> 8);
    Z[ZP_FACMOH] = (uint8_t)u;
    f->c = ((uint8_t)(Z[ZP_FACHO] ^ 0xFF)) >> 7;
    Z[ZP_FACLO] = 0;
    Z[ZP_FACMO] = 0;
    Z[ZP_FACEXP] = 0x90;
    Z[ZP_FACOV] = 0;
    Z[ZP_FACSGN] = 0;
    sign_normalize(f);
}

int cbm_to_int16(cbm_fp *f)
{
    cbm_fp t = *f;
    cbm_qint(&t);
    return (int16_t)((t.zp[ZP_FACMO] << 8) | t.zp[ZP_FACLO]);
}

double cbm_fac_double(const cbm_fp *f)
{
    const uint8_t *z = f->zp;
    if (z[ZP_FACEXP] == 0)
        return 0.0;
    double m = ((double)z[ZP_FACHO] * 16777216.0 + z[ZP_FACMOH] * 65536.0 +
                z[ZP_FACMO] * 256.0 + z[ZP_FACLO]) / 4294967296.0;
    int e = z[ZP_FACEXP] - 128;
    while (e > 0) { m *= 2; e--; }
    while (e < 0) { m /= 2; e++; }
    return (z[ZP_FACSGN] & 0x80) ? -m : m;
}

void cbm_fp_init(cbm_fp *f)
{
    static const cbm_packed seed = {0x80, 0x4F, 0xC7, 0x52, 0x58};
    memset(f, 0, sizeof *f);
    memcpy(&f->zp[ZP_RNDX], seed, 5);
}
