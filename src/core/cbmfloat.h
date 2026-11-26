/*
 * Commodore BASIC V2 floating-point model.
 *
 * A byte-level model of the BASIC float accumulator (FAC), argument register
 * (ARG) and the rounding byte, so that arithmetic, RND, INT and comparisons
 * give exactly the bits the VIC-20 ROM gives. The state lives in a small
 * "zero page" image at the same offsets the ROM uses, which keeps the model
 * easy to compare with the ROM in tests.
 *
 * Packed 5-byte memory format: exponent (0 = zero, bias 128), then 4 mantissa
 * bytes, big-endian, with the sign in bit 7 of the first mantissa byte.
 */
#ifndef CBMFLOAT_H
#define CBMFLOAT_H

#include <stdint.h>

typedef uint8_t cbm_packed[5];

enum {
    CBM_OK = 0,
    CBM_ERR_OVERFLOW = 15,     /* ?OVERFLOW ERROR */
    CBM_ERR_DIVZERO = 20,      /* ?DIVISION BY ZERO ERROR */
};

/* zero-page offsets used by the ROM float routines */
enum {
    ZP_RES = 0x26,             /* $26-$29 multiply/divide result */
    ZP_OLDOV = 0x56,
    ZP_FACEXP = 0x61, ZP_FACHO, ZP_FACMOH, ZP_FACMO, ZP_FACLO, ZP_FACSGN,
    ZP_BITS = 0x68,
    ZP_ARGEXP = 0x69, ZP_ARGHO, ZP_ARGMOH, ZP_ARGMO, ZP_ARGLO, ZP_ARGSGN,
    ZP_ARISGN = 0x6F,
    ZP_FACOV = 0x70,
    ZP_RNDX = 0x8B,            /* $8B-$8F RND seed, packed */
};

typedef struct {
    uint8_t zp[256];
    uint8_t c;                 /* 6502 carry, carried between routines like the ROM */
    uint8_t y;                 /* Y register on exit from the shift routines */
    int err;
} cbm_fp;

/* Power-on state: RND seed 80 4F C7 52 58, everything else zero. */
void cbm_fp_init(cbm_fp *f);

/* FAC <-> packed memory */
void cbm_movfm(cbm_fp *f, const cbm_packed src);     /* FAC = mem          ($DBA2) */
void cbm_movmf(cbm_fp *f, cbm_packed dst);           /* mem = round(FAC)   ($DBD4) */
void cbm_conupk(cbm_fp *f, const cbm_packed src);    /* ARG = mem          ($DA8C) */
void cbm_round(cbm_fp *f);                           /*                    ($DC1B) */

/* Arithmetic with a packed operand: FAC = mem OP FAC */
int cbm_fadd(cbm_fp *f, const cbm_packed m);         /* ($D867) */
int cbm_fsub(cbm_fp *f, const cbm_packed m);         /* mem - FAC ($D850) */
int cbm_fmult(cbm_fp *f, const cbm_packed m);        /* ($DA28) */
int cbm_fdiv(cbm_fp *f, const cbm_packed m);         /* mem / FAC ($DB0F) */

/* Arithmetic with ARG already loaded (expression evaluator form): FAC = ARG OP FAC */
int cbm_faddt(cbm_fp *f);                            /* ($D86A) */
int cbm_fsubt(cbm_fp *f);                            /* ($D853) */
int cbm_fmultt(cbm_fp *f);                           /* ($DA2B) */
int cbm_fdivt(cbm_fp *f);                            /* ($DB12) */

/* Returns 0 if FAC == mem, 1 if FAC > mem, 0xFF if FAC < mem. ($DC5B) */
uint8_t cbm_fcomp(cbm_fp *f, const cbm_packed m);
uint8_t cbm_sign(cbm_fp *f);                         /* ($DC2B) */
void cbm_qint(cbm_fp *f);                            /* ($DC9B) */
void cbm_int(cbm_fp *f);                             /* INT() ($DCCC) */

/* RND(x) for x > 0: FAC and the seed at ZP_RNDX are updated. ($E094) */
void cbm_rnd_pos(cbm_fp *f);

/* Expression-evaluator helpers (the way FRMEVL passes operands):
 * push: round FAC and save it; pull: load the saved value into ARG. */
typedef struct { uint8_t exp, m[4], sgn; } cbm_saved;
void cbm_push(cbm_fp *f, cbm_saved *s);
void cbm_pull_arg(cbm_fp *f, const cbm_saved *s);

/* Load a full FAC state (exp, 4 mantissa bytes, sign, rounding byte), as left
 * by FIN when BASIC parses a numeric literal. */
void cbm_load_fac6(cbm_fp *f, const uint8_t fac6[7]);

/* Small conversions for integer values (exact). */
void cbm_from_int16(cbm_fp *f, int v);               /* GIVAYF-style, FAC = v */
int cbm_to_int16(cbm_fp *f);                         /* truncating, for small values */
double cbm_fac_double(const cbm_fp *f);              /* for debugging */

#endif
