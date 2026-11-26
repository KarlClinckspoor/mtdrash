"""Statement boundaries of the tokenized DRASH2 program.

A statement starts at the beginning of a line, after each ':' outside
quotes, and after THEN when a statement (not a line number) follows. This
matches where the interpreter dispatches statements ($C7ED), so profiler
records and the C translation's ST(k) charges use the same numbering."""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from extract_data import d64_files  # noqa: E402

TOK_THEN, TOK_DATA, TOK_REM = 0xA7, 0x83, 0x8F


def program_lines(prg):
    """Yield (line, address of first text byte, body bytes)."""
    base = prg[0] | prg[1] << 8
    m = prg[2:]
    p = 0
    while True:
        nxt = m[p] | m[p + 1] << 8
        if nxt == 0:
            return
        ln = m[p + 2] | m[p + 3] << 8
        q = p + 4
        while m[q]:
            q += 1
        yield ln, base + p + 4, bytes(m[p + 4:q])
        p = nxt - base


def stmt_starts(body):
    starts = [0]
    inq = False
    i = 0
    while i < len(body):
        c = body[i]
        if c == 0x22:
            inq = not inq
        elif not inq:
            if c in (TOK_DATA, TOK_REM):
                break
            if c == 0x3A:
                starts.append(i + 1)
            elif c == TOK_THEN:
                j = i + 1
                while j < len(body) and body[j] == 0x20:
                    j += 1
                if j < len(body) and not (0x30 <= body[j] <= 0x39):
                    starts.append(j)
        i += 1
    return starts


def stmt_index(starts, off):
    k = 0
    for i, s in enumerate(starts):
        if s <= off:
            k = i
    return k


if __name__ == "__main__":
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from detok import T  # noqa: F401  (token table)
