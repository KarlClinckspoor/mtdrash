"""Bundle the front end into one self-contained HTML file.
Usage: python3 tools/build_web.py CORE_JS OUT_HTML
The output contains the game data (via the core) and is for personal use only."""
import glob
import json
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def read(*p):
    return open(os.path.join(ROOT, *p), encoding="utf-8").read()


KINDS = {
    "walk": "Random keys",
    "bot1": "Bot, fights at random",
    "bot2": "Bot, plays to win",
}


def describe(name, dumps):
    """One-line summary from the VICE dumps of the recording (every 50 GETs)."""
    lv = [int(d["vars"]["LV"]) for d in dumps]
    wins = sum(1 for a, b in zip(lv, lv[1:]) if b < a and a == 15)
    overs = sum(1 for a, b in zip(lv, lv[1:]) if b < a and a != 15)
    minutes = (dumps[-1]["ti"] - dumps[0]["ti"]) / 60.04 / 60 if "ti" in dumps[0] else None
    bits = [f"reaches level {max(lv)}"]
    if wins:
        bits.append(f"wins {wins}x" if wins > 1 else "wins")
    if overs:
        bits.append(f"{overs} game over" + ("s" if overs > 1 else ""))
    if minutes:
        bits.append(f"about {minutes:.0f} min" if minutes >= 1 else "under a minute")
    return ", ".join(bits)


def recordings():
    """Recorded test games with their VICE results, from build/logic."""
    out = []
    for path in sorted(glob.glob(os.path.join(ROOT, "build", "logic", "*.script.json"))):
        name = os.path.basename(path).split(".")[0]
        kind = next((v for k, v in KINDS.items() if name.startswith(k)), None)
        vice = os.path.join(ROOT, "build", "logic", f"{name}.vice.json")
        if not kind or not os.path.exists(vice):
            continue
        keys = json.load(open(path))["keys"]
        out.append({"id": name, "title": f"{kind} ({name})", "desc": describe(name, json.load(open(vice))),
                    "keys": keys})
    return out


def font_b64():
    """The VIC-20 ROM font (build/gen/vicfont.woff) as base64, if built."""
    import base64
    path = os.path.join(ROOT, "build", "gen", "vicfont.woff")
    return base64.b64encode(open(path, "rb").read()).decode() if os.path.exists(path) else ""


def main(core_js, out):
    html = read("web", "index.html")
    recs = recordings()
    parts = {
        "/*REPLAYS*/": json.dumps(recs, separators=(",", ":")),
        "/*THEMES*/": read("web", "themes.css"),
        "/*VICFONT*/": font_b64(),
        "/*VIC_AUDIO*/": read("web", "vic-audio.js"),
        "/*DRASH_CORE*/": open(core_js, encoding="utf-8").read(),
        "/*MAIN*/": read("web", "main.js"),
    }
    for marker, text in parts.items():
        assert "</script" not in text.lower(), f"{marker}: contains </script>"
        assert html.count(marker) == 1, marker
        html = html.replace(marker, text)
    with open(out, "w", encoding="utf-8") as f:
        f.write(html)
    print(f"{out}: {len(html) // 1024} KB, {len(recs)} recorded games")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
