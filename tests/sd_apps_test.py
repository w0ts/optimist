# SPDX-License-Identifier: GPL-3.0-only
"""tools/sd_apps.py and its part of make sdcard, without a network: every app of a made-up m-apps release on a folder
standing in for the card, the next release's, no network, and packages that are not what they should be"""
import hashlib
import io
import json
import sys
import tarfile
import tempfile
import urllib.error
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import sd_apps as A  # noqa: E402
import sd_card as S  # noqa: E402
import sd_firmwares as F  # noqa: E402


def tar(files, kind=tarfile.REGTYPE):
    out = io.BytesIO()
    with tarfile.open(fileobj=out, mode="w", format=tarfile.USTAR_FORMAT) as t:
        for name, data in files.items():
            info = tarfile.TarInfo(name)
            info.size, info.type = (len(data) if kind == tarfile.REGTYPE else 0), kind
            t.addfile(info, io.BytesIO(data))
    return out.getvalue()


LAUNCHER = {"MENU.BIN": b"menu", "LAUNCH.BIN": b"launch", "NOTICE.TXT": b"MIT"}


def release(tag, packages, digests=None):
    """-> a fetch() serving it"""
    files = {f"{n}-fm1.tar": d for n, d in packages.items()}
    files["mp3-smk37.tar"] = b"another unit's"
    assets = [{"name": n, "browser_download_url": f"https://x/{tag}/{n}",
               "digest": (digests or {}).get(n, "sha256:" + hashlib.sha256(d).hexdigest())} for n, d in files.items()]
    pages = {A.RELEASE: json.dumps({"tag_name": tag, "assets": assets}).encode(),
             **{f"https://x/{tag}/{n}": d for n, d in files.items()}}
    return pages.__getitem__


def offline(url):
    raise urllib.error.URLError("no network")


def refused(fn, *a, **k):
    try:
        fn(*a, **k)
    except A.AppsError:
        return True
    return False


def put(card, entries):
    plan = S.make_plan(card, entries)
    S.apply(card, plan, entries)
    return plan


ONE = {"mboot": tar(LAUNCHER), "mp3": tar({"BOOT.APP": b"mp3 1", "META.TXT": b"name=MP3"}), "looper": tar({"BOOT.APP": b"t"})}
TWO = {"mboot": tar({**LAUNCHER, "MENU.BIN": b"menu 2"}), "mp3": tar({"BOOT.APP": b"mp3 2"}), "radio": tar({"BOOT.APP": b"r"})}


def test_every_app_then_the_next_release():
    with tempfile.TemporaryDirectory() as t:
        card, cache = Path(t) / "card", Path(t) / "cache"
        for rel, data in {"WIFI.TXT": b"mine", "MBOOT/SLOTS/FM1/SLOT0001.SLT": b"saved", "MBOOT/APPS/MINE/BOOT.APP": b"my own",
                          "MBOOT/APPS/LOOPER/SONGS.DAT": b"the app's"}.items():
            (card / rel).parent.mkdir(parents=True, exist_ok=True)
            (card / rel).write_bytes(data)
        tag, one = A.latest(release("v1", ONE), cache)
        assert tag == "v1" and A.names(one) == ["LOOPER", "MP3"], (tag, A.names(one))
        assert not any("SMK" in rel.upper() for rel in one)
        put(card, one)
        assert (card / "MBOOT/MENU.BIN").read_bytes() == b"menu" and (card / "MBOOT/APPS/MP3/BOOT.APP").read_bytes() == b"mp3 1"
        again = S.make_plan(card, one)
        assert not (again.add or again.replace or again.remove), again
        _, two = A.latest(release("v2", TWO), cache)
        plan = put(card, two)
        assert plan.remove == ["MBOOT/APPS/LOOPER/BOOT.APP", "MBOOT/APPS/MP3/META.TXT"], plan.remove
        assert (card / "MBOOT/APPS/RADIO/BOOT.APP").read_bytes() == b"r" and (card / "MBOOT/MENU.BIN").read_bytes() == b"menu 2"
        for rel, data in {"WIFI.TXT": b"mine", "MBOOT/SLOTS/FM1/SLOT0001.SLT": b"saved", "MBOOT/APPS/MINE/BOOT.APP": b"my own",
                          "MBOOT/APPS/LOOPER/SONGS.DAT": b"the app's"}.items():
            assert (card / rel).read_bytes() == data, rel


def test_the_demos_are_left_out_and_leave_a_card_that_has_them():
    with tempfile.TemporaryDirectory() as t:
        card, demos = Path(t) / "card", {"hello": tar({"BOOT.APP": b"h"}), "tone": tar({"BOOT.APP": b"t"})}
        saved, A.SKIP = A.SKIP, set()
        try:
            _, before = A.latest(release("v1", {**ONE, **demos}), Path(t) / "c")
        finally:
            A.SKIP = saved
        put(card, before)
        assert (card / "MBOOT/APPS/TONE/BOOT.APP").is_file()
        for get in (offline, release("v1", {**ONE, **demos})):
            _, now = A.latest(get, Path(t) / "c", lambda text: None)
            assert A.names(now) == ["LOOPER", "MP3"], A.names(now)
        put(card, now)
        assert sorted(p.name for p in (card / "MBOOT/APPS").iterdir()) == ["LOOPER", "MP3"]


def test_no_network():
    with tempfile.TemporaryDirectory() as t:
        said = []
        assert A.latest(offline, Path(t) / "c", said.append) == (None, {}) and "left as it is" in said[0]
        _, one = A.latest(release("v1", ONE), Path(t) / "c")
        tag, same = A.latest(offline, Path(t) / "c", said.append)
        assert tag == "v1" and same == one
        (Path(t) / "c/v1/mp3-fm1.tar").write_bytes(b"damaged")
        assert refused(A.latest, offline, Path(t) / "c", said.append)
        card = Path(t) / "card"
        put(card, one)
        assert not S.make_plan(card, {}).remove              # (nothing fetched: the card's apps stay)


def test_bad_releases():
    boot = {"BOOT.APP": b"x"}
    bad = {"a path out of the folder": tar({"../../WIFI.TXT": b"x", **boot}), "an absolute path": tar({"/BOOT.APP": b"x"}),
           "a folder in it": tar({"SUB/BOOT.APP": b"x"}), "a lower-case name": tar({"boot.app": b"x"}),
           "a link": tar(boot, tarfile.SYMTYPE), "no app": tar({"META.TXT": b"x"}), "not a tar": b"x" * 600}
    with tempfile.TemporaryDirectory() as t:
        for i, (what, data) in enumerate(bad.items()):
            assert refused(A.latest, release("v1", {**ONE, "mp3": data}), Path(t) / str(i)), what
        assert refused(A.latest, release("v1", ONE, {"mp3-fm1.tar": "sha256:" + "0" * 64}), Path(t) / "h")
        assert not (Path(t) / "h/v1/mp3-fm1.tar").exists()
        assert refused(A.latest, release("v1", ONE, {"mp3-fm1.tar": None}), Path(t) / "n")
        assert refused(A.latest, release("../v1", ONE), Path(t) / "g")
        assert refused(A.latest, release("v1", {k: v for k, v in ONE.items() if k != "mboot"}), Path(t) / "l")


def test_a_card_s_manifest_is_not_trusted():
    with tempfile.TemporaryDirectory() as t:
        card = Path(t) / "card"
        _, one = A.latest(release("v1", ONE), Path(t) / "c")
        put(card, one)
        (card / "WIFI.TXT").write_bytes(b"mine")
        (Path(t) / "outside").write_bytes(b"x")
        (card / A.MANIFEST).write_text(json.dumps({"files": ["WIFI.TXT", "../outside", "Optimist/readme.txt", 3]}))
        assert S.make_plan(card, one).remove == []
        (card / A.MANIFEST).write_text("{")
        assert S.make_plan(card, one).remove == []


def test_it_takes_our_menu_s_place():
    saved = A.latest
    with tempfile.TemporaryDirectory() as t:
        A.latest = lambda say=print: saved(release("v1", ONE), Path(t) / "c", say)
        try:
            zipped = {S.sd_zip.STAGE2_REL: b"ours", "Optimist/readme.txt": ("a" + S.sd_zip.README_STAGE2).encode()}
            got = S.with_apps(zipped, say=lambda text: None)
            assert got[S.sd_zip.STAGE2_REL] == b"menu" and b"m-apps" in got["Optimist/readme.txt"]
            assert zipped[S.sd_zip.STAGE2_REL] == b"ours"
            A.latest = lambda say=print: (None, {})
            assert S.sd_zip.STAGE2_REL not in S.with_apps(zipped, say=lambda text: None)
        finally:
            A.latest = saved


def test_firmwares_for_the_slots_app():
    with tempfile.TemporaryDirectory() as t:
        card = Path(t)
        assert F.folders(card) == [F.FOLDER]
        (card / "MBOOT").mkdir()
        (card / F.LAUNCHER).write_bytes(b"x")
        assert F.folders(card) == [F.FOLDER, F.SLOTS]
        src = card / "src"
        src.write_bytes(b"one")
        (card / F.SLOTS).mkdir(parents=True)
        (card / F.SLOTS / "SLOT0001.SLT").write_bytes(b"saved")
        F.sync_card(card, [({"label": "A 1", "sha256": F.sha256(b"one")}, src)], F.SLOTS)
        assert (card / F.SLOTS / "A 1.fwsc").read_bytes() == b"one" and (card / F.SLOTS / "SLOT0001.SLT").is_file()


for name, fn in sorted(globals().copy().items()):
    if name.startswith("test_"):
        fn()
        print("ok", name)
print("sd_apps_test: passed")
