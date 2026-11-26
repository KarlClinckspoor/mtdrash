"""Decode Commodore BASIC V2 variables and arrays from a memory image."""
import struct


def cbm_float(b):
    """5-byte Commodore float (exponent, 4 mantissa bytes, sign in bit 7 of byte 1)."""
    exp = b[0]
    if exp == 0:
        return 0.0
    mant = ((b[1] | 0x80) << 24) | (b[2] << 16) | (b[3] << 8) | b[4]
    v = mant / float(1 << 32) * 2.0 ** (exp - 128)
    return -v if b[1] & 0x80 else v


def var_name(c1, c2):
    name = chr(c1 & 0x7F) + (chr(c2 & 0x7F) if c2 & 0x7F else "")
    if c1 & 0x80 and c2 & 0x80:
        return name + "%"
    if c2 & 0x80:
        return name + "$"
    if c1 & 0x80:
        return "FN" + name
    return name


class BasicMemory:
    """`mem` is a callable (start, end) -> bytes, e.g. Vice.mem_get."""

    def __init__(self, mem):
        z = mem(0x2B, 0x34)
        self.txttab, self.vartab, self.arytab, self.strend, self.fretop = struct.unpack("<HHHHH", z)
        self.mem = mem

    def simple_vars(self):
        out = {}
        if self.arytab > self.vartab:
            raw = self.mem(self.vartab, self.arytab - 1)
            for i in range(0, len(raw), 7):
                e = raw[i:i + 7]
                n = var_name(e[0], e[1])
                if n.endswith("%"):
                    out[n] = struct.unpack(">h", e[2:4])[0]
                elif n.endswith("$"):
                    out[n] = ("str", e[2], e[3] | e[4] << 8)
                elif not n.startswith("FN"):
                    out[n] = cbm_float(e[2:7])
        return out

    def arrays(self):
        out = {}
        a = self.arytab
        while a < self.strend:
            hdr = self.mem(a, a + 4)
            n = var_name(hdr[0], hdr[1])
            size = hdr[2] | hdr[3] << 8
            ndim = hdr[4]
            dims_raw = self.mem(a + 5, a + 5 + 2 * ndim - 1)
            # dimensions are stored last-subscript first, big-endian
            dims = [struct.unpack(">H", dims_raw[2 * i:2 * i + 2])[0] for i in range(ndim)][::-1]
            data = self.mem(a + 5 + 2 * ndim, a + size - 1)
            esz = 2 if n.endswith("%") else (3 if n.endswith("$") else 5)
            vals = []
            for i in range(0, len(data) - esz + 1, esz):
                e = data[i:i + esz]
                if esz == 2:
                    vals.append(struct.unpack(">h", e)[0])
                elif esz == 5:
                    vals.append(cbm_float(e))
                else:
                    vals.append(("str", e[0], e[1] | e[2] << 8))
            out[n] = (dims, vals)   # first subscript varies fastest
            a += size
        return out


def index2(dims, i, j):
    """Flat index of element (i, j) of a 2-D array with the given dims."""
    return i + j * dims[0]
