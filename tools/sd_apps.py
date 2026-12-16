# SPDX-License-Identifier: GPL-3.0-only
"""Julius Vitkauskas' m-apps on the SD card (the user, 2026-12-16): the launcher m-bootloader's SD CARD item starts
(MBOOT/MENU.BIN, LAUNCH.BIN) and every app of the newest release, for `make sdcard` (tools/sd_card.py).

No list of apps here, but the two demos left out (SKIP): each other <app>-fm1.tar of https://github.com/jvitkauskas/m-apps/releases/latest goes to
MBOOT/APPS/<APP>/, mboot-fm1.tar to MBOOT/. Each download is checked against the release's SHA-256 and kept in
build/sd-mapps/<tag>/; with no network the last release fetched is used, checked again. The files come with their own
licences (MIT and others: NOTICE.TXT beside each), downloaded for the card, never stored in this repository.

MBOOT/_mapps.json on the card names the files written, so an app a later release drops goes; an app put there by hand,
an app's own files, WIFI.TXT and the Slots app's saved firmware (MBOOT/SLOTS) are never written or removed."""
import hashlib
import io
import json
import re
import tarfile
import urllib.error
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
RELEASE = "https://api.github.com/repos/jvitkauskas/m-apps/releases/latest"
CACHE = ROOT / "build" / "sd-mapps"
AGENT = "optimist-sd-apps"
TOP = "MBOOT"
MANIFEST = f"{TOP}/_mapps.json"
LAUNCHER = "mboot"                                   # (mboot-fm1.tar: the launcher's, for MBOOT itself)
SKIP = {"hello", "tone"}                            # (his demos; the user, 2026-12-16: not on the card)
NEEDED = {f"{TOP}/MENU.BIN", f"{TOP}/LAUNCH.BIN"}
MAX_FILE = 4 << 20                                   # (an app is 0x4F000 B at most: its launcher refuses more)
ASSET = re.compile(r"([a-z0-9_-]{1,8})-fm1\.tar")
NAME = r"[A-Z0-9_~-]{1,8}(?:\.[A-Z0-9_~-]{1,3})?"    # (8.3 in capitals, as the release makes every name)
OURS = re.compile(rf"{TOP}/(?:_mapps\.json|{NAME}|APPS/{NAME}/{NAME})")


class AppsError(Exception):
    """the release, or a file of it, is not what it should be"""


def is_ours(rel):
    """a path make sdcard may write for m-apps: a file of MBOOT/ or of MBOOT/APPS/<APP>/"""
    return OURS.fullmatch(rel) is not None


def fetch(url):
    request = urllib.request.Request(url, headers={"User-Agent": AGENT})
    with urllib.request.urlopen(request, timeout=60) as reply:
        data = reply.read(MAX_FILE + 1)
    if len(data) > MAX_FILE:
        raise AppsError(f"{url}: larger than {MAX_FILE:,} B")
    return data


def release_of(answer):
    """GitHub's answer -> {"tag", "assets": {name: {"url", "sha256"}}}: the FM-1's packages"""
    tag = answer.get("tag_name") or ""
    if not re.fullmatch(r"[A-Za-z0-9._-]{1,40}", tag) or tag.startswith("."):
        raise AppsError(f"the m-apps release has no usable tag ({tag!r})")
    assets = {}
    for a in answer.get("assets") or []:
        m = ASSET.fullmatch(a["name"])
        if not m or m[1] in SKIP:
            continue
        digest = a.get("digest") or ""
        if not digest.startswith("sha256:"):
            raise AppsError(f"{a['name']}: the release gives no SHA-256")
        assets[a["name"]] = {"url": a["browser_download_url"], "sha256": digest[7:].lower()}
    if f"{LAUNCHER}-fm1.tar" not in assets or len(assets) < 2:
        raise AppsError(f"m-apps {tag}: no launcher or no apps for the FM-1 in the release")
    return {"tag": tag, "assets": assets}


def asset(folder, name, want, get):
    """the package from the cache, or fetched; its SHA-256 checked either way"""
    path = folder / name
    if path.is_file() and hashlib.sha256(path.read_bytes()).hexdigest() == want["sha256"]:
        return path.read_bytes()
    try:
        data = get(want["url"])
    except (urllib.error.URLError, TimeoutError, ConnectionError) as e:
        raise AppsError(f"{name}: not downloaded ({e}): run it again") from e
    if hashlib.sha256(data).hexdigest() != want["sha256"]:
        raise AppsError(f"{name}: its SHA-256 differs from the release's: not kept")
    folder.mkdir(parents=True, exist_ok=True)
    part = path.with_name(name + ".part")
    part.write_bytes(data)
    part.replace(path)
    return data


def unpack(name, data):
    """a package -> {path on the card: bytes}. Plain files alone, each name 8.3: nothing can land elsewhere"""
    app = ASSET.fullmatch(name).group(1)
    base = TOP if app == LAUNCHER else f"{TOP}/APPS/{app.upper()}"
    files = {}
    try:
        with tarfile.open(fileobj=io.BytesIO(data), mode="r:") as tar:
            for m in tar:
                rel = f"{base}/{m.name}"
                if not m.isfile() or not is_ours(rel) or m.size > MAX_FILE:
                    raise AppsError(f"{name}: an entry that does not belong on the card: {m.name!r}")
                files[rel] = tar.extractfile(m).read()
    except tarfile.TarError as e:
        raise AppsError(f"{name}: not a tar ({e})") from e
    if app != LAUNCHER and f"{base}/BOOT.APP" not in files:
        raise AppsError(f"{name}: no BOOT.APP in it")
    return files


def latest(get=fetch, cache=CACHE, say=print):
    """-> (the release's tag, {path on the card: bytes}): the newest release, else (no network) the last one fetched;
    (None, {}): neither"""
    cache = Path(cache)
    note = cache / "latest.json"
    try:
        release = release_of(json.loads(get(RELEASE)))
    except (urllib.error.URLError, TimeoutError, ConnectionError) as e:
        if not note.is_file():
            say(f"m-apps: not reached ({e}) and none fetched before: the card's MBOOT folder is left as it is")
            return None, {}
        release = json.loads(note.read_text())
        say(f"m-apps: not reached ({e}): the last release fetched, {release['tag']}")
    files = {}
    for name, want in sorted(release["assets"].items()):
        if ASSET.fullmatch(name)[1] in SKIP:         # (a release noted before they were left out)
            continue
        files.update(unpack(name, asset(cache / release["tag"], name, want, get)))
    if not NEEDED <= files.keys():
        raise AppsError(f"m-apps {release['tag']}: {', '.join(sorted(NEEDED - files.keys()))} missing from the release")
    note.parent.mkdir(parents=True, exist_ok=True)
    note.write_text(json.dumps(release, indent=1) + "\n")
    manifest = json.dumps({"tag": release["tag"], "files": sorted(files)}, indent=1) + "\n"
    return release["tag"], {**files, MANIFEST: manifest.encode()}


def names(entries):
    """-> the apps' folders among the entries"""
    return sorted({rel.split("/")[2] for rel in entries if rel.startswith(f"{TOP}/APPS/")})


def dropped(root, entries):
    """-> the files an earlier run wrote on the card that this release no longer has (its manifest; only m-apps' own
    paths are believed). No m-apps in the entries: nothing"""
    note = Path(root) / MANIFEST
    if MANIFEST not in entries or not note.is_file():
        return []
    try:
        old = json.loads(note.read_text())["files"]
    except (ValueError, KeyError, TypeError):
        return []                                    # (damaged: nothing is removed, and it is written afresh)
    return sorted(rel for rel in old if isinstance(rel, str) and is_ours(rel) and rel not in entries
                  and (Path(root) / rel).is_file())
