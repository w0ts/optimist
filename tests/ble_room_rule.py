# SPDX-License-Identifier: GPL-3.0-only OR MPL-2.0
"""The rule "BLE replaces samples" as docs/BUILDER.md states it, computed from the budget (costs.json) alone and not
from tools/builder/room.py, for tests/builder_test.py and tests/builder_menu_test.py: where the build with BLE
overflows, ONE item goes, the smallest single item that frees enough of every region that overflows, the sample sets
first and then the other items (FLUTE, the default choice, when it alone is enough). Nothing is pinned: the figures
are costs.json's as they are. The importing test imports builder_path first, which puts tools/builder on sys.path."""
import configure as C
import core as K
import registry as R

DEFAULT = "SET_FLUTE"


def off_value(key):
    it = R.ITEMS[key]
    if not it.is_choice:
        return 0
    off = [v for v, label in it.choices if label == "off" or label.startswith("off:")]     # (core.off_value: a choice's own "off"
    if off:                                                                                  # first, since 2026-10-24; X909_CYM 0)
        return off[0]
    return K.SMALLEST.get(key, min((c[0] for c in it.choices), key=lambda v: v if v else 1 << 30))


def expected_room(cfg, costs):
    """cfg has BLE on -> (over, order, chosen): by how much it overflows (margin included, as --fit), the items whose
    removal alone covers it in the rule's order, and the one BLE takes (None: nothing overflows, or no single item)"""
    over = C.over_any(cfg, costs)
    sav = C.savings_of(cfg, costs)
    order = [k for k, v in sav.items() if k != "BLE" and R.ITEMS[k].parent != "BLE" and over and   # (nor BLE's own options)
             all(v[r] >= n for r, n in over.items()) and
             not C.validate(dict(cfg, **{k: off_value(k)}))[0] and
             not C.over_any(dict(cfg, **{k: off_value(k)}), costs)]          # (and the build fits without it)
    order.sort(key=lambda k: (not k.startswith("SET_"), sav[k]["flash"], k))
    chosen = (DEFAULT if DEFAULT in order else order[0]) if order else None
    return over, order, chosen


def with_ble(base, opt):
    """the profile with BLE ticked; opt: with one of BLE's own options too (BLE_BOND; BLE_DIAG until it was retired,
    2026-10-29)"""
    return dict(base, BLE=1, **({"BLE_BOND": 1} if opt else {}))
