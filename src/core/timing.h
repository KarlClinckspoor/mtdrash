/*
 * Execution-time model of the BASIC interpreter, in CPU cycles.
 * Statement costs and per-character costs come from timing_table.h, which
 * tools/make_timing.py generates by profiling the original program on the
 * real ROMs. The interrupt cost is measured separately.
 */
#ifndef TIMING_H
#define TIMING_H

#include <stdint.h>
#include "timing_table.h"

#define T_STMT_DEFAULT 5000      /* statement never seen in the profile */
/* interrupt work per jiffy, measured on the ROMs + DRASH1 in py65: the game's
 * handler and the KERNAL's, idle keyboard vs. a key held (full matrix scan) */
#define T_IRQ_IDLE     400
#define T_IRQ_KEY      1780

/* Calibration against VICE: with the py65-measured costs, games ran a
 * constant 0.25% slower than the original in VICE (every game, 3-28 min).
 * Statement costs are scaled down by 1/T_VICE_SCALE_DIV to remove the bias. */
#define T_VICE_SCALE_DIV 400

static inline long t_stmt(int line, int k, int outcome)
{
    int lo = 0, hi = T_STMT_COUNT - 1, other = -1;
    while (lo <= hi) {                    /* table is sorted by line, stmt, outcome */
        int mid = (lo + hi) / 2;
        const t_stmt_entry *e = &t_stmt_table[mid];
        long key = (long)e->line * 64 + e->stmt;
        long want = (long)line * 64 + k;
        if (key < want) {
            lo = mid + 1;
        } else if (key > want) {
            hi = mid - 1;
        } else {
            for (int j = mid - 2; j <= mid + 2; j++) {
                if (j < 0 || j >= T_STMT_COUNT) continue;
                const t_stmt_entry *f = &t_stmt_table[j];
                if (f->line != line || f->stmt != k) continue;
                if (f->outcome == outcome) return f->cycles;
                other = f->cycles;
            }
            return other >= 0 ? other : T_STMT_DEFAULT;
        }
    }
    return T_STMT_DEFAULT;
}

static inline long t_char(uint8_t c)
{
    if ((c >= 0x20 && c < 0x80) || c >= 0xA0) return T_CH_PRINT;
    if (c == 0x1D) return T_CH_RIGHT;
    if (c == 0x11) return T_CH_DOWN;
    return T_CH_OTHER;
}

#endif
