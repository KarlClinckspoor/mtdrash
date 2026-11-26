"""Pull the seven songs out of DRASH1 and write each one as a MIDI file, a
register-write list (for rendering through the VIC synth) and a note list.

The player ($3F03, see src/core/machine.c music()) runs once per jiffy. Each
song is ONE byte stream of (duration, register value) pairs shared by the
three voices: every jiffy, voices $900C, $900B, $900A in that order take the
next pair if their counter has run out. A note sounds for `duration`
jiffies, then the register is zeroed for one jiffy. Duration 0 ends the song
(it then loops). So the voices are only separable by running the player.

Output contains Sierra's music: it goes to play/ (git-ignored), never commit.

Usage: python3 tools/extract_music.py orig/Escape_from_Mount_Drash.d64 play/music
"""
import json
import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from extract_data import d64_files  # noqa: E402

CPU_HZ = 1022727                     # NTSC
JIFFY = 17045                        # cycles per jiffy (NTSC, VIA timer)
SPEED = {0: 4, 1: 3, 2: 2}           # $900A bass, $900B alto, $900C soprano
NAMES = ["C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"]
VOICE = {2: "soprano ($900C)", 1: "alto ($900B)", 0: "bass ($900A)"}


def freq(reg, val):
    a = (~val) & 127 or 128
    return CPU_HZ / (16 * (a << SPEED[reg]))


def midi_note(reg, val):
    f = freq(reg, val)
    m = 69 + 12 * math.log2(f / 440)
    # The game's pitch table runs sharp (most notes +0.1 to +0.5 semitone),
    # so round a little low: $E3 on the soprano (+0.50 above C#5) is a C#.
    n = math.floor(m + 0.45)
    return n, m - n, f


def name(n):
    return f"{NAMES[n % 12]}{n // 12 - 1}"


def play(mem, base, pf):
    """Run the player on song pf until it ends. Returns per-voice note lists
    [(start_jiffy, dur, val)] and the register writes [(jiffy, reg, val)]."""
    ptr = mem(0x3F63 + pf) | mem(0x3F73 + pf) << 8
    start = ptr
    cnt = [0, 0, 0]
    notes = {0: [], 1: [], 2: []}
    writes = []
    j = 0
    while True:
        for v in (2, 1, 0):
            if cnt[v]:
                cnt[v] -= 1
                if cnt[v] == 0:
                    writes.append((j, v, 0))
                continue
            dur = mem(ptr)
            ptr += 1
            if dur == 0:
                return start, ptr, j, notes, writes
            val = mem(ptr)
            ptr += 1
            cnt[v] = dur
            writes.append((j, v, val))
            notes[v].append((j, dur, val))
        j += 1


def vlq(n):
    out = [n & 0x7F]
    n >>= 7
    while n:
        out.insert(0, 0x80 | (n & 0x7F))
        n >>= 7
    return bytes(out)


def write_midi(path, notes, loops=1, length=0):
    """Type-1 MIDI: one track per voice, 60 ticks per quarter at 60 jiffies
    per quarter (tempo 1 s per quarter), so one tick = one jiffy."""
    tpq = 60
    tracks = []
    tempo = b"\x00\xff\x51\x03" + (1000000).to_bytes(3, "big")
    for ch, v in enumerate((2, 1, 0)):
        ev = []
        for k in range(loops):
            off = k * length
            for (t, d, val) in notes[v]:
                if not val & 0x80:
                    continue           # rest (bit 7 clear: voice off)
                n, _, _ = midi_note(v, val)
                ev.append((off + t, 1, 0x90 | ch, n, 90))
                ev.append((off + t + d, 0, 0x80 | ch, n, 0))
        ev.sort()
        data = bytearray(tempo if ch == 0 else b"")
        nm = VOICE[v].encode()
        data += b"\x00\xff\x03" + vlq(len(nm)) + nm
        data += b"\x00" + bytes([0xC0 | ch, 80])   # square lead
        last = 0
        for (t, _, st, n, vel) in ev:
            data += vlq(t - last) + bytes([st, n, vel])
            last = t
        data += b"\x00\xff\x2f\x00"
        tracks.append(b"MTrk" + struct.pack(">I", len(data)) + bytes(data))
    with open(path, "wb") as f:
        f.write(b"MThd" + struct.pack(">IHHH", 6, 1, len(tracks), tpq))
        for t in tracks:
            f.write(t)


def main(d64, outdir):
    d1 = d64_files(d64)["DRASH1"]
    base = d1[0] | d1[1] << 8
    body = d1[2:]

    def mem(a):
        return body[a - base]

    os.makedirs(outdir, exist_ok=True)
    summary = []
    for pf in range(1, 8):
        start, end, length, notes, writes = play(mem, base, pf)
        stem = os.path.join(outdir, f"song{pf}")
        write_midi(stem + ".mid", notes, loops=1, length=length)
        with open(stem + ".writes.json", "w") as f:
            json.dump({"jiffy_cycles": JIFFY, "cpu_hz": CPU_HZ, "length": length,
                       "writes": writes}, f)
        with open(stem + ".notes.txt", "w") as f:
            f.write(f"song {pf}: ${start:04X}-${end - 1:04X}, {length} jiffies "
                    f"({length * JIFFY / CPU_HZ:.1f} s)\n")
            for v in (2, 1, 0):
                f.write(f"\n{VOICE[v]}: {len(notes[v])} events\n")
                for (t, d, val) in notes[v]:
                    if val & 0x80:
                        n, c, fr = midi_note(v, val)
                        f.write(f"  {t:5d} {d:3d}  ${val:02X}  {name(n):4s} {c:+.2f}  {fr:7.1f} Hz\n")
                    else:
                        f.write(f"  {t:5d} {d:3d}  ${val:02X}  rest\n")
        summary.append((pf, start, end, length, {v: len(notes[v]) for v in notes}))
        print(f"song {pf}: ${start:04X}-${end - 1:04X} {length:5d} jiffies "
              f"({length * JIFFY / CPU_HZ:5.1f} s)  notes S/A/B "
              f"{len(notes[2])}/{len(notes[1])}/{len(notes[0])}")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
