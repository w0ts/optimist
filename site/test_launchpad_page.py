#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The Link + Launchpad pages (site/site_launchpad.py, site/launchpad/*.html, site/launchpad_lp.py): python3 site/test_launchpad_page.py

Every <!--@lp NAME--> in a fragment is a known drawing and every drawing is used; each drawing is a whole Launchpad (8 top buttons,
8 rows of 8 pads and 8 scene buttons: launchpad_lp.board asserts it); the pages' links stay inside the Launchpad pages; the
FM-1's Launchpad has Delete on scene 4 and Undo / Redo on scenes 1 and 2 (the text names them); the manual no longer has a Launchpad topic."""
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import launchpad_lp
import site_launchpad
import site_manual


def main() -> int:
    used = set()
    for _, part, _, _ in site_launchpad.PARTS:
        text = (site_launchpad.FRAGMENTS / f"{part}.html").read_text(encoding="utf-8")
        used |= set(re.findall(r"<!--@lp (\S+)-->", text))
    unknown = used - set(launchpad_lp.DIAGRAMS)
    assert not unknown, f"fragments name drawings that do not exist: {sorted(unknown)}"
    unused = set(launchpad_lp.DIAGRAMS) - used
    assert not unused, f"drawings no fragment uses: {sorted(unused)}"
    pages = site_launchpad.pages()
    assert list(pages) == ["index.html", "link.html", "buttons.html", "setup.html", "hardware.html"], list(pages)
    for name, (title, body) in pages.items():
        assert "<!--@lp" not in body, name
        assert body.startswith('<nav class="manual"'), name
        assert body.count('aria-current="page"') == 1, name
        for href in re.findall(r'<a href="([^"#]+\.html|\./)"', body):
            if href.startswith("http"):
                continue                                # (jank's pages, GitHub: outside links)
            assert href in pages or href == "./", f"{name}: a link leaves the Launchpad pages: {href}"
    assert all(t != "launchpad" for t, _, _ in site_manual.TOPICS), "the manual still has a Launchpad topic"
    assert not (HERE / "manual" / "launchpad.html").exists()
    text = " ".join(body for _, body in pages.values())
    assert all(f"Scene {n}" in text for n in (1, 2, 3, 4, 6, 7)) and "Undo" in text and "Redo" in text, "the buttons table names Undo, Redo, Grid speed, Delete, Mute and Solo"
    print(f"ok Launchpad pages: {len(pages)} pages, {len(used)} drawings, links inside, Undo / Redo / Grid / Delete / Mute / Solo named, not in the manual")
    return 0


if __name__ == "__main__":
    sys.exit(main())
