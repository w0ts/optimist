# SPDX-License-Identifier: GPL-3.0-only
"""The Launchpad X drawn in HTML for the manual's Launchpad pages (site/site_manual.py puts each one where a fragment says
<!--@lp NAME-->), as dn2-wishes' controller manual draws it: a dark body, rounded pads with a radial gradient per colour, round top
and side buttons, a word in each pad saying what it does, and a legend of the colours under each drawing.

The colours are jank's own (third_party/jank: jank_lpnote.c, jank_lpapp.h JLAPP_*, jank_lpstep.h, jank_lpmix.h, jank_lpclips.h
JLCL_COLOR_*): Launchpad X palette indexes, each drawn with an RGB close to the Launchpad's. What differs from the Digitone's
pages is the FM-1's (third_party/jank/jank_fm1.h, firmware/src/io/launchpad/lp_unit.c): 15 tracks (the three parts, the drum track,
its 10 lanes and the ACCENT lane), the parts-and-lanes layout (jank docs/launchpad.md: Note mode and the arrows switch 4 tracks, the lanes are
the drum quadrant's pads), Record on scene 8, Delete on scene 4, Undo and Redo on scenes 1 and 2, grid speed, Mute and Solo on scenes 3, 6 and 7, the loop selector in blocks of 8 steps (the active section white), the Session page as clips.
A pad is (index, label) or (index, label, "pulse" | "flash")."""
from __future__ import annotations

import html

# palette index: (class, background RGB, text colour, name)
PALETTE = {
    0: ("c0", "#3a3a3a", "#9a9a9a", "off"),
    1: ("c1", "#555555", "#cfcfcf", "dark grey"),
    3: ("c3", "#f4f4f4", "#333", "white"),
    5: ("c5", "#ff3b2f", "#2a0a08", "red"),
    7: ("c7", "#6b1d18", "#e8b9b5", "red, third"),
    9: ("c9", "#ff9d2a", "#3a2205", "amber"),
    11: ("c11", "#6b4214", "#f0d3b0", "amber, third"),
    13: ("c13", "#ffec2e", "#3a3505", "yellow"),
    15: ("c15", "#6b6316", "#efe9b0", "yellow, third"),
    17: ("c17", "#86ff3a", "#1c3a08", "lime (pan)"),
    21: ("c21", "#2eff3a", "#073a0b", "green"),
    23: ("c23", "#166b1c", "#bfe9c2", "green, third"),
    25: ("c25", "#2ee86a", "#073a19", "green (volume)"),
    29: ("c29", "#2effc0", "#07392b", "mint"),
    31: ("c31", "#166b52", "#bfe9dc", "mint, third"),
    37: ("c37", "#3ad7ff", "#06323d", "light blue"),
    38: ("c38", "#1f7d96", "#d2f1fa", "light blue, half"),
    39: ("c39", "#164a59", "#bfe3ee", "light blue, third"),
    43: ("c43", "#2a3a8f", "#d0d6f5", "dark blue"),
    45: ("c45", "#3b5bff", "#f0f3ff", "blue"),
    48: ("c48", "#b04aff", "#f8eeff", "purple"),
    46: ("c46", "#25267a", "#d3d3f5", "blue, half"),
    47: ("c47", "#1a2566", "#c9cff0", "blue, third"),
    49: ("c49", "#9a42d6", "#f6ecfc", "purple, half"),
    51: ("c51", "#5a2a85", "#ecdcf7", "purple, third"),
    53: ("c53", "#ff3ccc", "#3a0730", "pink"),
    55: ("c55", "#6b1a57", "#f3c3e8", "pink, third"),
    60: ("c60", "#ff6b24", "#3a1505", "orange (sends)"),
}

# the FM-1's 15 tracks, in jank's order (lp_unit.c): the three parts, the drum track, its lanes; the mixer's columns
TRACKS = ["P1", "P2", "P3", "DRUM"] + [f"L{i}" for i in range(1, 11)] + ["ACC"]
SCALES = ["CHR", "MAJ", "MIN", "DOR", "MIX", "PEN", "MPEN", "HARM", "PHRY", "LYD", "LOC", "MEL", "BLUES", "WHOLE", "DIMHW", "DIMWH"]


def css() -> str:
    """the drawings' style: the Launchpad body, pads, round buttons, the colours, the legend"""
    out = [
        ".lp-wrap { overflow-x: auto; margin: var(--sp-3) 0; }",
        "table.launchpad { border: 2px solid #777; background: #262626; padding: 18px; border-collapse: separate; border-spacing: 6px;"
        " border-radius: 12px; width: auto; margin: 0; font: 10px/1.15 Arial, Helvetica, sans-serif; }",
        "table.launchpad td { box-sizing: content-box; width: 54px; height: 54px; min-width: 54px; padding: 1px; border: 0; border-radius: 5px;"
        " text-align: center; vertical-align: middle; overflow-wrap: anywhere; }",
        "table.launchpad tr.top td, table.launchpad td.side { border: 1px solid #111; border-radius: 50%; width: 46px; height: 46px; min-width: 46px; }",
        "table.launchpad td.logo { background: transparent; }",
        "table.launchpad td.pulse { animation: lp-pulse 1.6s ease-in-out infinite; }",
        "table.launchpad td.flash { animation: lp-flash 0.5s steps(1) infinite; }",
        "@keyframes lp-pulse { 50% { filter: brightness(0.45); } }",
        "@keyframes lp-flash { 50% { background: #3a3a3a; color: #9a9a9a; } }",
        "@media (prefers-reduced-motion: reduce) { table.launchpad td.pulse, table.launchpad td.flash { animation: none; } }",
        "ul.lp-legend { list-style: none; padding: 0; margin: 0 0 var(--sp-3); display: flex; flex-wrap: wrap; gap: 4px 16px; font-size: var(--fs-2); }",
        "ul.lp-legend li { display: flex; align-items: center; gap: 6px; }",
        "ul.lp-legend .sw { width: 14px; height: 14px; border-radius: 3px; border: 1px solid #111; display: inline-block; }",
    ]
    for cls, rgb, ink, _ in PALETTE.values():
        out.append(f"table.launchpad td.{cls}, .sw.{cls} {{ background: radial-gradient(ellipse at center, {rgb} 15%, color-mix(in srgb, {rgb} 72%, #000) 99%);"
                   f" color: {ink}; }}")
    return "\n".join(out) + "\n"


def _cell(p, extra: str = "") -> str:
    idx, label = p[0], p[1]
    cls = [PALETTE[idx][0]] + ([p[2]] if len(p) > 2 else []) + ([extra] if extra else [])
    return f'<td class="{" ".join(cls)}">{html.escape(label)}</td>'


def board(top, rows, side, legend, label: str) -> str:
    """top: 8 buttons; rows: 8 rows of 8 pads, the top row first; side: 8 scene buttons, scene 1 first; legend: (index, meaning)"""
    assert len(top) == 8 and len(rows) == 8 and len(side) == 8 and all(len(r) == 8 for r in rows), label
    out = [f'<div class="lp-wrap"><table class="launchpad" aria-label="{html.escape(label)}">',
           '<tr class="top">' + "".join(_cell(b) for b in top) + '<td class="logo"></td></tr>']
    for r, s in zip(rows, side):
        out.append("<tr>" + "".join(_cell(p) for p in r) + _cell(s, "side") + "</tr>")
    out.append("</table></div>")
    items = "".join(f'<li><span class="sw {PALETTE[i][0]}"></span>{html.escape(m)}</li>' for i, m in legend)
    return "\n".join(out) + f'\n<ul class="lp-legend">{items}</ul>\n'


# ---- the buttons of each screen
def top_row(mode: str, up=21, down=21, left=23, right=21):
    note = 37 if mode == "note" else 39
    custom = {"melodic": 21, "drum": 9}.get(mode, 23)
    capture = 29 if mode == "mixer" else 31
    session = 3 if mode == "session" else 1
    arrows = {"note": ("octave up", "octave down", "prev track", "next track"),
              "melodic": ("octave up", "octave down", "prev track", "next track"),
              "drum": ("", "", "prev track", "next track"),
              "mixer": ("tracks 1-8", "tracks 9-15", "", ""),
              "session": ("slots 1-8", "slots 9-16", "", "")}[mode]
    return [(up, arrows[0]), (down, arrows[1]), (left, arrows[2]), (right, arrows[3]), (session, "Session"),
            (note, "Note"), (custom, "Custom"), (capture, "Capture")]


DARK = (0, "")
# scene 1 Undo, 2 Redo (amber / light blue thirds, bright for a moment after a press), 3 grid speed (purple third, bright for a moment), 4 Delete (pink third, bright while held), 5 start / stop,
# 6 Mute (yellow third, bright while held), 7 Solo (blue third, bright while the current track is soloed), 8 Record (red third, bright red while armed or recording) (the User's map, 2026-11-29)
PLAY_SIDE = [(11, "undo"), (39, "redo"), (51, "grid speed"), (55, "delete"), (23, "start / stop"), (15, "mute"), (47, "solo"), (7, "Record")]
CLIPS_SIDE = [DARK, DARK, DARK, DARK, (23, "start / stop"), DARK, DARK, DARK]    # (no Record on the clips page nor in the mixer)
NAMES = ["C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"]
MAJOR = [0, 2, 4, 5, 7, 9, 11]


def _diatonic(y: int, x: int):
    """the default layout, C major, a row up = 3 scale steps (jank_lpnote.c pad_index, horizontal diatonic)"""
    deg = (x + 3 * y) % 7
    colour = 49 if deg == 0 else 37 if deg in (2, 4) else 38
    return (colour, NAMES[MAJOR[deg]])


def _chromatic(y: int, x: int):
    pc = (x + 5 * y) % 12
    colour = 49 if pc == 0 else 37 if pc in (4, 7) else 38 if pc in MAJOR else 43
    return (colour, NAMES[pc])


def note_rows(fn, note_rows_count: int = 8):
    return [[fn(y, x) for x in range(8)] for y in range(note_rows_count - 1, -1, -1)]


NOTE_LEGEND = [(49, "the root"), (37, "the scale's 3rd and 5th"), (38, "the other notes of the scale"), (21, "a note that sounds")]


def note_default() -> str:
    rows = note_rows(_diatonic)
    for y in range(8):                 # one note sounding (index 16 along the scale): every pad with that pitch lights
        for x in range(8):
            if x + 3 * y == 16:
                rows[7 - y][x] = (21, rows[7 - y][x][1])
    return board(top_row("note"), rows, PLAY_SIDE, NOTE_LEGEND, "Note mode, C major, diatonic")


def note_chromatic() -> str:
    return board(top_row("note"), note_rows(_chromatic), PLAY_SIDE,
                 NOTE_LEGEND[:3] + [(43, "a note outside the scale")], "Note mode, chromatic layout, C major")


def _part_rows(chosen: int = 0, sounding=()) -> list:
    """the track pads (TRIGGER, SELECT, the scale page's rows): 4 pads on the upper of the two bottom rows, the 3 parts light blue
    (bright when chosen) and the drum track yellow (bright when chosen); one that sounds red"""
    pads = []
    for i in range(4):
        colour = 5 if i in sounding else (37 if i == chosen else 39) if i < 3 else (13 if i == chosen else 15)
        pads.append((colour, TRACKS[i]))
    return [pads + [DARK] * 4, [DARK] * 8]


TRACK_LEGEND = [(37, "the chosen part"), (39, "another part"), (13, "the drum track"), (5, "a track that sounds")]


def note_trigger() -> str:
    rows = note_rows(_diatonic, 6) + _part_rows(0, (3,))
    return board(top_row("note"), rows, PLAY_SIDE, TRACK_LEGEND, "Note mode with the track pads in TRIGGER")


def note_select() -> str:
    rows = note_rows(_diatonic, 6) + _part_rows(1)
    return board(top_row("note"), rows, PLAY_SIDE, TRACK_LEGEND[:3], "Note mode with the track pads in SELECT")


def scale_page() -> str:
    rows = [
        [(7, "absolute root"), (21, "horizontal"), DARK, DARK, (7, "chords"), (5, "diatonic"), (7, "chromatic"), (37, "track pads")],
        [(23, "C#"), (23, "D#"), (45, "relative scale"), (23, "F#"), (23, "G#"), (23, "A#"), (45, "5th back"), DARK],
        [(21, "C"), (23, "D"), (23, "E"), (23, "F"), (23, "G"), (23, "A"), (23, "B"), (45, "5th fwd")],
        [(9, "scales 1-16")] + [DARK] * 7,
        [(45 if i == 1 else 47, n) for i, n in enumerate(SCALES[:8])],
        [(47, n) for n in SCALES[8:16]],
    ] + _part_rows(0)
    return board(top_row("note"), rows, PLAY_SIDE,
                 [(21, "on: the key, horizontal"), (5, "on: absolute root, the layout"), (45, "the scale in use, relative scale, circle of fifths"),
                  (9, "the page of scales shown"), (37, "a part (a press selects it)"), (13, "the drum track")], "The scale page, Note held")


def _steps(trigs, head):
    rows = []
    for r in range(4):
        row = []
        for c in range(8):
            s = r * 8 + c + 1
            row.append((5 if s == head and s in trigs else 45 if s == head else 21 if s in trigs else 1, str(s)))
        rows.append(row)
    return rows


def _blocks():
    """the lower right 4x4, the loop selector in blocks of 8 steps, reading order: here a 48-step clip (blocks 1-6) with the loop on blocks 2-3
    (steps 9-24): only the active section is lit, in white; everything else is dark, the blocks past the clip too (they are pressable: they lengthen
    the clip up to 64 steps)"""
    pads = []
    for i in range(16):
        label = f"{8 * i + 1}-{8 * i + 8}"
        pads.append((3, label) if i in (1, 2) else DARK)
    return [pads[r * 4:r * 4 + 4] for r in range(4)]


def _lower(left):
    """the lower half: the 4 x 4 on the left given, the loop selector on the right"""
    right = _blocks()
    return [left[i] + right[i] for i in range(4)]


def step_melodic() -> str:
    notes = [[48, 50, 52, 53], [55, 57, 59, 60], [62, 64, 65, 67], [69, 71, 72, 74]]

    def key(n):
        pc = n % 12
        return (3 if n == 55 else 49 if pc == 0 else 37 if pc in (4, 7) else 38, NAMES[pc])
    left = [[key(n) for n in row] for row in reversed(notes)]
    rows = _steps({1, 4, 7, 9, 12, 15, 17, 20, 23, 25, 28, 31}, 6) + _lower(left)
    return board(top_row("melodic", left=23), rows, PLAY_SIDE,
                 [(21, "a step with a trig"), (3, "a block of the active section / the picked note"),
                  (1, "a step without a trig"), (45, "the playhead on an empty step"),
                  (5, "the playhead on a step that plays"), (3, "the picked note"), (49, "the root")], "Melodic step mode")


def _lanes_quadrant(chosen_lane: int = 0, sounding=(), part: int = -1):
    """the parts and lanes quadrant (jank_lpstep.h jlst_lanes_track), 4 rows: the parts P1 P2 P3 on its top row (light blue, the chosen
    part bright; the 4th pad spare), the 10 lanes under it in yellow, the lowest lane (the kick) at the bottom left, reading left to right
    and then upward (lanes 1-4 on the bottom row, 5-8, then 9 and 10); the lane shown green, one that sounds red"""
    def lane(i):
        return (5 if i in sounding else 21 if i == chosen_lane else 13, f"L{i + 1}")
    top = [(37 if i == part else 39, f"P{i + 1}") for i in range(3)] + [DARK]
    rows = [[lane(i) for i in range(r * 4, r * 4 + 4)] if r < 2 else [lane(8), lane(9), DARK, DARK] for r in range(3)]
    return [top] + rows[::-1]


def step_drum() -> str:
    rows = _steps({1, 5, 9, 13, 17, 21, 25, 29}, 9) + _lower(_lanes_quadrant(0, (4,)))
    return board(top_row("drum", up=0, down=0, left=23), rows, PLAY_SIDE,
                 [(21, "a trig / the lane shown"), (13, "a lane"), (5, "the playhead on a trig / a lane that plays"),
                  (39, "a part"), (3, "a block of the active section"), (1, "no trig")],
                 "Drum step mode, the drum lanes")


def note_drum() -> str:
    """Note mode with the drum track chosen: the lower left 4x4 is the same quadrant (the drum track is the chosen one: the parts' third)"""
    keys = note_rows(_diatonic, 8)
    quad = _lanes_quadrant(-1, (1,), part=-1)
    for r in range(4):
        keys[4 + r][:4] = quad[r]
    return board(top_row("note"), keys, PLAY_SIDE,
                 [(39, "a part (a press selects it)"), (13, "a lane (a press plays it)"), (5, "a lane that sounds")],
                 "Note mode with the drum track chosen")


MIX_SIDE_LABELS = ["volume", "pan", "delay", "reverb", "chorus", "mute", "solo", ""]


def _mix_side(view: str):
    sides = []
    for i, name in enumerate(MIX_SIDE_LABELS):
        if i < 5:
            sides.append((13 if view == name else 15, name))
        elif i == 5:
            sides.append((13 if view == "mutesolo" else 15, "mute"))
        elif i == 6:
            sides.append((45 if view == "mutesolo" else 47, "solo"))
        else:
            sides.append(DARK)
    return sides


def mixer_overview() -> str:
    rows = [[(25, f"vol {TRACKS[c]}") for c in range(8)], [(17, f"pan {TRACKS[c]}") for c in range(8)],
            [(60, "delay")] * 8, [(60, "reverb")] * 8, [(60, "chorus")] * 8,
            [(15 if c == 2 else 13, f"mute {TRACKS[c]}") for c in range(8)],
            [(45 if c == 4 else 47, f"solo {TRACKS[c]}") for c in range(8)], [DARK] * 8]
    return board(top_row("mixer", up=23, down=21, left=0, right=0), rows, _mix_side(""),
                 [(25, "volume"), (17, "pan"), (60, "the sends"), (13, "not muted"), (15, "muted"), (45, "soloed"),
                  (47, "not soloed"), (15, "a view button")], "The mixer overview, tracks 1-8")


def mixer_volume() -> str:
    lit = [7, 5, 6, 8, 4, 6, 3, 0]
    rows = [[(25, "") if lit[c] >= 8 - r else DARK for c in range(8)] for r in range(8)]
    rows[7] = [(25 if lit[c] else 0, TRACKS[c]) for c in range(8)]
    return board(top_row("mixer", up=23, down=21, left=0, right=0), rows, _mix_side("volume"),
                 [(25, "the volume, up to that pad's step"), (13, "the view shown"), (15, "the other views")],
                 "The mixer's volume faders, tracks 1-8")


def mixer_mutesolo() -> str:
    names = TRACKS + [""]
    rows = [[DARK] * 8 for _ in range(4)]
    rows += [[(15 if c == 2 else 13, f"mute {names[c]}" if names[c] else "") if names[c] else DARK for c in range(8)],
             [(13, f"mute {names[8 + c]}") if names[8 + c] else DARK for c in range(8)],
             [(45 if c == 4 else 47, f"solo {names[c]}") for c in range(8)],
             [(47, f"solo {names[8 + c]}") if names[8 + c] else DARK for c in range(8)]]
    return board(top_row("mixer", up=23, down=21, left=0, right=0), rows, _mix_side("mutesolo"),
                 [(13, "not muted"), (15, "muted"), (45, "soloed"), (47, "not soloed")], "Mute and solo, all 15 tracks")


def session() -> str:
    """the Session page as clips (third_party/jank/jank_lpclips.h): the tracks P1, P2, P3, DRUM in the first four columns, a
    track's 16 slots in the rows (8 at a time), the stored scenes in the last column"""
    cols = ["P1", "P2", "P3", "DRUM"]

    def pad(c: int, r: int):
        name = f"{cols[c]} {r + 1}"
        if (c, r) == (0, 0):
            return (21, name, "pulse")
        if (c, r) == (1, 3):
            return (21, name, "flash")
        if (c, r) in ((0, 1), (0, 2), (1, 0), (2, 0), (2, 1), (3, 0), (3, 4)):
            return (7, name)
        return (0, name)
    rows = [[pad(c, r) if c < 4 else (11, f"scene {r + 1}") if (c == 7 and r in (0, 1, 3)) else DARK for c in range(8)] for r in range(8)]
    return board(top_row("session", up=23, down=21, left=0, right=0), rows, CLIPS_SIDE,
                 [(21, "playing (pulsing); queued (flashing)"), (7, "holds a pattern"), (0, "empty"), (11, "a stored scene")],
                 "The session page, slots 1-8")


DIAGRAMS = {
    "note": note_default, "note-drum": note_drum, "note-chromatic": note_chromatic, "note-trigger": note_trigger, "note-select": note_select,
    "scale": scale_page, "step-melodic": step_melodic, "step-drum": step_drum, "mixer": mixer_overview,
    "mixer-volume": mixer_volume, "mixer-mutesolo": mixer_mutesolo, "session": session,
}
