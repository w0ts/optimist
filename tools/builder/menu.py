# SPDX-License-Identifier: GPL-3.0-only
"""The firmware builder's interactive menu (Textual). Start it with tools/menuconfig.

Keys: space / enter toggle (a choice: next value; shift+space or backspace: the previous) | / search | p profiles | s save (mine or stock)
      | u publish this profile or not (CI builds the published ones; one of mine is shared first)
      | d delete a profile (asks first; never the default profile, mots-config)
      | w write a .config file | l load | b build | e build and run it in the emulator
      | f flash a build of the configuration shown to an FM-1 over USB-MIDI: builds it first when this menu has no
        current one (a progress bar for the build and for the flash); refused only when the builder's own code
        changed since it started; shows both identities and the commit, asks first
      | c the SD card: builds the SD card zip of the configuration shown (every factory preset and kit, the samples
        and FM6 packs it ticks: tools/sd_zip.py) and offers to put it on a card as make sdcard does (tools/sd_card.py:
        the mounted removable FAT volumes, the last ones used first and the last preselected, or another folder; the
        plan in one line, then a confirmation; only the factory trees are written, user content never touched)
      | q or ctrl+c quit (refused while a flash is writing)
      x expand all / collapse all (a toggle) | left / right the previous / next section, page up / down page the list
Everything it does goes through configure.py (the plain module the tests use)."""
import functools
import importlib
import os
import subprocess
import sys
import threading
import time
from pathlib import Path

from rich.text import Text
from textual import work
from textual.app import App, ComposeResult
from textual.binding import Binding
from textual.containers import Horizontal, Vertical, VerticalScroll
from textual.screen import ModalScreen
from textual.widgets import Footer, Header, Input, Label, OptionList, ProgressBar, Static, Tree
from textual.widgets.option_list import Option

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent))
import configure as C  # noqa: E402
import flash as F  # noqa: E402
import progress as PG  # noqa: E402
import registry as R  # noqa: E402
import room as RM  # noqa: E402
import stamp as ST  # noqa: E402

BAR_W = 34


OVER_W = 20     # cells for the overflow, past the capacity mark


def over_cells(over, cap):
    """the overflow's red cells at the bar's own scale (cap / BAR_W bytes a cell, so 10 KB over is a tenth of
    100 KB over), at least one; -> (cells, clipped): more than OVER_W cells are drawn as OVER_W, clipped"""
    unit = cap / BAR_W if cap else 1
    cells = max(1, -(-over // max(1, int(unit))))
    return min(cells, OVER_W), cells > OVER_W


def bar(region, used, cap, over):
    t = Text(f"{region.upper():8s}", style="bold")
    if over > 0:     # full up to the capacity mark, then the overflow at the same bytes per cell
        cells, clipped = over_cells(over, cap)
        t.append(" " * BAR_W, style="black on yellow")
        t.append("┃", style="bold white")
        t.append("█" * (cells - clipped) + ("»" if clipped else ""), style="bold red")
        t.append(" " * (OVER_W - cells))
        t.append(f" OVER by {over:,} B", style="bold red")
        t.append(f"  ({used:,} / {cap:,}; one cell = {cap / BAR_W / 1024:,.1f} KB)", style="dim")
        return t
    frac = used / cap if cap else 0
    fill = min(BAR_W, int(round(frac * BAR_W)))
    t.append(" " * fill, style="black on yellow" if frac > 0.97 else "black on green")
    t.append("·" * (BAR_W - fill), style="dim")
    t.append("┃", style="dim")
    t.append(" " * OVER_W)
    t.append(f" {used:,} / {cap:,} B  {-over:,} free")
    return t


class Pick(ModalScreen):
    """a list to pick from (profiles); start: the row highlighted first; disabled: rows shown but not pickable;
    on_cancel: called after escape closed it"""
    BINDINGS = [Binding("escape", "cancel", "cancel")]

    def __init__(self, title, options, cb, start=0, disabled=(), on_cancel=None):
        super().__init__()
        self.title_, self.options, self.cb = title, options, cb
        self.start, self.off_rows, self.on_cancel = start, frozenset(disabled), on_cancel   # (not self.disabled: a Widget's own, it would disable the box)

    def action_cancel(self):
        self.app.pop_screen()
        if self.on_cancel:
            self.on_cancel()

    def compose(self) -> ComposeResult:
        with Vertical(id="modal"):
            yield Label(self.title_)
            yield OptionList(*(Option(Text(o), disabled=i in self.off_rows) for i, o in enumerate(self.options)),
                             id="pick")

    def on_mount(self):
        if 0 <= self.start < len(self.options) and self.start not in self.off_rows:
            self.query_one("#pick", OptionList).highlighted = self.start

    def on_option_list_option_selected(self, ev):
        self.app.pop_screen()
        self.cb(self.options[ev.option_index])


class Ask(ModalScreen):
    """one line of text (a file name); on_cancel: called after escape closed it"""
    BINDINGS = [Binding("escape", "cancel", "cancel")]

    def __init__(self, title, value, cb, on_cancel=None):
        super().__init__()
        self.title_, self.value, self.cb, self.on_cancel = title, value, cb, on_cancel

    def action_cancel(self):
        self.app.pop_screen()
        if self.on_cancel:
            self.on_cancel()

    def compose(self) -> ComposeResult:
        with Vertical(id="modal"):
            yield Label(self.title_)
            yield Input(value=self.value, id="ask")

    def on_input_submitted(self, ev):
        self.app.pop_screen()
        self.cb(ev.value)


class PagedTree(Tree):
    """The item list: left / right go to the previous / next section (a plain Tree scrolls sideways on them, which
    the list never needs: its rows are not wider than the pane); left inside a section goes to its title first.
    The search box keeps its own cursor keys."""
    BINDINGS = [Binding("left", "prev_group", "previous section", key_display="←"),
                Binding("right", "next_group", "next section", key_display="→")]

    def group_index(self):
        node, groups = self.cursor_node, list(self.root.children)
        while node is not None and node.parent is not self.root:
            node = node.parent
        return (groups.index(node), node is self.cursor_node) if node in groups else (-1, False)

    def go_group(self, i):
        groups = list(self.root.children)
        if 0 <= i < len(groups):
            self.move_cursor(groups[i], animate=False)
            self.scroll_to(y=groups[i].line, animate=False)      # (the section's title at the top of the pane)

    def action_next_group(self):
        self.go_group(self.group_index()[0] + 1)

    def action_prev_group(self):
        i, on_title = self.group_index()
        self.go_group(i - 1 if on_title else i)


class Builder(App):
    TITLE = "Firmware builder"
    CSS = """
    #bars { height: 8; padding: 0 1; border: round $accent; }
    #main { height: 1fr; }
    #tree { width: 3fr; border: round $primary; }
    #side { width: 2fr; }
    #info { border: round $primary; height: 1fr; padding: 0 1; }
    #msgs { border: round $warning; height: 1fr; padding: 0 1; }
    #search { display: none; }
    #prog { display: none; height: 3; padding: 0 1; border: round $success; }
    #prog.on { display: block; }
    #prog_label { width: 48; }
    #prog_bar { width: 1fr; }
    #modal { width: 90%; max-width: 120; height: auto; max-height: 90%; border: thick $accent; background: $surface; padding: 1; }
    #modal Label { width: 100%; }
    Pick, Ask { align: center middle; }
    """
    BINDINGS = [
        Binding("space", "toggle", "toggle", priority=True),
        # (shift+space: a choice's previous value; a terminal without the kitty keyboard protocol sends it as a space,
        # backspace does the same there; shift+space before the tree's own, expand all: priority, as space)
        Binding("shift+space", "toggle_back", "previous value", show=False, priority=True),
        Binding("backspace", "toggle_back", "previous value", show=False), Binding("slash", "search", "search"),
        Binding("p", "profiles", "profiles"), Binding("s", "save", "save profile"),
        Binding("u", "publish", "publish"), Binding("d", "delete", "delete profile"), Binding("w", "write", "write .config", show=False),
        Binding("l", "load", "load"),
        Binding("b", "build", "build"), Binding("e", "build_emu", "build + emu"),
        Binding("f", "flash", "flash to FM-1"),
        Binding("left", "prev_group", "previous section", key_display="←", show=False), Binding("right", "next_group", "next section", key_display="→", show=False),
        Binding("c", "sdcard", "SD card"),
        Binding("o", "sort", "sort by size"), Binding("x", "expand_toggle", "expand/collapse all"),
        Binding("escape", "clear_search", "clear search", show=False), Binding("q", "quit", "quit"),
        Binding("ctrl+c", "quit", "quit", show=False, priority=True),
    ]

    def __init__(self, cfg=None, name="default", path=None, profile=None):
        super().__init__()
        self.cfg = cfg or C.defaults()
        self.cfg_name = name
        self.profile = profile                           # the profile file's name (u publishes it), else None
        self.path = path
        self.costs = C.load_costs()
        self.filter = ""
        self.build_out = ""
        self.built = None                                # ST.Stamp of the last successful build (f flashes only it)
        self.flash_after_build = False                   # f found no current build: build, then go on to the flash
        self.flash_track = PG.FlashTracker()
        self.cancel_build = threading.Event()            # set by q / ctrl+c: the running build is killed, its thread ends
        self.building = False                            # a build is running (b again is refused until it ends)
        self.build_t0 = 0.0                              # when it started, and the last thing it printed (the bar's label)
        self.build_last = ""
        self.build_stage = None                          # (n, total, label) of the last stage line, if the build prints them
        self.build_shown = 0.0                           # when the bar was last moved by an output line (throttle)
        self.flashing = False                            # the FM-1 is being written: q and ctrl+c are refused (action_quit)
        self.flash_queue = ()                            # "All": the FM-1s still to flash after this one (one at a time)
        self.flash_series = ()                           # (port, first line of its result) of the units done in the series
        self.series_port = None                          # the port the last preflight read (None: the only FM-1)
        self.code0 = ST.code_fingerprint()               # the builder's code as it started (changed: f refuses)
        self.source = ST.source_line(C.ROOT)             # the checkout and commit a build compiles
        self.over, self.savings, self.arena_item = {}, {}, {}
        self.exact = None                                # (cfg_hash, sizes) of the last build, measurement builds too
        self.conflicts = {}
        self.room = RM.NONE                              # what BLE removed to make room (room.py)
        self.sort_by = None                              # o cycles: None (registry order), flash, ram (the SRAM total) (per session)
        self.sd_busy = False                             # c: the SD card zip is being made or the card written
        self.sd_zip = None                               # (content, path, bytes) of the last zip c made
        self.update_budget()

    # ---- layout
    def compose(self) -> ComposeResult:
        yield Header()
        yield Static(id="bars")
        yield Input(placeholder="search (label, key, group): enter to keep, escape to clear", id="search")
        with Horizontal(id="main"):
            yield PagedTree("build", id="tree")
            with Vertical(id="side"):
                yield VerticalScroll(Static(id="info_t"), id="info")
                yield VerticalScroll(Static(id="msgs_t"), id="msgs")
        with Horizontal(id="prog"):                      # the build's and the flash's progress (progress_show)
            yield Label("", id="prog_label")
            yield ProgressBar(total=100, show_eta=False, id="prog_bar")
        yield Footer()

    def on_mount(self):
        self.set_interval(1.0, self.build_tick)
        tree = self.query_one("#tree")
        tree.show_root = False
        self.rebuild()
        self.refresh_all()
        tree.focus()

    # ---- the tree
    def node_label(self, key):
        it = R.ITEMS[key]
        v = self.cfg[key]
        live = (not it.parent or C.built(self.cfg, it.parent)) and (not it.shown_under or C.built(self.cfg, it.shown_under)) and (key not in R.DRUMS_ONLY or C.built(self.cfg, "DRUMS")) and not (it.dim_when and C.built(self.cfg, it.dim_when))
        if it.is_choice:
            lab = dict(it.choices).get(v, str(v))
            box = f"<{lab}>"
        else:
            box = "[x]" if v else "[ ]"
        n = self.subtree_count(key) if self.sort_by else 0   # (the flat sort: a head's cost holds its whole subtree)
        if n:
            box += f" ({n})"
        t = Text(f"{box} {it.label}", style="" if live and not it.fixed else "dim")
        if it.experimental:
            t.append("  EXPERIMENTAL", style="bold magenta")
        if it.notice and v:
            t.append("  NOTICE", style="bold yellow")
        deltas = self.delta_of(key)
        for r, n in deltas:
            hot = self.over.get(r, 0) > 0 and n > 0     # it holds part of an overflowing region
            name = "ram" if r == "sram" else r            # (one RAM, as the bars count it)
            t.append(f"  {name} {n / 1024:+.1f}K",   # (one ram: the SRAM's parts only under its bar, the user 2026-10-29 and 2026-11-04)
                     style="bold red" if hot else ("bold reverse cyan" if name == self.sort_by else "cyan"))
        ar = self.arena_item.get(key, 0)                 # (the arena one instance takes, whatever the item's state: "?" unknown)
        if ar is None or ar:
            t.append(f"  arena {self.arena_text(ar)}", style="bold reverse cyan" if self.sort_by == "arena" else "cyan")
        card = C.K.on_card(self.cfg, key)
        if card is not None:
            # (SD card mode: 0 B of flash, the SD card zip holds it when ticked: the sets, FM6's packs, the sampled
            # kits' and the 909's samples; core.card_keys)
            t.append("  on the card" if card else "  not on the card", style="cyan" if card else "dim")
        took = dict(deltas)
        if self.over and all(took.get(r, 0) >= o for r, o in self.over.items()):  # alone, it fits all
            t.append("  ◀ off = fits", style="bold red")
        if key in C.kit_keys() and live:                 # (their cost is shared: see C.kit_shared)
            shared = (C.kit_shared(self.costs) or {}).get("flash") if self.costs else None
            size = f" ({shared / 1000:.0f} KB)" if shared else ""
            t.append(f"  shares PERC samples{size} with the other sampled kits", style="dim")
            if C.is_last_kit(self.cfg, key):
                t.append("  last kit: off drops the samples", style="bold")
        if key == "ARENA" and v:                          # (what the arena will get, an estimate unless a build backs it)
            ar = self.arena()
            if ar:
                t.append(f"  arena {'' if ar['exact'] else '~'}{ar['kb']} KB", style="bold green")
        errs = self.conflicts.get(key)
        if errs:                                         # an error of validate() names this item: live, in red
            t.append(f"  ✗ {errs[0]}" + (f" (+{len(errs) - 1})" if len(errs) > 1 else ""), style="bold red")
        return t

    @staticmethod
    def arena_text(n):
        """the Arena column: KB of the arena one instance takes, "?" when not known (core.item_arena)"""
        return "?" if n is None else f"{n / 1024:.1f}K"

    def delta_of(self, key):
        """what the item costs as set now (vs off / its smallest choice) per region, from costs.json:
        [(region, bytes)], the regions it moves by 64 B or more, and every overflowing one it takes"""
        if not self.costs:
            return []
        s = (self.savings or {}).get(key)
        if not s:
            return []
        sram = s.get("sram", sum(s.get(r, 0) for r in self.SORT_PARTS["ram"]))   # (the RAM as one: ram + pool + ramtext)
        return [(r, n) for r, n in (("flash", s.get("flash", 0)), ("sram", sram))
                if abs(n) >= 64 or (self.over.get(r, 0) > 0 and n > 0)]

    def budget(self, cfg=None):
        """the estimate, or the last build's exact sizes when that build was of this very selection (a measurement
        build's too: the estimate can be KBs off, the build is not)"""
        cfg = self.cfg if cfg is None else cfg
        if not self.costs:
            return None
        b = C.budget(cfg, self.costs)
        if b and self.exact and self.exact[0] == C.cfg_hash(cfg):
            b = dict(b, total=dict(self.exact[1]), exact=True)
        return b

    def arena(self):
        """-> core.arena_size of the selection (None with ARENA off): exact when the last build was of this selection"""
        b = self.budget()
        return C.arena_size(self.cfg, b["total"], b.get("exact")) if b else None

    def update_budget(self):
        """the estimate, the overflow per region, every item's savings and the items validate() errors name, once
        per change"""
        self.conflicts = C.conflicts(self.cfg)
        b = self.budget()
        self.over = {r: o for r, (_, _, o) in C.fits(b["total"], self.cfg).items() if o > 0} if b else {}
        self.savings = C.savings_of(self.cfg, self.costs) if self.costs else {}
        self.arena_item = C.arena_items(self.cfg)

    def matches(self, key):
        if not self.filter:
            return True
        it = R.ITEMS[key]
        hay = f"{key} {it.label} {it.group} {it.desc}".lower()
        return self.filter.lower() in hay

    def sorted_keys(self, keys):
        """keys in the active sort: the largest use of the sort region first (what the item costs as set now,
        self.savings); items without a measured cost last; ties and the default sort keep the registry order"""
        keys = list(keys)
        if not self.sort_by:
            return keys
        cost = self.sort_cost
        return sorted(keys, key=lambda k: (cost(k) is None, -(cost(k) or 0)))     # (sorted() is stable)

    SORT_PARTS = {"flash": ("flash",), "ram": ("ram", "pool", "ramtext"), "arena": ()}   # (ram: the SRAM budget's parts, one sum;
                                                                                         # arena: one instance's, core.item_arena)

    @staticmethod
    def subtree_count(key):
        """how many items sit under key in the tree, at every depth (its options' options too)"""
        seen, todo = set(), list(R.ITEMS[key].menu_children)
        while todo:
            k = todo.pop()
            if k not in seen:
                seen.add(k)
                todo.extend(R.ITEMS[k].menu_children)
        return len(seen)

    def sort_cost(self, k):
        """what item k costs in the sort's budget (flash; or ram: its ram + pool + ramtext; or arena: one instance's),
        None when unmeasured"""
        if self.sort_by == "arena":                      # (0: takes none; None: unknown, last)
            return self.arena_item.get(k)
        s = (self.savings or {}).get(k) or {}
        if self.sort_by == "ram" and s.get("sram") is not None:
            return s["sram"]
        parts = [s[r] for r in self.SORT_PARTS.get(self.sort_by, ()) if s.get(r) is not None]
        return sum(parts) if parts else None

    def rebuild(self):
        tree = self.query_one("#tree")
        collapsed = {n.data for n in self.walk(tree.root) if n.children and not n.is_expanded and n.data}
        tree.clear()
        self.nodes = {}
        if self.sort_by:                                 # (a size sort: one list over every group, largest first)
            keys, seen = [], set()

            def visit(k):
                if k not in seen:
                    seen.add(k)
                    keys.append(k)
                    for c in R.ITEMS[k].menu_children:
                        visit(c)
            for g in R.GROUPS:
                for it in R.top_level(g):
                    visit(it.key)
            keys = self.sorted_keys(k for k in keys if self.matches(k))
            if keys:
                gn = tree.root.add(Text(f"all items by {self.sort_by}, largest first", style="bold"),
                                   data=("group", "sorted"), expand=True)
                for k in keys:
                    self.nodes[k] = gn.add_leaf(self.node_label(k), data=k)
            return
        for g in R.GROUPS:
            items = [it for it in R.top_level(g) if self.matches(it.key) or any(self.matches(c) for c in it.menu_children)]
            items = [R.ITEMS[k] for k in self.sorted_keys(it.key for it in items)]
            if not items:
                continue
            gn = tree.root.add(Text(g, style="bold"), data=("group", g), expand=True)
            for it in items:
                self.add_node(gn, it.key, collapsed, it.key)

    def add_node(self, parent, key, collapsed, top):
        """key under parent, its options under it (a group's head: two levels, DRUMS > DRUM_X0X909 > X909_CYM)"""
        it = R.ITEMS[key]
        if it.menu_children:
            n = parent.add(self.node_label(key), data=key, expand=bool(self.filter) or key not in collapsed)
            for c in self.sorted_keys(it.menu_children):
                if self.matches(c) or self.matches(top) or any(self.matches(g) for g in R.ITEMS[c].menu_children):
                    self.add_node(n, c, collapsed, top)
        else:
            n = parent.add_leaf(self.node_label(key), data=key)
        self.nodes[key] = n

    def walk(self, node):
        yield node
        for c in node.children:
            yield from self.walk(c)

    def relabel(self):
        for k, n in self.nodes.items():
            n.set_label(self.node_label(k))

    # ---- the panels
    def refresh_all(self):
        self.update_budget()
        self.relabel()
        self.refresh_bars()
        self.refresh_msgs()
        self.refresh_info()

    def refresh_bars(self):
        w = self.query_one("#bars")
        b = self.budget()
        if not b:
            w.update(Text("no tools/builder/costs.json: run tools/builder/measure_costs.py (or b: a real build)",
                          style="yellow"))
            return
        how = ("exact: the last real build of this selection" if b.get("exact")
               else "estimate from measured deltas; b = exact build")
        lines = Text(f"{self.cfg_name}  ({how})   {self.source}\n", style="italic")
        lines.append(f"sort (o): {self.sort_by + ', largest first' if self.sort_by else 'default order'}\n", style="bold cyan")
        for r, (used, cap, over) in C.fits(b["total"], self.cfg).items():
            lines.append(bar(r, used, cap, over))
            lines.append("\n")
            if r == "sram":                              # (its parts: the ram, the pool and the ram code add up to the bar)
                lines.append(Text(f"{'':8s} " + C.sram_parts_text(b["total"]), style="dim"))
                lines.append("\n")
        ar = self.arena()
        if ar:                                           # (the arena first: the free SRAM less the undo's keep)
            lines.append(Text(f"{'ARENA':8s} {'' if ar['exact'] else '~'}{ar['kb']} KB" + ("" if ar["exact"] else " (estimate)"),
                              style="bold"))
            lines.append("\n")
        if C.built(self.cfg, "UNDO_HISTORY"):               # (with ARENA its keep: it borrows the arena's free top)
            lines.append(Text(f"{'UNDO':8s} " + C.undo_text(self.cfg, b["total"]).removeprefix("undo ")))
            lines.append("\n")
        w.update(lines)

    def refresh_msgs(self):
        err, warn, note = C.validate(self.cfg)
        t = Text()
        b = self.budget()
        if b:
            over, sav = self.over, self.savings
            if over:
                t.append("Red sizes in the list hold the overflow; ◀ marks an item whose removal alone fits.\n",
                         style="red")
                for r, o in over.items():
                    t.append(f"{r.upper()} overflows by {o:,} B. ", style="bold red")
                    best = sorted(((s[r], k) for k, s in sav.items() if s[r] > 0), reverse=True)[:6]
                    t.append("Biggest " + r + " items: " + ", ".join(f"{R.ITEMS[k].label} {n:,}" for n, k in best)
                             + "\n", style="red")
            if b["unmeasured"]:
                t.append(f"not measured: {', '.join(b['unmeasured'])}\n", style="yellow")
        if self.room.note:                               # BLE replaced samples: what went, and what else could
            t.append(f"BLE    {self.room.note}\n", style="bold magenta")
        for e in err:
            t.append(f"ERROR  {e}\n", style="bold red")
        for w in warn:
            t.append(f"warn   {w}\n", style="yellow")
        for n in note:
            t.append(f"NOTICE {n}\n", style="bold yellow")
        stale = ST.changed_code(self.code0)              # (a menu left open while the repo moved on: f refuses)
        if stale:
            t = Text(f"THIS BUILDER IS OUT OF DATE ({', '.join(stale)} changed since it started): {ST.RESTART}\n",
                     style="bold red") + t
        if self.build_out:                               # the last build's result first: it stays until the next b
            bad = self.build_out.startswith(("BUILD FAILED", "CANNOT BUILD", "FLASH REFUSED", "FLASH FAILED",
                                             "SD CARD FAILED", "SD CARD REFUSED", "SD CARD:"))
            t = Text(self.build_out + "\n\n", style="bold red" if bad else "green") + t
        self.query_one("#msgs_t").update(t if t.plain else Text("no warnings", style="green"))

    def refresh_info(self):
        tree = self.query_one("#tree")
        key = tree.cursor_node.data if tree.cursor_node else None
        if not isinstance(key, str):
            self.query_one("#info_t").update(Text("space: toggle (shift+space: back), /: search, b: build", style="dim"))
            return
        it = R.ITEMS[key]
        t = Text(it.label + "\n", style="bold")
        t.append(f"{key}" + (f"  ({it.flag})" if it.flag else "") + f"  bit {it.bit}\n", style="dim")
        if it.parent or it.shown_under:
            t.append(f"option of {R.ITEMS[it.shown_under or it.parent].label}\n", style="dim")
        if it.desc:
            t.append(it.desc + "\n")
        if key in C.FXM_TYPES:                           # (the effects memory: up to how many of each insert at once)
            mem = C.fx_memory(self.cfg)
            if mem["types"]:
                t.append(C.fx_memory_text(mem) + "\n", style="cyan")
        if key == "ARENA" and self.cfg.get("ARENA") and self.costs:   # (its size and what fits in it)
            b = self.budget()
            t.append("\n".join(C.arena_text(self.cfg, b["total"], b.get("exact"))) + "\n", style="cyan")
        for v, why in C.dimmed_choices(self.cfg, key).items():   # (a choice greyed by another item, with its reason)
            t.append(f"  {dict(it.choices).get(v, str(v)):24s} greyed: {why}\n", style="yellow")
        for e in self.conflicts.get(key, []):
            t.append(f"ERROR  {e}\n", style="bold red")
        if self.costs:
            for v in ([c[0] for c in it.choices] if it.is_choice else [0, 1]):
                d = C.item_delta_alone(self.costs, key, v) if v != it.default else {r: 0 for r in C.REGIONS}
                why = R.not_built(key, v, "classic" if C.classic() else "release")
                if why:
                    t.append(f"  {dict(it.choices).get(v, 'on' if v else 'off'):24s} not in this build: {why}\n", style="yellow")
                elif d is not None:
                    lab = dict(it.choices).get(v, "on" if v else "off")
                    t.append(f"  {lab:24s} " + "  ".join(f"{r} {d[r]:+,}" for r in C.REGIONS) + "\n", style="cyan")
            for name, d in self.costs.get("pairs", {}).items():   # (a cost that depends on another item's value)
                conds = C.pair_conds(name)
                if any(k == key for k, _ in conds):
                    t.append(f"  {' + '.join(f'{k}={v}' for k, v in conds)} adds " +
                             "  ".join(f"{r} {d.get(r, 0):+,}" for r in C.REGIONS) + "\n", style="cyan")
        if it.provenance:
            t.append("from " + it.provenance.line() + "\n", style="green")
            if it.provenance.url:
                t.append(it.provenance.url + "\n", style="dim")
        if it.notice:
            t.append(it.notice + "\n", style="bold yellow")
        if it.off_warning:
            t.append("off: " + it.off_warning + "\n", style="yellow")
        if C.card_sets(self.cfg):                        # (SD card mode: what the card gets, c makes it)
            t.append("\n" + "\n".join(self.card_lines()) + "\n", style="cyan")
        self.query_one("#info_t").update(t)

    def card_lines(self):
        """the info panel's lines: what the SD card gets of this configuration (sd_zip.estimate: the samples' sizes
        from their sources; the zip's own size once c made it)"""
        c = SDZ.content_of(self.cfg)
        out = ["SD card (c makes it): every factory preset and kit"]
        rows = card_estimate(c)
        out += [f"  {what:46s} {human(n)}" for what, n in rows]
        out += [f"  FM6 pack {p:37s} 16 presets" for p in c.fm6_packs]
        if not rows and not c.fm6_packs:
            out.append("  no sample or FM6 pack ticked: presets and kits only")
        if rows:
            out.append(f"  {'samples in all (at most)':46s} {human(sum(n for _, n in rows))}")
        if self.sd_zip and self.sd_zip[0] == c:
            out.append(f"  the zip: {self.sd_zip[1]} ({self.sd_zip[2]:,} B)")
        return out

    def on_tree_node_highlighted(self, ev):
        self.refresh_info()

    def on_tree_node_selected(self, ev):
        if isinstance(ev.node.data, str) and not R.ITEMS[ev.node.data].menu_children:
            self.action_toggle()

    # ---- actions
    def action_toggle_back(self):
        """shift+space (backspace): a choice one value back, an on/off item toggled as space does"""
        if not isinstance(self.focused, Input):
            self.action_toggle(-1)

    def action_toggle(self, step=1):
        if isinstance(self.focused, Input):              # (a space typed in the search box)
            self.focused.insert_text_at_cursor(" ")
            return
        node = self.query_one("#tree").cursor_node
        key = node.data if node else None
        if not isinstance(key, str):
            return
        it = R.ITEMS[key]
        if it.fixed:                                     # (USB MIDI: every build has it)
            self.notify(it.desc, title=it.label, timeout=6)
            return
        before = dict(self.cfg)
        if it.is_choice:
            kind = "classic" if C.classic() else "release"
            grey = C.dimmed_choices(self.cfg, key)
            vals = [c[0] for c in it.choices if not R.not_built(key, c[0], kind) and c[0] not in grey]   # (a value this build cannot build, or that is greyed, is not offered)
            self.cfg[key] = vals[(vals.index(self.cfg[key]) + step) % len(vals)] if self.cfg[key] in vals else vals[0]
        else:
            self.cfg[key] = 0 if self.cfg[key] else 1
        old = self.room
        self.cfg, self.room = RM.after_toggle(before, self.cfg, key, old)      # (BLE replaces samples)
        notice = C.change_notice(key, before, self.cfg)                   # (a memory item: the layout's backup warning)
        if notice:
            self.notify(notice, title=it.label, severity="warning", timeout=12)
        if self.room.note and self.room.note != old.note:
            self.notify(self.room.note, title="BLE", severity="warning", timeout=12)
        self.refresh_all()


    def action_sort(self):
        """o: default order -> flash -> ram (the SRAM: ram + pool + ramtext) -> arena (one instance), within each group (children stay under
        their parent)"""
        order = [None, *self.SORT_PARTS]
        self.sort_by = order[(order.index(self.sort_by) + 1) % len(order)]
        self.rebuild()
        self.refresh_all()

    def action_expand_toggle(self):
        """x: every item with options expanded; when they all are already, every one collapsed (the groups stay open)"""
        items = [n for n in self.walk(self.query_one("#tree").root) if isinstance(n.data, str) and n.children]
        if items and all(n.is_expanded for n in items):
            for n in items:
                n.collapse()
            return
        for n in self.walk(self.query_one("#tree").root):
            n.expand()

    def action_search(self):
        s = self.query_one("#search")
        s.display = True
        s.focus()

    def action_clear_search(self):
        s = self.query_one("#search")
        s.value = ""
        s.display = False
        self.filter = ""
        self.rebuild()
        self.refresh_all()
        self.query_one("#tree").focus()

    def on_input_changed(self, ev):
        if ev.input.id == "search":
            self.filter = ev.value.strip()
            self.rebuild()
            self.relabel()

    def on_input_submitted(self, ev):
        if ev.input.id == "search":
            self.query_one("#tree").focus()

    def action_profiles(self):
        mine = C.my_profile_names()
        pub = set(C.published_profiles())
        names = ([n + PUBLISHED * (n in pub) for n in C.profile_names()] + [f"mine: {n}" for n in mine] +
                 ["(registry defaults)"])

        def go(n):
            n = n.removesuffix(PUBLISHED)
            self.room = RM.NONE
            if n.startswith("("):
                self.cfg, self.cfg_name, self.profile = C.defaults(), "default", None
                try:
                    LAST.unlink()
                except OSError:
                    pass
            else:
                self.profile = n.removeprefix("mine: ")
                self.cfg, self.cfg_name = C.load_profile(self.profile)
                remember("profile", self.profile)
            self.rebuild()
            self.refresh_all()
            self.notify(f"profile {self.cfg_name}")
        self.push_screen(Pick("profile", names, go))

    def action_save(self):
        """s: a name, then where: mine (config/my-profiles, git-ignored) or stock (config/profiles: commit it; a stock
        profile saved over keeps its header and publish flag). Either then shows in p, and --profile NAME builds it"""
        MINE, STOCK = "mine (config/my-profiles, git-ignored)", "stock (config/profiles: commit it)"

        def save(name, stock):
            try:
                p = C.save_profile(self.cfg, name, stock=stock)
            except (OSError, C.ConfigError) as e:
                self.notify(str(e), severity="error")
                return
            self.path, self.profile = str(p), name
            self.cfg_name = C.load_profile(name)[1]
            remember("profile", name)
            self.refresh_all()
            self.notify(f"saved profile {name} ({'stock: commit it' if stock else 'mine'})")

        def named(name):
            name = name.strip()
            first = STOCK if name in C.profile_names() else MINE    # (where it came from first)
            self.push_screen(Pick(f"save {name} where", [first, STOCK if first == MINE else MINE],
                                  lambda w: save(name, w == STOCK)))
        default = self.profile or ("" if self.cfg_name == "default" else self.cfg_name)
        self.push_screen(Ask("save profile (name)", default, named))

    def action_publish(self):
        """u: a shipped profile in or out of CI's builds; one of mine is shared first (config/profiles: commit it)"""
        n = self.profile
        try:
            if n is None:
                raise C.ConfigError("not a profile: save it as one first (s), then u")
            shared = n in C.my_profile_names() and n not in C.profile_names()
            if shared:
                C.share_profile(n)
            on = shared or n not in C.published_profiles()
            C.set_published(n, on)
        except (OSError, C.ConfigError) as e:
            self.notify(str(e), severity="error")
            return
        self.notify(f"{n}: " + ("published (CI builds it)" if on else "not published") +
                    (f"; shared to config/profiles/{n}.config" if shared else "") + " - commit it", timeout=8)

    def action_delete(self):
        """d: pick a profile (mine, then shipped; the default and reference profiles are never offered), type yes, it is gone"""
        mine = [n for n in C.my_profile_names() if n not in C.profile_names()]
        names = [f"mine: {n}" for n in mine] + [n for n in C.profile_names() if n not in (C.DEFAULT_PROFILE, C.REFERENCE_PROFILE)]
        if not names:
            self.notify(f"no profile to delete ({C.DEFAULT_PROFILE} stays)", severity="warning")
            return

        def confirm(n):
            n = n.removeprefix("mine: ")
            shipped = n not in mine
            note = " (shipped: git has it back until you commit the deletion)" if shipped else ""
            self.push_screen(Ask(f"delete profile {n}{note}? type yes", "", lambda ans: self.delete_profile(n, ans)))
        self.push_screen(Pick("delete which profile", names, confirm))

    def delete_profile(self, n, answer):
        if answer.strip().lower() != "yes":
            self.notify(f"{n} kept")
            return
        try:
            p = C.delete_profile(n)
        except (OSError, C.ConfigError) as e:
            self.notify(str(e), severity="error")
            return
        if self.profile == n:                            # the menu keeps its values, unnamed: s saves them again
            self.profile, self.path = None, None
            try:
                LAST.unlink()
            except OSError:
                pass
        self.notify(f"deleted {p}")

    def action_write(self):
        def go(p):
            Path(p).parent.mkdir(parents=True, exist_ok=True)
            Path(p).write_text(C.dump(self.cfg, self.cfg_name))
            self.path = p
            self.notify(f"saved {p}")
        self.push_screen(Ask("save .config as", str(self.path or C.CONFIG / "user.config"), go))

    def action_load(self):
        def go(p):
            try:
                self.cfg, nm = C.load(p)
                self.room = RM.NONE
                self.cfg_name = nm or Path(p).stem
                self.path = p
                self.profile = None
                remember("config", p)
            except (OSError, C.ConfigError) as e:
                self.notify(str(e), severity="error")
                return
            self.rebuild()
            self.refresh_all()
        self.push_screen(Ask("load .config", str(self.path or C.CONFIG / "user.config"), go))

    # ---- progress: one bar under the panels, for a build and for a flash
    def progress_show(self, label, value=None):
        """value: 0..100, or None while the length is not known"""
        self.query_one("#prog").add_class("on")
        self.query_one("#prog_label", Label).update(label)
        self.query_one("#prog_bar", ProgressBar).update(total=None if value is None else 100,
                                                        progress=0 if value is None else value)

    def progress_hide(self):
        self.query_one("#prog").remove_class("on")

    def build_line(self, ln):
        """each line of a running build (from its worker thread): a stage line (the classic build) moves the bar; any
        other line (the release build prints none) becomes the bar's label, with the time, on a bar that only moves"""
        st = PG.parse_stage(ln)
        if st:
            self.build_stage = st
            self.call_from_thread(self.build_tick)
            return
        label = PG.build_label(ln)
        now = time.monotonic()
        if label and now - self.build_shown >= 0.1:      # (a burst of lines is not worth a redraw each)
            self.build_last, self.build_shown = label, now
            self.call_from_thread(self.build_tick)

    def build_tick(self):
        """once a second and on each output line, while building: the bar's label (elapsed time, stage or last line)"""
        if not self.building:
            return
        secs = int(time.time() - self.build_t0)
        if self.build_stage:
            n, total, label = self.build_stage
            self.progress_show(f"build {n}/{total}: {label} ({secs} s)", PG.build_percent(n, total))
        else:
            self.progress_show(f"build ({secs} s): {self.build_last or 'starting'}", None)

    def flash_line(self, ln):
        """each line of the running install (from its worker thread): the tool's progress moves the bar"""
        ev = PG.parse_flash(ln)
        if ev:
            pct = self.flash_track.feed(ev)
            self.call_from_thread(self.progress_show, f"flash: {self.flash_track.label} {pct}%", pct)

    def action_build(self, then_emu=False):
        """b: build. -> True when a build started (False: the configuration cannot be built, said in the panel)"""
        err, _, _ = C.validate(self.cfg)
        if err:                                          # kept in the panel until the next b
            self.build_out = "CANNOT BUILD\n" + "\n".join(f"  {e}" for e in err)
            self.refresh_msgs()
            self.notify("; ".join(err), title="cannot build", severity="error", timeout=10)
            return False
        self.source = ST.source_line(C.ROOT)
        self.build_out = ("building... (about 10 s)" + (", then the emulator" if then_emu else "") +
                          (", then the flash (it asks before it writes)" if self.flash_after_build else "") +
                          f"\n  {self.source}")
        self.refresh_msgs()
        if self.building:
            self.notify("already building", title="build", timeout=4)
            return False
        self.cancel_build.clear()
        self.building, self.build_t0, self.build_last, self.build_stage = True, time.time(), "", None
        self.progress_show("build (0 s): starting", None)
        self.run_build(dict(self.cfg), self.cfg_name, then_emu)
        return True

    def action_build_emu(self):
        """E: build, and when the firmware fits, run it in the emulator (tools/optimist.py emu, in the background)"""
        self.action_build(then_emu=True)

    @work(thread=True, exclusive=True)
    def run_build(self, cfg, name, then_emu=False):
        """the build step, in a worker thread. However it ends (done, failed, an exception, quit) it ends: the menu is
        told once (show_build), never left on a bar that does not move"""
        try:
            text, sizes, built = self.build_steps(cfg, name, then_emu)
        except Exception as e:                           # (a bug here must show, not leave the bar running)
            text, sizes, built = f"BUILD FAILED: the builder itself broke: {type(e).__name__}: {e}", None, None
        if self.cancel_build.is_set():                   # (quitting: the app is going away; nothing to show)
            return
        try:
            self.call_from_thread(self.show_build, text, sizes, built, C.cfg_hash(cfg))
        except Exception:                                # (the app ended while this ran)
            pass

    def build_steps(self, cfg, name, then_emu):
        """-> (the panel's text, sizes or None, the Stamp of a package that fits or None)"""
        b = self.budget(cfg)
        fit = b and all(o <= 0 for _, _, o in C.fits(b["total"], cfg).values())
        started = time.time()
        go = lambda measure: C.build(cfg, name, measure=measure, on_line=self.build_line, cancel=self.cancel_build)
        ok, sizes, out = go(not fit)
        if not ok and fit and not self.cancel_build.is_set():    # (the estimate fitted, the exact build did not)
            rok, rout = ok, out
            ok, sizes, out = go(True)
            fit = False
            if ok and sizes and self.sizes_fit(sizes, cfg):      # (the measurement fits: the real build's own failure,
                ok, out = rok, rout                              #  e.g. a check after the link, is the answer, not
                                                                 #  "does not fit"; the measurement's sizes stay for the bars)
        elif ok and not fit and sizes and self.sizes_fit(sizes, cfg):   # (the estimate overflowed, the build fits)
            msizes = sizes
            ok, sizes, out = go(False)
            fit = ok
            if not ok:                                   # (the real link refused what the measurement fitted: its own
                sizes = sizes or msizes                  #  failure is the answer, e.g. a check after the link, not "does
                                                         #  not fit"; the measurement's sizes stay for the bars)
        lines = []
        if sizes:
            for r, (used, cap, over) in C.fits({k: sizes[k] for k in C.REGIONS}, cfg).items():
                lines.append(f"  exact {r:8s} {used:9,d} / {cap:9,d}  " +
                             (f"OVER by {over:,}" if over > 0 else f"{-over:,} free"))
                if r == "sram":
                    lines.append(f"  {'':14s} {C.sram_parts_text(sizes)}")
        pkg = C.build_dir() / "felucca.fwsc"
        keep = ("over", "FAIL", "package", "error", "Error", "ld:", "overflowed", "undefined reference")
        log = C.build_dir() / "builder-last.log"
        try:
            log.write_text(out)
        except OSError:
            log = None
        if ok:
            tail = [ln for ln in out.splitlines() if ln.strip().startswith(keep) or any(k in ln for k in keep[3:])][-12:]
        else:                                            # a failure: the raw lines it ended on (a filter hid ld's own)
            tail = [ln for ln in out.splitlines() if ln.strip() and not ln.startswith("size: kept at")][-25:]
            if log:
                tail.append(f"  full output: {log}")
        if ok:
            res = "BUILD OK" + (" (measurement build: does not fit)" if not fit else "")
        else:
            code = PG.exit_status(out)
            res = f"BUILD FAILED: {PG.failure_reason(out)}" + (f" (exit status {code})" if code is not None else "")
        text = res + "\n" + "\n".join(lines + tail) + f"\n  {self.source}"
        built = None
        if ok and fit and pkg.exists():
            text += f"\n  package: {pkg}"
            sdz = C.sd_zip_of(cfg)
            if sdz:                                      # (a build with SDCARD: configure.py sd_card_zip)
                text += f"\n  SD card zip: {sdz} (unzip it at the SD card's root: every preset and sample set)"
            named = F.last_package(C.build_dir())
            if named and named.stat().st_mtime >= started - 1:
                built = ST.Stamp(named, C.cfg_hash(cfg), name)
                text += "\n  f: Flash to FM-1 (this build only; shows both identities and its commit, asks first)"
            if then_emu:
                text += "\n" + self.launch_emu()
        elif then_emu:
            text += "\n  emulator: not started (no package that fits)"
        stale = ST.changed_code(self.code0)
        if stale:
            text += f"\n  WARNING: the builder's own code changed since it started ({', '.join(stale)}): {ST.RESTART}"
        return text, sizes, built

    def launch_emu(self):
        """the newest named package of this build in the emulator, in the background -> one line for the panel"""
        named = sorted(C.build_dir().glob("optimist-*.fwsc"), key=lambda f: f.stat().st_mtime)
        fw = named[-1] if named else C.build_dir() / "felucca.fwsc"
        cmd = [sys.executable, str(C.ROOT / "tools" / "optimist.py"), "emu", str(fw), "--bg"]
        try:
            r = subprocess.run(cmd, cwd=C.ROOT, capture_output=True, text=True, timeout=900)
        except (OSError, subprocess.TimeoutExpired) as e:
            return f"  emulator: could not start ({e})"
        lines = [ln for ln in (r.stdout + r.stderr).splitlines() if ln.strip()]
        if r.returncode:
            return "  emulator FAILED: " + (lines[-1] if lines else f"exit {r.returncode}")
        return "  emulator: " + (lines[-1] if lines else f"started with {fw.name}")

    @staticmethod
    def sizes_fit(sizes, cfg):
        return all(o <= 0 for _, _, o in C.fits({k: sizes[k] for k in C.REGIONS}, cfg).values())

    def show_build(self, text, sizes, built=None, cfg_hash=None):
        self.building = False
        self.progress_hide()
        if sizes and cfg_hash is not None:               # the panel's bars and overflow lines: this build's sizes now
            self.exact = (cfg_hash, {k: sizes[k] for k in C.REGIONS})
            self.update_budget()
            self.relabel()
            self.refresh_bars()
        self.built = built if text.startswith("BUILD OK") else None
        go, self.flash_after_build = self.flash_after_build, False
        if go and not self.built:
            text += "\n  flash: not started (this build left no package to flash)"
        self.build_out = text                            # stays in the panel until the next b
        self.refresh_msgs()
        failed = not text.startswith("BUILD OK")
        self.notify(text.splitlines()[0], severity="error" if failed else "information", timeout=10 if failed else 5)
        if go and self.built:
            self.action_flash()                          # the build is current now: the usual preflight and question

    # ---- c: the SD card (tools/sd_zip.py, tools/sd_card.py; the user, 2026-11-04)
    def action_sdcard(self):
        """c: the SD card zip of the configuration shown, then where to put it (make sdcard's steps on this screen)"""
        if self.sd_busy:
            self.notify("the SD card is being prepared", title="SD card", timeout=4)
            return
        if not C.card_sets(self.cfg):
            self.sd_say("SD CARD: this configuration is not SD card mode (Memory management > SD CARD MODE): its "
                        "samples and presets are in its flash, the card gets nothing of them", True)
            return
        c = SDZ.content_of(self.cfg)
        self.sd_busy = True
        self.build_out = f"SD card: making the zip ({c.line()})"
        self.refresh_msgs()
        self.progress_show("SD card zip: making it (a few seconds; cached when nothing changed)", None)
        self.run_sd_zip(c)

    @work(thread=True, exclusive=True, group="sdcard")
    def run_sd_zip(self, c):
        """the zip in the build directory (cached by its inputs and the ticks), its entries read, then the picker"""
        try:
            path = SDZ.make(C.build_dir() / C.SD_ZIP, c, echo=False)
            entries = SDC.with_apps(SDC.zip_entries(path), say=lambda text: None)
            vols = SDV.platform_volumes()
        except (OSError, subprocess.CalledProcessError, SystemExit) as e:
            self.call_from_thread(self.sd_say, f"SD CARD FAILED: the zip was not made ({e})", True)
            return
        self.call_from_thread(self.sd_pick, c, path, entries, vols)

    def sd_pick(self, c, path, entries, vols):
        """the picker: the remembered destinations first (the last one highlighted), the other removable FAT volumes,
        another folder, Cancel"""
        self.progress_hide()
        self.sd_zip = (c, path, path.stat().st_size)
        self.refresh_info()
        rows = SDV.choices(SDV.candidates(vols), SDV.load_last(SD_LAST()))
        other = "another folder (type its path)"
        labels = [r.label + ("  (last)" if r.last else "") for r in rows] + [other, "Cancel"]
        start = next((i for i, r in enumerate(rows) if r.last and r.path), len(rows) if not rows else 0)
        self.build_out = f"SD card: the zip is made ({path}, {self.sd_zip[2]:,} B): where should it go?"
        self.refresh_msgs()

        def cancel():
            self.sd_say("SD card: cancelled, nothing written", False)

        def answer(choice):
            if choice == "Cancel":
                cancel()
            elif choice == other:
                self.push_screen(Ask("the folder's path (a card's root: /Volumes/<name>)", "",
                                     lambda p: self.sd_dest(os.path.expanduser(p.strip()), entries, vols, c)
                                     if p.strip() else cancel(), on_cancel=cancel))
            else:
                self.sd_dest(rows[labels.index(choice)].path, entries, vols, c)
        title = (f"SD card: where should the content go?\n{c.line()}\n"
                 f"{len(entries)} files in the zip; only Optimist's factory folders are written, your own files never")
        self.push_screen(Pick(title, labels, answer, start=start,
                              disabled=[i for i, r in enumerate(rows) if not r.path], on_cancel=cancel))

    def sd_dest(self, dest, entries, vols, c):
        ok, msg = SDV.check_dest(dest, vols, folder_ok=True)
        if not ok:
            self.sd_say(f"SD CARD REFUSED\n  {msg}", True)
            return
        self.progress_show("SD card: comparing the card with the zip", None)
        self.run_sd_plan(dest, entries, vols, msg, c)

    @work(thread=True, exclusive=True, group="sdcard")
    def run_sd_plan(self, dest, entries, vols, msg, c):
        try:
            plan = SDC.make_plan(dest, entries)
        except (OSError, SystemExit) as e:
            self.call_from_thread(self.sd_say, f"SD CARD FAILED: the card could not be read ({e})", True)
            return
        self.call_from_thread(self.sd_confirm, dest, entries, vols, msg, plan, c)

    def sd_confirm(self, dest, entries, vols, msg, plan, c):
        """the plan line, then Cancel / Write (Cancel first)"""
        self.progress_hide()
        vol = SDV.volume_at(dest, vols)
        line = SDC.summary_line(vol.name if vol else dest, plan)
        go = f"Write {len(plan.add) + len(plan.replace)} files, remove {len(plan.remove)} factory files"
        if not (plan.add or plan.replace or plan.remove or plan.mkdirs or plan.move):
            self.sd_say(f"SD card: {line}; {plan.unchanged} unchanged: nothing to write", False)
            return
        self.build_out = "SD card: waiting for your answer"
        self.refresh_msgs()

        def answer(choice):
            if choice != go:
                self.sd_say("SD card: cancelled, nothing written", False)
                return
            self.progress_show(f"SD card: writing {dest}", None)
            self.run_sd_write(dest, entries, vol, plan)
        self.push_screen(Pick(f"SD card: {dest}\n  {msg}\n  {line} ({plan.unchanged} unchanged)\n  {c.line()}",
                              ["Cancel", go], answer,
                              on_cancel=lambda: self.sd_say("SD card: cancelled, nothing written", False)))

    @work(thread=True, exclusive=True, group="sdcard")
    def run_sd_write(self, dest, entries, vol, plan):
        try:
            written = SDC.apply(dest, plan, entries)
            SDV.remember(dest, vol, SD_LAST())
        except OSError as e:
            self.call_from_thread(self.sd_say, f"SD CARD FAILED while writing {dest}: {e}", True)
            return
        self.call_from_thread(self.sd_say, f"SD CARD OK: {dest}\n  {len(plan.add)} added, {len(plan.replace)} "
                              f"replaced, {len(plan.remove)} removed, {plan.unchanged} unchanged; {written:,} B written"
                              "\n  eject the card (Finder: the eject button beside it) before pulling it out", False)

    def sd_say(self, text, failed):
        """c's result in the message panel (it stays until the next b or c) and a notice"""
        self.sd_busy = False
        self.progress_hide()
        self.build_out = text
        self.refresh_msgs()
        self.notify(text.splitlines()[0], title="SD card", severity="error" if failed else "information",
                    timeout=10 if failed else 5)

    async def action_quit(self):
        """q, ctrl+c: quit; refused while the FM-1 is being written (a cut-off write leaves it in update mode)"""
        if self.flashing:
            self.notify("flashing: not quitting until the write is done (do not unplug the FM-1)", title="quit refused",
                        severity="warning", timeout=6)
            return
        self.cancel_build.set()                          # (a running build is killed; its thread ends with it)
        self.exit()

    def action_flash(self):
        """F: Flash to FM-1. Only the package this menu's last successful build made, of the configuration shown now,
        by the builder code running now (stamp.refusal; never an older build/optimist-*.fwsc); the FM-1's running
        identity is read first (fm1_install.py --info), then a confirmation screen with the package's commit;
        nothing is written before the answer. With no current build of the configuration shown (none yet, replaced,
        another configuration), f builds it first and then goes on; only a builder whose own code changed since it
        started still refuses (building cannot fix that)"""
        if self.flash_after_build:
            self.notify("already building; the flash follows", title="flash", timeout=4)
            return
        why = ST.refusal(self.built, C.cfg_hash(self.cfg), self.code0)
        if why and not ST.changed_code(self.code0):
            self.flash_after_build = True
            if not self.action_build():
                self.flash_after_build = False
            return
        if why:
            self.build_out = f"FLASH REFUSED\n  {why}"
            self.refresh_msgs()
            self.notify(why, title="flash refused", severity="error", timeout=10)
            return
        pkg = self.built.package
        self.build_out = f"flash: reading the FM-1's identity... ({pkg.name})"
        self.refresh_msgs()
        self.progress_show("flash: reading the FM-1's identity", None)
        self.flash_queue, self.flash_series = (), ()
        self.run_flash_preflight(pkg)

    @work(thread=True, exclusive=True, group="flash")
    def run_flash_preflight(self, pkg, port=None):
        self.series_port = port
        try:
            plan = F.preflight(pkg, port)
        except F.SeveralFM1 as e:                       # (several FM-1s: which one, then the preflight again on its port)
            self.call_from_thread(self.flash_pick_port, pkg, e.ports)
            return
        except F.FlashError as e:
            self.call_from_thread(self.flash_done, f"FLASH REFUSED\n  {e}", True)
            return
        self.call_from_thread(self.flash_confirm, plan)

    def flash_pick_port(self, pkg, ports):
        self.progress_hide()
        self.build_out = "flash: several FM-1s connected, waiting for your answer"
        self.refresh_msgs()

        every = f"All {len(ports)}, one after the other ({', '.join(ports)})"

        def answer(choice):
            if choice == "Cancel":
                self.flash_done("flash cancelled; nothing was written", False)
                return
            first = choice
            if choice == every:                          # (each unit: its own identity read and its own confirmation)
                first, self.flash_queue = ports[0], tuple(ports[1:])
            self.progress_show(f"flash: reading {first}'s identity", None)
            self.run_flash_preflight(pkg, first)
        self.push_screen(Pick("Several FM-1s are connected: which one?", ["Cancel", every, *ports], answer))

    def flash_confirm(self, plan):
        self.progress_hide()
        self.build_out = "flash: waiting for your answer"
        self.refresh_msgs()
        title = f"Flash to FM-1{self.series_label(plan.port)}\n\n" + "\n".join(plan.lines())
        mboot = (f"Update m-bootloader to {MFB.MBOOT_RELEASE['version']} too, if older" if plan.boot == "mboot" else
                 "Install m-bootloader too") + ": download mode (M-Flasher, a full backup first)"
        go = ("Flash anyway (the FM-1 may refuse it)" if plan.warn else
              "Flash anyway (a new memory layout: backed up first?)" if plan.layout_known else
              "Flash with m-bootloader: download mode (M-Flasher, a full backup first)" if plan.download and plan.wants_mboot
              else "Flash through download mode (a full backup first)" if plan.download else "Flash over USB-MIDI")
        offer_mboot = not plan.download                  # (USB-MIDI first: m-bootloader only as its own, explicit entry)
        ask = plan.download and plan.settings is not None and plan.settings.ask   # (keep or erase the settings: asked)
        wipe_first = ask and plan.settings.default == "wipe"
        sets = ([f"{go}, erase settings and pairings" + (" (suggested)" if wipe_first else ""),
                 f"{go}, keep settings and pairings" + ("" if wipe_first else " (suggested)")] if ask else [go])
        if wipe_first is False and ask:
            sets.reverse()

        def answer(choice):
            p = F.install_mboot(plan) if choice == mboot else plan
            if "erase settings" in choice:
                p = F.with_settings(p, "wipe")
            elif "keep settings" in choice:
                p = F.with_settings(p, "keep")
            self.flash_answer(p, choice.startswith(("Flash", "Install", "Update")))
        self.push_screen(Pick(title, ["Cancel", *sets, *([mboot] if offer_mboot else [])], answer))

    def flash_answer(self, plan, yes):
        if not yes:
            self.flash_done("flash cancelled; nothing was written", False)
            return
        try:
            question = F.mflasher_question(plan)
        except F.FlashError as e:
            self.flash_done(f"FLASH REFUSED\n  {e}", True)
            return
        if question:       # download mode and no M-Flasher here: asked once, fetched, then on
            def fetch_answer(choice):
                if choice.startswith("Download"):
                    self.fetch_mflasher(plan)
                else:
                    self.flash_done("flash cancelled; M-Flasher was not downloaded, nothing was written", False)
            self.push_screen(Pick(question, ["Download it, then go on with the flash", "Cancel"], fetch_answer))
            return
        self.flash_go(plan)

    @work(thread=True, exclusive=True, group="mfget")
    def fetch_mflasher(self, plan):
        self.call_from_thread(self.progress_show, "downloading M-Flasher", None)
        lines = []
        try:
            F.ensure_mflasher(plan, lambda _q: True, lines.append)
        except F.FlashError as e:
            self.call_from_thread(self.flash_done, f"FLASH REFUSED\n  {e}", True)
            return
        self.call_from_thread(self.notify, "\n".join(lines), title="M-Flasher", timeout=30)
        self.call_from_thread(self.flash_go, plan)

    def flash_go(self, plan):
        self.flashing = True
        self.build_out = "flashing... do not unplug the FM-1 (about a minute)"
        self.refresh_msgs()
        self.flash_track = PG.FlashTracker()
        self.progress_show("flash: starting", None)
        self.run_flash(plan)

    @work(thread=True, exclusive=True, group="flash")
    def run_flash(self, plan):
        try:
            rc, out = F.install(plan, on_line=self.flash_line)
        except F.FlashError as e:
            self.call_from_thread(self.flash_done, f"FLASH FAILED\n  {e}", True)
            return
        tail = [ln for ln in out.replace("\r", "\n").splitlines() if ln.strip()][-6:]
        if rc:
            text = f"FLASH FAILED (exit {rc})\n" + "\n".join(f"  {ln}" for ln in tail) + f"\n  {F.RECOVER}"
        else:
            text = "FLASH OK\n" + "\n".join(f"  {ln}" for ln in tail)
        self.call_from_thread(self.flash_done, text, rc != 0)

    def series_label(self, port):
        """' FM1-620C (1 of 2)' while flashing several one after the other, else the port's name or nothing"""
        if not self.flash_queue and not self.flash_series:
            return f" {port}" if port else ""
        n = len(self.flash_series) + 1
        return f" {port} ({n} of {n + len(self.flash_queue)})"

    def flash_done(self, text, failed):
        """one flash ended (written, failed, refused or cancelled); in a series ("All") the next FM-1 is read next,
        unless this one failed or was cancelled: then the rest is not flashed and the panel says which"""
        self.flashing = False
        self.progress_hide()
        if self.flash_queue or self.flash_series:
            port = self.series_port
            self.flash_series = (*self.flash_series, (port, text.splitlines()[0]))
            rest, self.flash_queue = self.flash_queue, ()
            stop = failed or text.startswith("flash cancelled")
            if rest and not stop:
                self.flash_queue = rest[1:]
                self.build_out = text + f"\n\nnext: {rest[0]}"
                self.refresh_msgs()
                self.progress_show(f"flash: reading {rest[0]}'s identity", None)
                self.run_flash_preflight(self.built.package, rest[0])
                return
            done = "\n".join(f"  {p}: {line}" for p, line in self.flash_series)
            left = f"\n  not flashed: {', '.join(rest)}" if rest else ""
            text = text + f"\n\nseries:\n{done}{left}"
            self.flash_series = ()
        self.build_out = text
        self.refresh_msgs()
        self.notify(text.splitlines()[0], title="flash", severity="error" if failed else "information",
                    timeout=10 if failed else 5)


class _Lazy:
    """a tools/ module imported when first used (tools/ is on the path once the imports above ran)"""
    def __init__(self, name):
        self.name = name

    def __getattr__(self, attr):
        return getattr(importlib.import_module(self.name), attr)


MFB = _Lazy("mflasher")                              # (m-bootloader's pinned version)
SDC, SDV, SDZ = _Lazy("sd_card"), _Lazy("sd_card_volumes"), _Lazy("sd_zip")   # (make sdcard's, the volumes', the zip's)


def SD_LAST():
    """the last SD card destinations' file (sd_card_volumes.py LAST_FILE, read when used: a test stands one in)"""
    return SDV.LAST_FILE


@functools.lru_cache(maxsize=32)
def card_estimate(c):
    """sd_zip.estimate, once a content (the sources' headers read)"""
    return tuple(SDZ.estimate(c))


def human(n):
    return f"{n / 1024 / 1024:.1f} MB" if n >= 1024 * 1024 else f"{n / 1024:.0f} KB"


PUBLISHED = "  (published)"                  # the profile list's mark
LAST = C.CONFIG / "last-used.txt"     # (a worktree: the main checkout's) what the menu opened with last time (git-ignored)


def remember(kind, value):
    """kind: "profile" (a shipped or my profile name) or "config" (a .config path)"""
    try:
        LAST.parent.mkdir(parents=True, exist_ok=True)
        LAST.write_text(f"{kind}\n{value}\n")
    except OSError:
        pass


def recall():
    """-> (cfg, name, path, profile) of the last profile or .config the menu used, else the default profile"""
    try:
        kind, value = LAST.read_text().splitlines()[:2]
        if kind == "profile":
            cfg, name = C.load_profile(value)
            return cfg, name, None, value
        if kind == "config":
            cfg, name = C.load(value)
            return cfg, name or Path(value).stem, value, None
    except (OSError, ValueError, C.ConfigError):
        pass
    try:
        cfg, name = C.load_profile(C.DEFAULT_PROFILE)       # never used before: the default profile (mots-config)
        return cfg, name, None, C.DEFAULT_PROFILE
    except (OSError, C.ConfigError):
        return None, "default", None, None


def main(argv):
    cfg, name, path, profile = None, "default", None, None
    if len(argv) >= 2 and argv[0] == "--config":
        path = argv[1]
        cfg, name = C.load(path)
        name = name or Path(path).stem
        remember("config", path)
    elif len(argv) >= 2 and argv[0] == "--profile":
        cfg, name = C.load_profile(argv[1])
        profile = argv[1]
        remember("profile", argv[1])
    else:
        cfg, name, path, profile = recall()        # no argument: where you left off
    Builder(cfg, name, path, profile).run()


if __name__ == "__main__":
    main(sys.argv[1:])
