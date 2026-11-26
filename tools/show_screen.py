"""Print screen dumps from the test runners as text.
Usage: python3 tools/show_screen.py DUMPS.json [GET_INDEX]
Reverse-video cells are shown in brackets-free inverse style: '#' for a
reverse space, lower-case for other reverse characters; graphics as '+'."""
import json
import sys


def cell(code):
    rev = code & 0x80
    c = code & 0x7F
    if c < 0x20:
        ch = chr(c + 0x40)
    elif c < 0x40:
        ch = chr(c)
    else:
        ch = "+"
    if rev:
        ch = "#" if ch == " " else ch.lower()
    return ch


def show(d):
    b = bytes.fromhex(d["screen"])
    print(f"-- GET {d['get']}, line {d['line']}  vars {d.get('vars')}")
    for r in range(23):
        print("|" + "".join(cell(b[r * 22 + c]) for c in range(22)) + "|")


dumps = json.load(open(sys.argv[1]))
want = int(sys.argv[2]) if len(sys.argv) > 2 else None
for d in dumps:
    if want is None or d["get"] == want:
        show(d)
        if want is None:
            break
