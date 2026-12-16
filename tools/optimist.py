#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Optimist firmware: one entry point on macOS, Linux and Windows (no sh or make needed; BUILDING.md).

The firmware these commands build is the release: Optimist as an fm1-base app (the submodule fm1base/, tools/fm1base.py;
docs/BUILDING.md, "The release build"). --classic (before or after the command) builds, packages and tests Optimist's own
firmware instead (what the main branch still ships).

  python tools/optimist.py setup [--check] [--yes]       check and fetch what the build and the emulator need
  python tools/optimist.py builder [--profile P | --config F]   the interactive builder menu
  python tools/optimist.py build [--profile P | --config F] [--set KEY=V ...] [--release X.Y] [--measure]
  python tools/optimist.py package [--profile P | --config F] [--out DIR] [--summary FILE]
  python tools/optimist.py config ...                    the builder without the menu (--list, --budget, --fit,
                                                         --write; tools/builder/configure.py --help)
  python tools/optimist.py cloud-key [PROFILE | FILE] [--commit SHA] [--strict] [--json]
                                                         a cloud build's cache key and the canonical configuration
  python tools/optimist.py flash [PACKAGE.fwsc | --no-build] [--profile P | --config F] [--port NAME] [--yes]
                                                         install a build on an FM-1 over USB-MIDI: builds the
                                                         profile first unless a PACKAGE is given (--no-build: the
                                                         newest build/optimist-*.fwsc as it is); asks first
  python tools/optimist.py emu [FIRMWARE] [--cpu MHZ] [--bg] [--list] [--update]
  python tools/optimist.py web [--port N] [--no-open] [--sim] [--profile P | --config F]   the local installer, builder,
                                                         simulator and web editor: builds the site (no firmware in it:
                                                         cloud builds or a .fwsc of yours; the local simulator, built
                                                         with --sim or when asked), serves it on 127.0.0.1:8766
  python tools/optimist.py cpu [SECONDS] [--port P] [--csv F]   the audio load of a real FM-1 (its CDC console)
  python tools/optimist.py test [--python]               the host tests: Optimist's own and fm1-base's (the release's)
                                                         (--python: Optimist's Python ones only)
  python tools/optimist.py gate [--config F] [--set K=V] [--emu]   the integrator's gate (tools/gate.py --help)
  python tools/optimist.py emu-check [FIRMWARE] [--only C]   the emulator smoke checks (tests/emu/run.py --help)
  python tools/optimist.py toolchain                     which toolchain and SDK a build would use

The compiler is pi32v2-llvm, run natively (Linux x86-64, macOS arm64): setup downloads it. Exit status 0 = done,
1 = failed, 2 = usage or configuration error.

Non-interactive use (scripts, CI): write a .config (KEY=value lines, tools/builder/registry.py
keys), then `package --config my.config --out DIR --summary result.json`.
"""
import argparse
import contextlib
import io
import json
import os
import shutil
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE / "builder"))
import configure as C
import deps
import toolchain as TC

DEFAULT_PROFILE = C.DEFAULT_PROFILE            # mots-config: what build, builder and make use without a profile
REFERENCE_PROFILE = C.REFERENCE_PROFILE        # mots-config: the profile the host tests, the gate and the emulator checks build
PY_TESTS = ("tests/builder_test.py", "tests/builder_core_test.py", "tests/builder_flash_guard_test.py",
            "tests/builder_progress_test.py", "tests/optimist_cli_test.py", "tests/fm1base_test.py", "tests/install_test.py", "tests/port_names_test.py",
            "tests/rescue_test.py", "tests/rescue_any_test.py", "tests/anyflash_test.py", "tests/mflasher_get_test.py", "tests/sdcard_page_test.py",
            "tests/sd_apps_test.py", "tests/sd_firmwares_test.py",
            "tests/icons_test.py", "tests/fm1_cpu_test.py", "tests/ble_rf_capture_test.py",
            "tests/emu_driver_once_test.py", "tools/doc_coverage.py")


# ---- the configuration from the command line

def add_config_args(p):
    g = p.add_mutually_exclusive_group()
    g.add_argument("--profile", help=f"a profile from config/profiles (default {DEFAULT_PROFILE}): "
                   + ", ".join(C.profile_names()))
    g.add_argument("--config", help="a .config file (the menu's save, or written by a script)")
    g.add_argument("--defaults", action="store_true", help="every registry default (what the host tests expect)")
    p.add_argument("--set", action="append", metavar="KEY=V", help="change one item (repeatable)")
    p.add_argument("--name", help="the configuration's name (BUILD SysEx, package name)")
    p.add_argument("--ble-drop", metavar="ITEM", help=C.BLE_DROP_HELP)


def load_config(a):
    """-> (cfg, name); configure.ConfigError for a bad profile, file or --set"""
    defaults = getattr(a, "defaults", False)
    ns = argparse.Namespace(config=a.config, set=a.set, name=a.name, ble_drop=getattr(a, "ble_drop", None),
                            profile=a.profile or (None if a.config or defaults else DEFAULT_PROFILE))
    try:
        return C.resolve_cli(ns)
    except FileNotFoundError as e:
        raise C.ConfigError(f"{e.filename}: no such file")


# ---- commands

def cmd_setup(a):
    import setup_env
    return setup_env.run(fetch=not a.check, yes=a.yes, emulator=not a.no_emu)


def cmd_toolchain(_a):
    try:
        print(f"toolchain  {TC.resolve().describe()}")
        ok = True
    except TC.ToolchainError as e:
        print(f"toolchain  none: {e}")
        ok = False
    sdk = TC.sdk_dir()
    missing = TC.sdk_missing(sdk)
    print(f"SDK files  {sdk}" + (f" (missing {', '.join(missing)})" if missing else ""))
    print(f"Pillow     {'yes' if TC.have_module('PIL.Image') else 'no'} ({sys.executable}); build Python "
          f"{C.build_python()}")
    return 0 if ok and not missing else 1


def cmd_builder(a):
    if not deps.venv_ready():
        print("builder: first run, making the venv (Textual, Pillow)")
        try:
            deps.make_venv()
        except deps.FetchError as e:
            print(f"builder: {e}", file=sys.stderr)
            return 1
    args = [str(deps.venv_python()), str(HERE / "builder" / "menu.py")]
    if a.config:
        args += ["--config", a.config]
    elif a.profile:
        args += ["--profile", a.profile]
    return run_or_exec(args)


def run_or_exec(args):
    sys.stdout.flush()
    if os.name == "nt":
        return subprocess.call(args)
    os.execv(args[0], args)


def say_flavour():
    print("firmware: " + ("classic (Optimist's own build)" if C.classic() else "the release (Optimist on fm1-base, fm1base/)"),
          flush=True)


def cmd_build(a):
    cfg, name = load_config(a)
    say_flavour()
    started = time.time()
    extra = ["--release", a.release] if a.release else []
    ok, sizes, _ = C.build(cfg, name, measure=a.measure, extra=extra, echo=True)
    if sizes:
        print("exact:   " + ", ".join(f"{b} {u:,} of {cap:,}" for b, (u, cap, _) in C.fits(sizes, cfg).items())
              + " (" + ", ".join(f"{r} {sizes[r]:,}" for r in C.REGIONS if r != "flash") + ")")
    sdz = C.sd_zip_of(cfg) if ok and not a.measure else None   # (a build with SDCARD: its zip, said by the build)
    C._summary(a.summary, {"ok": ok, "name": name, "hash": f"{C.cfg_hash(cfg):08x}", "sizes": sizes,
                           "fwsc": str(named_package(started)) if ok and not a.measure else None,
                           "sdzip": str(sdz) if sdz else None})
    return 0 if ok else 1


def named_package(since=0.0):
    """the package build.py just wrote under its user-facing name (build/optimist-<version>...fwsc), else
    build/felucca.fwsc (the same bytes under the internal name)"""
    named = sorted((p for p in (ROOT / "build").glob("optimist-*.fwsc") if p.stat().st_mtime >= since - 1),
                   key=lambda p: p.stat().st_mtime)
    return named[-1] if named else ROOT / "build" / "felucca.fwsc"


def cmd_package(a):
    cfg, name = load_config(a)
    say_flavour()
    # (a release package is named by its profile's id, optimist-0.1-drum-machines: the site matches releases' files
    # to the published profiles by it, site/make_site.py releases_of; a development package by its name, as before)
    stem = f"optimist-{a.release}-{a.profile}" if a.release and a.profile else None
    # (a build with SDCARD: its SD card zip beside the package, configure.py sd_card_zip; docs/SD-CARD-DESIGN.md 9)
    return C.package(cfg, name, Path(a.out).expanduser(), stem=stem, echo=True, summary=a.summary, release=a.release)


def cmd_config(a):
    return C.main(a.rest)


def cmd_cloud_key(a):
    """the cache key of a cloud build (core.cloud_key: the commit and the canonical form) and the canonical form"""
    path = Path(a.what or DEFAULT_PROFILE).expanduser()
    if not path.is_file():
        path = C.profile_path(a.what or DEFAULT_PROFILE)
        if path is None:
            raise C.ConfigError(f"{a.what}: neither a .config file nor a profile ({', '.join(C.profile_names())})")
    commit = a.commit or subprocess.run(["git", "-C", str(ROOT), "rev-parse", "HEAD"], capture_output=True,
                                        text=True).stdout.strip()
    hook = C.K.CLASSIC_HOOK                             # (a cloud build is the release: its rules, whatever this session
    C.K.CLASSIC_HOOK = lambda: False                    # builds, OPTIMIST_CLASSIC=1 in the tests too)
    try:
        ev = C.evaluate({"text": path.read_text(), "commit": commit, "strict": a.strict,
                         "costs": C.load_costs() if a.json else None})
    finally:
        C.K.CLASSIC_HOOK = hook
    for w in ev.get("parse_warnings", []):
        print(f"warning: {w}", file=sys.stderr)
    if ev["error"]:
        raise C.ConfigError(ev["error"])
    if a.json:
        print(json.dumps(ev, indent=1))
    else:
        print(f"# key {ev['key']}\n# commit {commit}\n# config {path}\n{ev['canonical']}", end="")
    for e in ev["errors"]:
        print(f"ERROR   {e['text']}", file=sys.stderr)
    return 1 if ev["errors"] else 0


def build_for_flash(a):
    """flash without a package builds the chosen configuration first (the stage lines are its progress) -> the
    package it made, or None (the build failed, or the configuration is wrong: said, nothing to flash)"""
    try:
        cfg, name = load_config(a)
    except C.ConfigError as e:
        print(f"flash: {e}", file=sys.stderr)
        return None
    print(f"flash: building {name} first (--no-build flashes the newest build/optimist-*.fwsc as it is)", flush=True)
    started = time.time()
    ok, _, _ = C.build(cfg, name, echo=True)
    if not ok:
        print("flash: the build failed; nothing was flashed", file=sys.stderr)
        return None
    return named_package(started)


def cmd_flash(a):
    """install a build on the connected FM-1 (tools/flash.py -> tools/fm1_install.py): shows the running identity and
    the package's, asks (unless --yes; a platform warning, flash.platform_note, needs the question answered: --yes then
    stops), --force only after that answer. With no PACKAGE it builds the chosen configuration first
    (a build of the tree as it is now, not whatever is newest in build/); --no-build uses the newest file instead"""
    import flash
    flash.set_flavour(C.classic())
    if a.package:
        pkg = Path(a.package).expanduser()
    elif a.no_build:
        pkg = flash.last_package()
    else:
        pkg = build_for_flash(a)
        if pkg is None:
            return 1
    try:
        if a.port and a.port.lower() == "all":          # (--port all / make flash FM1=all: every FM-1 connected)
            ports = flash.fm1_ports()
            if not ports:
                raise flash.FlashError("--port all: no FM-1 found over USB-MIDI (data cable? another app using it?)", 3)
        else:
            try:
                return flash_one(a, pkg, a.port, several=True)
            except flash.SeveralFM1 as e:               # (several FM-1s and no --port: asked which, on a terminal)
                ports = which_fm1s(a, e.ports)
                if ports is None:
                    return 1
        if len(ports) == 1:
            return flash_one(a, pkg, ports[0])
        results = []                                    # (several, one after the other: each its own read and answer)
        for i, port in enumerate(ports, 1):
            print(f"\n== {port} ({i} of {len(ports)})")
            rc = flash_one(a, pkg, port)
            results.append((port, rc))
            if rc:
                break                                   # (a failed or cancelled unit stops the series: look first)
        print("\nseries: " + ", ".join(f"{p} {'ok' if rc == 0 else f'exit {rc}'}" for p, rc in results)
              + (f"; not flashed: {', '.join(ports[len(results):])}" if len(results) < len(ports) else ""))
        return next((rc for _, rc in results if rc), 0)
    except flash.FlashError as e:
        print(f"flash: {e}", file=sys.stderr)
        return e.code


def which_fm1s(a, ports):
    """several FM-1s answered (flash.SeveralFM1's ports) -> the ports to flash, in order: a number one of them, a all of them one
    after the other; None cancelled. With --yes or no terminal: not guessed (SeveralFM1 raised again, exit 9)"""
    import flash
    if a.yes or not sys.stdin.isatty():
        raise flash.SeveralFM1(ports)
    for i, n in enumerate(ports, 1):
        print(f"  {i}  {n}")
    print(f"  a  all {len(ports)}, one after the other")
    ans = input(f"Several FM-1s are connected: which one? [1-{len(ports)}, a, Enter cancels] ").strip().lower()
    if ans == "a":
        return list(ports)
    if not ans.isdigit() or not 1 <= int(ans) <= len(ports):
        print("flash cancelled; nothing was written")
        return None
    return [ports[int(ans) - 1]]


def flash_one(a, pkg, port, several=False):
    """one FM-1 (port None: the only one): its identity read, the settings question, the confirmation, the install.
    several: an answer of several FM-1s is raised (flash.SeveralFM1) for the caller to ask which"""
    import flash
    try:
        plan = flash.preflight(pkg, port, install_mboot=a.install_mboot)
        flag = "wipe" if a.wipe_settings else "keep" if a.keep_settings else None
        if plan.download and plan.settings and plan.settings.ask and flag is None and not a.yes:
            print(f"{plan.settings.reason}.")
            try:
                ans = input("Erase the new firmware's settings and pairings? " +
                            ("[Y/n] " if plan.settings.default == "wipe" else "[y/N] ")).strip().lower()
            except EOFError:
                ans = ""
            flag = plan.settings.default if not ans else ("wipe" if ans in ("y", "yes") else "keep")
        plan = flash.with_settings(plan, flag)
        print("\n".join(plan.lines()))
        if plan.warn and a.yes:
            print("not flashed: --yes does not accept the warning above (flash without --yes to answer it)")
            return 1
        if not a.yes:
            try:
                go = input("Flash it anyway? [y/N] " if plan.warn or plan.layout_known else "Flash it? [y/N] ").strip().lower() in ("y", "yes")
            except EOFError:
                go = False
            if not go:
                print("cancelled; nothing was written")
                return 1
        flash.ensure_mflasher(plan, lambda q: not a.yes and ask_yes(q))     # (--yes downloads nothing: setup does)
        return flash.install(plan, capture=False)[0]
    except flash.SeveralFM1:
        if several:
            raise
        print("flash: several FM-1s answered for one port", file=sys.stderr)
        return 9
    except flash.FlashError as e:
        print(f"flash: {e}", file=sys.stderr)
        return e.code


def ask_yes(question):
    try:
        return input(question + " [y/N] ").strip().lower() in ("y", "yes")
    except EOFError:
        return False


def cmd_costs(a):
    sys.path.insert(0, str(ROOT / "tools" / "builder"))
    import measure_costs
    return measure_costs.main(a.rest or ["--missing"])


def cmd_emu(a):
    import emu
    return emu.main(a.rest)


WEB_PORT = 8766
WEB_SITE = ROOT / "build" / "optimist-site"
WEB_SIM = ROOT / "build" / "sim" / "web" / "optimist-sim.wasm"   # the local simulator (tools/sim.py --wasm), its .json beside it


def web_urls(port):
    base = f"http://localhost:{port}/webapp"
    return f"{base}/installer/", f"{base}/editor/"


def web_port_taken(port):
    """the first of 127.0.0.1 / ::1 where something already answers on port, else None: the browser opens
    localhost, which may be either (2026-10-29: another project's server on *:8766 took localhost's IPv6 one)"""
    import socket
    for host in ("127.0.0.1", "::1"):
        try:
            with socket.create_connection((host, port), timeout=0.3):
                return host
        except OSError:
            pass
    return None


def web_open(url):
    """Open url in the default browser: macOS `open`, Linux `xdg-open`, Windows startfile. True if it was tried."""
    try:
        if sys.platform == "darwin":
            subprocess.Popen(["open", url])
        elif sys.platform.startswith("win"):
            os.startfile(url)
        elif shutil.which("xdg-open"):
            subprocess.Popen(["xdg-open", url], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        else:
            return False
    except OSError:
        return False
    return True


# what a simulator is built from (tools/sim.py): the firmware and its host layer, the generators, the builder's rules, the
# configuration; a change in any of them makes a built simulator outdated
SIM_INPUTS = ("firmware/src", "firmware/sim", "firmware/hal", "tools/sim.py", "tools/build.py", "tools/gen_*.py",
              "tools/builder/configure.py", "tools/builder/core.py", "tools/builder/registry.py")


def sim_fingerprint(cfg):
    """sha256 of the simulator's inputs (SIM_INPUTS) and the configuration's text: the same sources, the same simulator"""
    import hashlib
    h = hashlib.sha256()
    files = []
    for pat in SIM_INPUTS:
        for q in sorted(ROOT.glob(pat)):
            files += sorted(f for f in q.rglob("*") if f.is_file()) if q.is_dir() else [q]
    for f in files:
        h.update(str(f.relative_to(ROOT)).encode() + b"\0" + f.read_bytes() + b"\0")
    h.update(b"config\0" + (Path(cfg).read_bytes() if Path(cfg).is_file() else b""))
    return h.hexdigest()


def web_sim(a):
    """the local simulator for the site's Simulator tab -> [{id, title, sim}] or []: the one built before (build/sim/web/), or
    built now: --sim always, else asked when there is none or it is outdated (built from other sources or another
    configuration than now: sim_fingerprint) and this is a terminal; a no, no emcc, a failed build: the site goes on
    without it (an outdated one: shown as such). The configuration: --profile / --config (default the default profile, as
    make build)"""
    meta = WEB_SIM.with_suffix(".json")
    if a.config:
        cfg, name = Path(a.config).expanduser(), Path(a.config).stem
    else:
        name = a.profile or DEFAULT_PROFILE
        cfg = C.profile_path(name)
    try:
        m = json.loads(meta.read_text()) if WEB_SIM.is_file() else {}
    except (OSError, ValueError):
        m = {}
    fp = sim_fingerprint(cfg)
    stale = WEB_SIM.is_file() and (m.get("fingerprint") != fp or m.get("config") != name)
    why = ("" if not stale else f"was built for {m.get('config')}, not {name}" if m.get("config") not in (None, name)
           else f"(built {m.get('date', '?')}) is older than the firmware sources")

    def ask(question):
        if not (sys.stdin.isatty() and sys.stdout.isatty()):
            return False
        try:
            return input(question + " [y/N] ").strip().lower() in ("y", "yes")
        except EOFError:
            return False

    want = a.sim
    if not want and not WEB_SIM.is_file():
        want = ask(f"No local simulator yet. Build the Simulator of {name} now (about a minute; needs emcc)?")
        if not want and not sys.stdin.isatty():
            print(f"(no local simulator: `make web SIM=1` builds the Simulator of {name})")
    elif not want and stale:
        want = ask(f"The local simulator {why}. Rebuild it now (about a minute)?")
        if not want:
            print(f"(the local simulator {why}: `make web SIM=1` rebuilds it; the site keeps the old one)")
    if want:
        if not shutil.which("emcc"):
            print("optimist: the simulator needs Emscripten (emcc): `brew install emscripten` (macOS), or emsdk; "
                  "the site goes on without it", file=sys.stderr)
        else:
            print(f"simulator: building {name} (tools/sim.py --wasm)...", flush=True)
            WEB_SIM.parent.mkdir(parents=True, exist_ok=True)
            tmp = WEB_SIM.with_suffix(".new.wasm")
            r = subprocess.run([str(deps.venv_python()), str(ROOT / "tools" / "sim.py"), "build", "--wasm", "--config", str(cfg),
                                "--out", str(tmp)], stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
            if r.returncode or not tmp.is_file():
                print("optimist: the simulator did not build (the site goes on " + ("with the old one" if WEB_SIM.is_file() else "without it")
                      + "):\n" + "\n".join((r.stderr or "").strip().splitlines()[-6:]), file=sys.stderr)
                tmp.unlink(missing_ok=True)
            else:                                        # (a failed rebuild keeps the old simulator: replaced only on success)
                tmp.replace(WEB_SIM)
                m = {"config": name, "date": time.strftime("%Y-%m-%d %H:%M"), "fingerprint": fp}
                meta.write_text(json.dumps(m) + "\n")
                stale = False
    if not WEB_SIM.is_file():
        return []
    return [{"id": "local", "title": f"Local build: {m.get('config', '?')}" + (f" ({m['date']})" if m.get("date") else "")
             + (", outdated" if stale else ""), "sim": WEB_SIM}]


def cmd_web(a):
    """Build the local site (site/make_site.py --local: no firmware bundled; the installer offers cloud builds and a .fwsc
    of yours; the Simulator tab the local simulator, web_sim) and serve it on 127.0.0.1 until Ctrl-C."""
    import functools
    import http.server
    sys.path.insert(0, str(ROOT / "site"))
    import make_site
    taken = web_port_taken(a.port)                      # (before the site is built: never rewrite a running one's files)
    if taken:
        print(f"optimist: something already serves port {a.port} on {taken} (another site, or this one running "
              f"already): stop it, or use another port (--port N or make web PORT=N)", file=sys.stderr)
        return 1
    site = Path(a.site) if a.site else WEB_SITE
    sims = web_sim(a)
    try:
        make_site.main("dev", site, sims=sims)
    except SystemExit as e:
        print(f"optimist: the site was not built: {e}", file=sys.stderr)
        return 1
    handler = functools.partial(http.server.SimpleHTTPRequestHandler, directory=str(site))
    try:
        srv = http.server.ThreadingHTTPServer(("127.0.0.1", a.port), handler)
    except OSError as e:
        print(f"optimist: cannot listen on 127.0.0.1:{a.port}: {e} (another port: --port N or make web PORT=N)",
              file=sys.stderr)
        return 1
    installer, editor = web_urls(a.port)
    print(f"installer: {installer}\neditor:    {editor}\nbuilder:   {installer.replace('/installer/', '/builder/')}\n"
          "Web MIDI needs Chrome or Edge (Safari and Firefox do not have it). Ctrl-C stops the server.", flush=True)
    if not a.no_open and not web_open(editor):
        print("(could not open a browser: open the editor URL yourself)")
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        print("\nstopped")
    finally:
        srv.server_close()
    return 0


def cmd_gate(a):
    import gate
    return gate.main(a.rest)


def cmd_emu_check(a):
    return subprocess.call([sys.executable, str(ROOT / "tests" / "emu" / "run.py"), *a.rest], cwd=ROOT)


def cmd_cpu(a):
    import fm1_cpu
    return fm1_cpu.main(a.rest)


BLE_FULL_SET = ("BLE=1", "USB_CONSOLE=1", "USB_AUDIO=0", "BLE_BOND=1", "BLE_CENTRAL=1")   # (the FM-1 build)
# items the BLE test packages do not exercise, out of them so that the whole option set fits beside
# user-default's store and the flash the queued branches add (the user, 2026-10-10: "remove anything you want from
# ble test"); the shipped profiles keep all of them. The tests (ble_emu_test.py, ble_emu_central_test.py,
# ble_emu_boot_test.py) run the BLE link, BLE-MIDI both ways (a panel key out, a note in playing the default
# synth), the DEVICES list, bonding and boot; none of them touches:
#  - the automation store (CHANCE, MOTION, SL24_XSTEP, MICRO, FILLS, PLOCK)
#  - the synth engines GRAIN, TRIO, DRAWBAR, DIGITAL, PHASE (the default patch plays none of them)
#  - SLOOP's data kept safe (SL24_SAFE)
#  - the step conditions (COND, 11.4 KB: on in user-default since 2026-10-13 with SEQTOOLS; the full BLE set was 432 B
#    over the slot after feat/lfo-slots); tests/cond_test.c and the UI tests cover COND in their own builds
#  - STEP's tools and the note generators (SEQTOOLS, NOTEGEN, apart since 2026-10-22; user-default is UI=1 since 2026-10-17,
#    so they are built there now; the BLE tests use no step tool, the UI tests cover them)
# measured 2026-10-11 on user-default with the whole BLE set: flash 560,596 of 581,564 B, 20,968 B free
BLE_TEST_ROOM = ("CHANCE=0", "MOTION=0", "SL24_XSTEP=0", "MICRO=0", "FILLS=0", "PLOCK=0",
                 "ENG_GRAIN=0", "ENG_TRIO=0", "ENG_DRAWBAR=0", "ENG_DIGITAL=0", "ENG_PHASE=0",
                 "SL24_SAFE=0", "COND=0", "INS_FUZZ=0", "ENERGY=0", "NATIVE_BANKS=0", "SEQTOOLS=0", "NOTEGEN=0",
                 "BT_AUDIO=0")   # (2026-10-22: the profiles build Bluetooth audio now, 6 KB of RAM: the BLE tests do not use it)


# Optimist's own firmware runs Wi-Fi + Link's manager on the serial console (tools/builder/core.py), which the reference
# profile's USB audio excludes (the USB port's endpoints): the classic test builds of the reference profile go without
# Wi-Fi. The release (fm1-base's own Wi-Fi stack) builds the profile as it is: fm1base_tests, fm1base/optimist/run.sh wifi
CLASSIC_TEST_OFF = C.CLASSIC_TEST_OFF                # (configure.py: what the classic test builds turn off)


def reference_test_config(sets=(), ble_drop=None):
    """-> the reference profile with sets, as the host tests build it (CLASSIC_TEST_OFF on Optimist's own firmware)"""
    with contextlib.redirect_stdout(io.StringIO()):
        return load_config(argparse.Namespace(profile=REFERENCE_PROFILE, config=None, defaults=False,
                                              set=[*(CLASSIC_TEST_OFF if C.classic() else ()), *sets],
                                              name=None, ble_drop=ble_drop))[0]


def ble_test_configs():
    """-> [(name, cfg)] the two BLE builds prepare_tests makes (the emulator tests' packages): the reference profile with BLE,
    BLE_CENTRAL (FLUTE dropped where it must) and with the whole option set. Also check configurations of
    the size estimate (tools/builder/measure_costs.py check_configs), so they are anchors with a measured build"""
    load = reference_test_config
    return [(f"{REFERENCE_PROFILE}+ble-test", load(["BLE=1", "BLE_CENTRAL=1", *BLE_TEST_ROOM], ble_drop="FLUTE")),
            (f"{REFERENCE_PROFILE}+ble-full", load([*BLE_FULL_SET, *BLE_TEST_ROOM, "ED_MIX=0", "ED_SEQ=0", "ED_SCREENS=0"]))]   # (PATTERNS kept: the reference profile's LAYOUT 8 needs them, 2026-11-03)


def prepare_tests():
    """build/ as the host tests read it -> 0 ok. Two BLE builds (build/ble/felucca-ble.fwsc for the emulator tests
    tests/ble_emu_test.py and ble_emu_central_test.py; build/ble/felucca-ble-full.fwsc, the whole BLE option set, for
    tests/ble_emu_boot_test.py), and two builds: the target-cost check holds the loops of the default configuration
    (every item: too big for the slot, so a measurement build: felucca.dis), the installer, update and rescue tests a
    package that fits and its app (the reference profile: felucca.fwsc, felucca.bin, loader/ota.bin). The regression goldens
    need neither: tests/run_tests.sh renders against build/gen-host, every sample set whatever the profile
    (tools/build.py --host-headers). All four at once, each in its own directory (build/slots/t-*), with the check
    configurations' builds (2026-10-19, the user: every phase of the tests on every CPU); then build/ as the four in
    turn left it before: the package's files, the measurement build's over them, the package's app back"""
    import measure_costs as MC
    (_, ble_cfg), (_, full_cfg) = ble_test_configs()
    cfg, name = reference_test_config(), C.load_profile(REFERENCE_PROFILE)[1]
    slots = ROOT / "build" / "slots"
    builds = [("ble", ble_cfg, name + " ble", False), ("ble-full", full_cfg, name + " ble-full", False),
              ("ref", cfg, name, False), ("default", C.defaults(), "default", True)]
    checks = check_todo()
    jobs = int(os.environ.get("JOBS") or 0) or MC.default_jobs()
    print(f"test: {len(builds)} builds the tests read ({REFERENCE_PROFILE} with BLE and BLE_CENTRAL; with the "
          f"whole BLE option set; {REFERENCE_PROFILE}; a measurement build of the defaults) and {len(checks)} "
          f"measurement builds of the builder's check configurations, {jobs} at a time")
    from concurrent.futures import ThreadPoolExecutor

    def one(b):
        tag, bcfg, bname, measure = b
        return C.build(bcfg, bname, measure=measure, outdir=slots / f"t-{tag}")

    def chk(c):
        n, ccfg = c
        ok, _, _ = C.build(ccfg, f"m-chk-{n}"[:16], measure=True, outdir=slots / f"t-chk-{n}"[:40])
        if not ok:
            print(f"test: the measurement build of check configuration {n} failed (the drift check notes it)")

    with ThreadPoolExecutor(jobs) as ex:
        res = list(ex.map(one, builds))
        list(ex.map(chk, checks))
    for (tag, *_), (ok, _, out) in zip(builds, res):
        if not ok:
            print(out[-3000:])
            print(f"test: the {tag} build failed", file=sys.stderr)
            return 1
    ble = ROOT / "build" / "ble"
    ble.mkdir(parents=True, exist_ok=True)
    for tag, stem in (("ble", "felucca-ble"), ("ble-full", "felucca-ble-full")):
        shutil.copy(slots / f"t-{tag}" / "felucca.fwsc", ble / f"{stem}.fwsc")
        shutil.copy(slots / f"t-{tag}" / "felucca.elf", ble / f"{stem}.elf")     # (its symbols: the emulator tests read RAM by them)
    for tag in ("ref", "default"):                      # (the package's build, then the measurement's over it)
        for f in (slots / f"t-{tag}").iterdir():
            if f.name == "slots":
                continue
            dst = ROOT / "build" / f.name
            if f.is_dir():
                shutil.copytree(f, dst, dirs_exist_ok=True)
            else:
                shutil.copy2(f, dst)
    app = slots / "t-ref" / "felucca.bin"
    if not app.exists():
        print("test: the build failed", file=sys.stderr)
        return 1
    shutil.copy2(app, ROOT / "build" / "felucca.bin")   # (the measurement build's app does not fit; the package's does)
    return 0


def check_todo():
    """the builder's check configurations (every profile, the BLE test builds) not built from this source
    yet: tests/builder_test.py holds the size estimate against them (its drift check), so a costs.json the firmware
    moved away from fails the normal test run (prepare_tests builds them, beside its own)"""
    import measure_costs as MC
    ble = dict(ble_test_configs())                      # (built anyway, as the packages)
    return [(n, cfg) for n, cfg in MC.check_configs().items() if n not in ble and not C.exact_sizes(cfg)]


def fm1base_tests(py, env, python_only):
    """the release's tests: fm1-base's (fm1base/tests/run_tests.sh) and the app's (fm1base/optimist/run.sh: Optimist's
    firmware on fm1-base's host simulator, no profile and the dev one) -> failures. OPTIMIST: this checkout. The builder
    venv's python first on PATH (Pillow for fm1-base's font generator, as Optimist's own tests have it)"""
    import fm1base
    try:
        fm1base.ready()
    except fm1base.FM1BaseError as e:
        print(f"test: the release's tests need the submodule: {e}", file=sys.stderr)
        return 1
    if python_only or os.name == "nt":
        print("test: fm1-base's tests are shell scripts; skipped" + (" (--python)" if python_only else " (no sh here)"))
        return 0
    fenv = dict(env, OPTIMIST=str(ROOT), PYTHON=py[0])
    fenv.pop("OPTIMIST_CLASSIC", None)
    fenv["PATH"] = str(Path(py[0]).parent) + os.pathsep + fenv.get("PATH", "")
    # the release's builds (tools/fm1base.py, OPT_TREE_COPY=1) leave build/optimist a copy of firmware/; run.sh links it and
    # refuses a copy ("is not a link"): the gate's profile builds come before its test (sandbox, 2026-12-10). A copy is
    # rewritten at every build: drop it
    tree = fm1base.APP / "build" / "optimist"
    if tree.is_dir() and not tree.is_symlink():
        shutil.rmtree(tree)
    fails = 0
    for label, script in (("fm1base/optimist/run.sh (none + dev)", fm1base.APP / "run.sh"),
                          ("fm1base/tests/run_tests.sh", fm1base.DIR / "tests" / "run_tests.sh")):
        print(f"== {label}", flush=True)
        sys.stdout.flush()
        fails += subprocess.call(["sh", str(script)], cwd=fm1base.DIR, env=fenv) != 0
    print("FM1-BASE TESTS PASSED" if not fails else f"FM1-BASE TESTS FAILED ({fails})")
    return fails


def cmd_sdcard(a):
    """prepare an SD card for SD card mode (tools/sd_card.py)"""
    sys.path.insert(0, str(ROOT / "tools"))
    import sd_card
    return sd_card.run(a.rest)


def cmd_test(a):
    """Optimist's own tests (they build the classic firmware and test it: as ever), then the release's (fm1base_tests)"""
    rc = test_classic(a)
    return 1 if (fm1base_tests([sys.executable if TC.have_module("PIL.Image") else C.build_python()],
                               dict(os.environ), a.python) or rc) else 0


def test_classic(a):
    C.CLASSIC = True
    os.environ["OPTIMIST_CLASSIC"] = "1"                     # (the tests' own builds and costs are the classic firmware's)
    py = [sys.executable] if TC.have_module("PIL.Image") else [C.build_python()]
    env = dict(os.environ, AC79_SDK=str(TC.sdk_dir()))      # (the rescue test reads the SDK's uboot.boot)
    if py[0] != sys.executable:                              # (run_tests.sh calls python3: the one with Pillow first, as CI's runner has none)
        env["PATH"] = str(Path(py[0]).parent) + os.pathsep + env.get("PATH", "")
    if not a.python:
        # the host tests read build/: a package, app and loader that fit (the installer, update and rescue tests)
        # and the render loops of the default configuration, which holds every item (the target cost; it is
        # too big to link). The goldens render against build/gen-host on any profile. --no-build: test the
        # build/ there is (any profile that links)
        if not a.no_build and prepare_tests():
            return 1
        if not (ROOT / "build" / "felucca.fwsc").exists():
            print("test: no build/felucca.fwsc (python tools/optimist.py build)", file=sys.stderr)
            return 1
        sh = shutil.which("sh") if os.name != "nt" else None     # (Git for Windows' sh: untested)
        if sh:
            sys.stdout.flush()
            return subprocess.call([sh, "tests/run_tests.sh"], cwd=ROOT, env=env)
        print("test: no sh here: the C host tests need sh and a C compiler; running "
              "the Python tests only")
    fails = 0
    for t in PY_TESTS:
        print(f"== {t}", flush=True)
        fails += subprocess.call([*py, t], cwd=ROOT, env=env) != 0
    print("PYTHON TESTS PASSED" if not fails else f"PYTHON TESTS FAILED ({fails})")
    return 1 if fails else 0


def parser():
    ap = argparse.ArgumentParser(prog="optimist.py", description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True, metavar="COMMAND")
    p = sub.add_parser("setup", help="check and fetch what the build and the emulator need")
    p.add_argument("--check", action="store_true", help="check only, fetch nothing")
    p.add_argument("--yes", action="store_true", help="fetch without asking")
    p.add_argument("--no-emu", action="store_true", help="skip the emulator's prerequisites (git, Rust)")
    p.set_defaults(fn=cmd_setup)
    sub.add_parser("toolchain", help="which toolchain and SDK a build would use").set_defaults(fn=cmd_toolchain)
    p = sub.add_parser("builder", help="the interactive builder menu (Textual)")
    g = p.add_mutually_exclusive_group()
    g.add_argument("--profile")
    g.add_argument("--config")
    p.set_defaults(fn=cmd_builder)
    p = sub.add_parser("build", help="build a configuration: build/felucca.fwsc and its -ui.zip")
    add_config_args(p)
    p.add_argument("--release", metavar="X.Y", help="release build: identity FM-1_7(X+2)Y, version X.Y")
    p.add_argument("--measure", action="store_true", help="measurement build (links past the slot, no package)")
    p.add_argument("--summary", metavar="FILE", help="write the result as JSON")
    p.set_defaults(fn=cmd_build)
    p = sub.add_parser("package", help="build, then copy optimist-<name>-<date>.fwsc + -ui.zip to --out")
    add_config_args(p)
    p.add_argument("--out", default=str(ROOT / "firmwares"), help="where the package goes (default firmwares/)")
    p.add_argument("--release", metavar="X.Y", help="release build: identity FM-1_7(X+2)Y, version X.Y, named optimist-X.Y-<name>")
    p.add_argument("--summary", metavar="FILE", help="write the result as JSON")
    p.set_defaults(fn=cmd_package)
    p = sub.add_parser("flash", help="install a build on an FM-1 over USB-MIDI (builds first unless a PACKAGE is "
                       "given; fm1_install.py; asks first)")
    p.add_argument("package", nargs="?", help="PACKAGE.fwsc (default: build the chosen configuration, then flash it)")
    p.add_argument("--no-build", action="store_true",
                   help="no PACKAGE and no build: flash the newest build/optimist-*.fwsc as it is")
    add_config_args(p)                                   # (what to build when there is no PACKAGE)
    p.add_argument("--port", metavar="NAME", help="MIDI port to use (part of its name; all: every FM-1 connected, one after the other)")
    p.add_argument("--yes", action="store_true", help="do not ask for confirmation")
    p.add_argument("--install-mboot", action="store_true",
                   help="install m-bootloader, or update an older one (download mode, a full backup first); never done otherwise")
    p.add_argument("--keep-bootloader", action="store_true", help=argparse.SUPPRESS)   # (the default now; older callers)
    sg = p.add_mutually_exclusive_group()
    sg.add_argument("--keep-settings", action="store_true", help="download mode: keep the settings and pairings")
    sg.add_argument("--wipe-settings", action="store_true", help="download mode: erase the new firmware's settings and pairings")
    p.set_defaults(fn=cmd_flash)
    p = sub.add_parser("config", help="the builder without the menu (configure.py arguments)", add_help=False)
    p.add_argument("rest", nargs=argparse.REMAINDER)
    p.set_defaults(fn=cmd_config)
    p = sub.add_parser("cloud-key", help="the cache key of a cloud build and the canonical configuration it hashes")
    p.add_argument("what", nargs="?", help=f"a .config file or a profile (default {DEFAULT_PROFILE})")
    p.add_argument("--commit", help="the full commit SHA the build is made from (default: HEAD)")
    p.add_argument("--strict", action="store_true", help="an unknown key is an error (a cloud build request)")
    p.add_argument("--json", action="store_true", help="the whole evaluation (core.evaluate) as JSON")
    p.set_defaults(fn=cmd_cloud_key)
    p = sub.add_parser("costs", help="measure the items tools/builder/costs.json lacks (measure_costs.py --missing; "
                                     "or its own arguments)", add_help=False)
    p.add_argument("rest", nargs=argparse.REMAINDER)
    p.set_defaults(fn=cmd_costs)
    p = sub.add_parser("emu", help="run a firmware in the emulator (emu --help)", add_help=False)
    p.add_argument("rest", nargs=argparse.REMAINDER)
    p.set_defaults(fn=cmd_emu)
    p = sub.add_parser("web", help="build the local site (no firmware bundled) and serve the installer, the builder and "
                                   "the web editor on 127.0.0.1")
    p.add_argument("--port", type=int, default=WEB_PORT, help=f"the port (default {WEB_PORT})")
    p.add_argument("--site", help="where to write the site (default build/optimist-site)")
    p.add_argument("--no-open", action="store_true", help="do not open the editor in a browser")
    p.add_argument("--sim", action="store_true", help="build the local simulator first (Emscripten; else asked when none)")
    p.add_argument("--profile", help=f"the simulator's profile (default {DEFAULT_PROFILE})")
    p.add_argument("--config", help="the simulator's .config instead of a profile")
    p.set_defaults(fn=cmd_web)
    p = sub.add_parser("cpu", help="the audio load of a running FM-1 from its serial console (cpu --help)",
                       add_help=False)
    p.add_argument("rest", nargs=argparse.REMAINDER)
    p.set_defaults(fn=cmd_cpu)
    for n, fn, h in (("gate", cmd_gate, "the integrator's gate: costs, the profiles, the host tests, a final "
                      "build of the reference profile (gate --help)"),
                     ("emu-check", cmd_emu_check, "the emulator smoke checks on a build (emu-check --help)")):
        p = sub.add_parser(n, help=h, add_help=False)
        p.add_argument("rest", nargs=argparse.REMAINDER)
        p.set_defaults(fn=fn)
    p = sub.add_parser("sdcard", help="prepare a mounted SD card for SD card mode: its folders and the factory content, "
                                      "user content never touched (sdcard --help: --card PATH, --dry-run, --yes, "
                                      "--config F | --profile P: whose ticks, else build/builder.config)",
                       add_help=False)
    p.add_argument("rest", nargs=argparse.REMAINDER)
    p.set_defaults(fn=cmd_sdcard)
    p = sub.add_parser("test", help="the host tests: Optimist's (builds the default configuration first) and the release's")
    p.add_argument("--python", action="store_true", help="the Python tests only (any host, no C compiler)")
    p.add_argument("--no-build", action="store_true", help="test the build/ there is (any profile that links)")
    p.set_defaults(fn=cmd_test)
    return ap


PASSTHROUGH = {"sdcard": cmd_sdcard, "config": cmd_config, "emu": cmd_emu, "cpu": cmd_cpu, "gate": cmd_gate, "emu-check": cmd_emu_check, "costs": cmd_costs}


def main(argv=None):
    argv = sys.argv[1:] if argv is None else list(argv)
    if "--classic" in argv:                 # (Optimist's own firmware instead of the release: any command)
        argv = [x for x in argv if x != "--classic"]
        C.CLASSIC = True
        os.environ["OPTIMIST_CLASSIC"] = "1"
    if argv and argv[0] in PASSTHROUGH:     # (their own parsers: argparse would take their options for ours)
        return PASSTHROUGH[argv[0]](argparse.Namespace(rest=argv[1:]))
    a = parser().parse_args(argv)
    try:
        return a.fn(a)
    except C.ConfigError as e:
        print(f"optimist: {e}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
