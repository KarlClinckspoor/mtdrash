"""Bundle the front end into one self-contained HTML file.
Usage: python3 tools/build_web.py CORE_JS OUT_HTML
The output contains the game data (via the core) and is for personal use only."""
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def read(*p):
    return open(os.path.join(ROOT, *p), encoding="utf-8").read()


def main(core_js, out):
    html = read("web", "index.html")
    parts = {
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
    print(f"{out}: {len(html) // 1024} KB")


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
