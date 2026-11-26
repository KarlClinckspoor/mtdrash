/* ctypes entry point for tests/test_cbmfloat.py: run one float operation on
 * a zero-page image, the same way the ROM oracle does. */
#include <string.h>
#include "../src/core/cbmfloat.h"

enum { OP_FADD, OP_FSUB, OP_FMULT, OP_FDIV, OP_FCOMP, OP_INT, OP_QINT,
       OP_MOVMF, OP_RND, OP_FADDT, OP_FSUBT, OP_FMULTT, OP_FDIVT, OP_GIVAYF };

/* zp: 256-byte image, updated in place. mem: 5-byte packed operand (also the
 * destination for OP_MOVMF). Returns err (ops) or the FCOMP result. */
int shim_op(int op, unsigned char *zp, unsigned char *mem, int a, int y)
{
    cbm_fp f;
    int r = 0;
    memset(&f, 0, sizeof f);
    memcpy(f.zp, zp, 256);
    switch (op) {
    case OP_FADD: r = cbm_fadd(&f, mem); break;
    case OP_FSUB: r = cbm_fsub(&f, mem); break;
    case OP_FMULT: r = cbm_fmult(&f, mem); break;
    case OP_FDIV: r = cbm_fdiv(&f, mem); break;
    case OP_FCOMP: r = cbm_fcomp(&f, mem); break;
    case OP_INT: cbm_int(&f); break;
    case OP_QINT: cbm_qint(&f); break;
    case OP_MOVMF: cbm_movmf(&f, mem); break;
    case OP_RND: cbm_rnd_pos(&f); break;
    case OP_FADDT: r = cbm_faddt(&f); break;
    case OP_FSUBT: r = cbm_fsubt(&f); break;
    case OP_FMULTT: r = cbm_fmultt(&f); break;
    case OP_FDIVT: r = cbm_fdivt(&f); break;
    case OP_GIVAYF: cbm_from_int16(&f, (a << 8) | y); break;
    }
    memcpy(zp, f.zp, 256);
    return r;
}
