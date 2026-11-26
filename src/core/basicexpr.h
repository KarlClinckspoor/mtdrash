/*
 * Helpers that evaluate BASIC expressions the way the interpreter does:
 * a binary operator rounds and saves the left operand (cbm_push), evaluates
 * the right operand into FAC, then loads the saved value into ARG and runs
 * the operator routine with FAC = left OP right.
 */
#ifndef BASICEXPR_H
#define BASICEXPR_H

#include "cbmfloat.h"
#include "literals.h"

/* FAC = RND(1) */
static inline void bx_rnd(cbm_fp *f) { cbm_rnd_pos(f); }

/* FAC = literal (as parsed) */
static inline void bx_lit(cbm_fp *f, const uint8_t lit[7]) { cbm_load_fac6(f, lit); }

/* FAC = integer-valued variable */
static inline void bx_ivar(cbm_fp *f, int v) { cbm_from_int16(f, v); }

/* FAC = FAC * literal, FAC + literal, ... (left operand already in FAC) */
#define BX_BINOP_LIT(f, opfn, lit) do {          \
        cbm_saved s_;                            \
        cbm_push((f), &s_);                      \
        bx_lit((f), (lit));                      \
        cbm_pull_arg((f), &s_);                  \
        opfn(f);                                 \
    } while (0)

#define BX_BINOP_IVAR(f, opfn, v) do {           \
        cbm_saved s_;                            \
        cbm_push((f), &s_);                      \
        bx_ivar((f), (v));                       \
        cbm_pull_arg((f), &s_);                  \
        opfn(f);                                 \
    } while (0)

/* Relational operators. The left operand is in FAC; the right operand is
 * loaded, then the ROM compares FAC (right) with the packed left operand.
 * cbm_fcomp returns sign(right - left). */
static inline uint8_t bx_cmp_finish(cbm_fp *f, const cbm_saved *left)
{
    cbm_packed m;
    cbm_pull_arg(f, left);
    m[0] = f->zp[ZP_ARGEXP];
    m[1] = (f->zp[ZP_ARGSGN] | 0x7F) & f->zp[ZP_ARGHO];
    m[2] = f->zp[ZP_ARGMOH];
    m[3] = f->zp[ZP_ARGMO];
    m[4] = f->zp[ZP_ARGLO];
    return cbm_fcomp(f, m);
}

/* left > literal */
static inline int bx_gt_lit(cbm_fp *f, const uint8_t lit[7])
{
    cbm_saved s;
    cbm_push(f, &s);
    bx_lit(f, lit);
    return bx_cmp_finish(f, &s) == 0xFF;
}

/* left > integer variable */
static inline int bx_gt_ivar(cbm_fp *f, int v)
{
    cbm_saved s;
    cbm_push(f, &s);
    bx_ivar(f, v);
    return bx_cmp_finish(f, &s) == 0xFF;
}

/* INT(FAC) as a C int (the value is known to be small) */
static inline int bx_int(cbm_fp *f)
{
    cbm_int(f);
    return cbm_to_int16(f);
}

#endif
