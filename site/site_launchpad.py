# SPDX-License-Identifier: GPL-3.0-only
"""The Ableton Link + Launchpad X pages (webapp/launchpad/): Link and jank, and a Novation Launchpad X that plays and edits the FM-1 through its USB host. A tab of its own, as
dn2-wishes' controller pages are: one page a part, each with the shared header (the Launchpad tab current) and its own row of
links under it (nav.manual).

The text lives in site/launchpad/<part>.html (HTML fragments: each part a <section>); a line <!--@lp NAME--> there is a Launchpad
drawing from site/launchpad_lp.py. make_site.py (launchpad_site) writes the pages; an unknown drawing fails loudly."""
import re
from pathlib import Path

import launchpad_lp

HERE = Path(__file__).resolve().parent
FRAGMENTS = HERE / "launchpad"

# (output file, fragment, sub-navigation label, page title): the first is the tab's front page
PARTS = (
    ("index.html", "about", "About", "Ableton Link + Launchpad X"),
    ("link.html", "link", "Ableton Link and jank", "Ableton Link + Launchpad X · Ableton Link and jank"),
    ("buttons.html", "buttons", "Launchpad X", "Ableton Link + Launchpad X · Launchpad X"),
    ("setup.html", "setup", "Launchpad setup", "Ableton Link + Launchpad X · Launchpad setup"),
    ("hardware.html", "hardware", "Hardware", "Ableton Link + Launchpad X · Hardware"),
)

STYLE = """nav.manual { display: flex; flex-wrap: wrap; justify-content: flex-end; gap: 6px 14px; font-size: 14px; margin: 0 0 var(--sp-3); }
nav.manual a { color: var(--accent-text); text-decoration: none; } nav.manual a:hover { text-decoration: underline; }
nav.manual a[aria-current="page"] { color: var(--ink); font-weight: 600; text-decoration: underline; text-underline-offset: 3px; }
table.map td:first-child { white-space: nowrap; }
/* About: Link + jank and the Launchpad side by side, equal; one column on a narrow screen */
div.pair { display: grid; grid-template-columns: 1fr 1fr; gap: var(--sp-4); align-items: start; }
@media (max-width: 760px) { div.pair { grid-template-columns: 1fr; } }
div.pair h2 { margin-top: 0; }
div.pair .lp-wrap { zoom: 0.62; }
img.board { display: block; width: 100%; max-width: 320px; height: auto; margin: var(--sp-2) 0; }   /* the XIAO: Seeed's picture, as on jank's site */
div.pair ul.lp-legend { display: none; }   /* About shows the drawing alone; the Launchpad page keeps its legends */
""" + launchpad_lp.css()


def drawing(part: str, name: str) -> str:
    """a Launchpad drawing where a fragment has <!--@lp NAME-->; an unknown name fails loudly"""
    if name not in launchpad_lp.DIAGRAMS:
        raise SystemExit(f"site/launchpad/{part}.html: no Launchpad drawing '{name}' (site/launchpad_lp.py DIAGRAMS)")
    return launchpad_lp.DIAGRAMS[name]()


def fragment(part: str) -> str:
    """a part's text, its leading comments dropped, the drawings in"""
    text = (FRAGMENTS / f"{part}.html").read_text(encoding="utf-8")
    text = re.sub(r"\A(\s*<!--.*?-->\s*)+", "", text, flags=re.S)
    return re.sub(r"<!--@lp (\S+)-->", lambda m: drawing(part, m.group(1)), text)


def subnav(current: str) -> str:
    """the row of links under the site header, the current part marked"""
    links = "".join(f'<a href="{out if out != "index.html" else "./"}"' + (' aria-current="page"' if out == current else "") + f">{label}</a>"
                    for out, _, label, _ in PARTS)
    return f'<nav class="manual" aria-label="The Launchpad pages">{links}</nav>\n'


def pages() -> dict:
    """{file name: (page title, body)} for webapp/launchpad/"""
    return {out: (title, subnav(out) + fragment(part)) for out, part, _, title in PARTS}
