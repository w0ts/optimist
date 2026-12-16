#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
"""Builds the GitHub Pages site. What OUT_DIR receives:
  index.html                  a page that forwards to the installer
  firmware/optimist-VER-ID.fwsc  the development packages: one per flavour in site/flavours.json, built from this commit
  firmware/r/TAG/optimist-VER-PROFILE.fwsc  each published release's packages (--releases): its published flavours
  firmware/r/TAG/optimist-VER-PROFILE.wasm  their simulators, when pages.yml built them from the tag's source (the latest
                              release); site.json "latest": {tag, sha, date}, where the builder and the simulator start
  firmware/FM-1_015.fwsc      M-VAVE's official V15, unchanged (site/stock/, Apache-2.0): the installer's return to stock
  icon.svg, favicon.ico, apple-touch-icon.png, icon-*.png, manifest.webmanifest   the icon (assets/logo/)
  firmware/m-bootloader-X.Y.fwsc  m-bootloader (MIT, site/fm1base/m-bootloader/), which the installer offers after the firmware
  webapp/installer/index.html the standalone installer (site/installer/index.html): the installer module with fm-1-base's
                              fm1pkg.js and fm1ota.js (site/fm1base/), fm1ota_optimist.js and its CSS, the site's packages
                              (site.json) and the shared style inlined
  webapp/installer/installer.js  the same module as one file (mountInstaller), for the one-page app; site.json the packages
  webapp/editor/index.html    editor.html (+ fukiai.ttf, FUKIAI-LICENSE.txt), with a link to the builder; beside it what its Install and Build
                              tabs import: style/optimist.css, fm1ota_optimist.js, fm1base/, installer/ (installer.js, .css, site.json), builder/
  webapp/builder/             the web builder (site/builder/; data/ exported fresh by tools/export_builder_web.py,
                              build-info.json: the commit for the cloud key, none when the tree is modified)
  LICENSE, LICENSING.md, LICENSES/*.txt            the notices the package needs
  privacy.html                the Optimist Mirror app's privacy policy (ios/OptimistMirror/privacy.html, on the shared style)
  src/                        left alone
Usage:
  site/make_site.py --flavours site/flavours.json X.Y OUT_DIR [--releases DIR]
                                                               the packages the manifest lists (each "file" is a glob,
                                                               relative to the repository; the newest match is used), and
                                                               the releases in DIR (DIR/TAG/release.json + its .fwsc files,
                                                               what pages.yml downloads): the installer picks a release,
                                                               then one of its flavours
  site/make_site.py --local X.Y OUT_DIR                         no firmware at all (make web): the installer offers cloud
                                                               builds and a .fwsc of yours
  site/make_site.py --profiles                                  the manifest's profiles, one per line (CI builds them)
  site/make_site.py --release-sims DIR                          "TAG SHA PROFILE" per package of the latest release in DIR
                                                               (CI builds their simulators from the tag's source)
  site/make_site.py --builder OUT_DIR                           only OUT_DIR/webapp/builder (no package needed)
  site/make_site.py --release-site X.Y OUT_DIR PKG              only the release's own site, OUT_DIR (fm1-base's make_site on
                                                               the app: install page with m-bootloader, manual, emulator; the
                                                               front page, name, tagline and repo are fm1base/optimist's, the
                                                               manual links the site's manual); PKG: the release build's package
  --release-pkg PKG                                            with --local or --flavours: also that, in OUT_DIR/release/
Each package names its own identity (Optimist FM-1_7xx, Felucca / SLOOP FM-1_9xx), read here from its bytes; once
installed, the device reports the same name.
"""
import base64, glob, hashlib, json, os, re, shutil, subprocess, sys   # (stdlib only: CI runs it with a bare Python)
import pathlib
from html import escape as html_escape
Path = pathlib.Path

HERE = Path(os.path.realpath(__file__)).parent      # site/
ID_MARKS = 20            # the identity: one character hidden in each of the first 20 blocks of the package
ID_STRIDE = 0x30         # a block on disk: 0x2F image bytes, then the marker byte
ID_AT = 0x2F
ID_NONE = 0x7D           # a marker that carries no character


def as_plain_script(src):
    """an ES module's text as plain script: no import lines, no export keywords (to inline it in a page)"""
    without_imports = re.sub(r"^import .*?;\n", "", src, flags=re.M)
    return re.sub(r"^export\s+", "", without_imports, flags=re.M)


def package_identity(raw):
    """the identity a package carries, e.g. FM-1_906 (the same decoding as fm1pkg.js productOf)"""
    chars = []
    for k in range(ID_MARKS):
        mark = raw[k * ID_STRIDE + ID_AT]
        if mark != ID_NONE:
            chars.append(chr((mark - (k + 1)) % 256))
    return "".join(chars)


ICONS = ("icon.svg", "favicon.ico", "apple-touch-icon.png", "icon-32.png", "icon-192.png", "icon-512.png")
NOTICES = ("LICENSE", "LICENSING.md") + tuple(sorted("LICENSES/" + p.name for p in (HERE.parent / "LICENSES").glob("*.txt")))   # every distribution carries these


def source_ref():
    """the tag (or, without one, the commit) the package was built from, for the flasher's Source link:
    $OPTIMIST_SOURCE_REF (CI sets it to the release tag), else git's exact tag, else HEAD's hash, else ''"""
    ref = os.environ.get("OPTIMIST_SOURCE_REF", "").strip()
    for args in (["describe", "--tags", "--exact-match"], ["rev-parse", "HEAD"]):
        if ref:
            break
        try:
            p = subprocess.run(["git", "-C", str(HERE.parent), *args], capture_output=True, text=True)
        except OSError:
            continue
        ref = p.stdout.strip() if p.returncode == 0 else ""
    return ref if re.fullmatch(r"[A-Za-z0-9._-]+", ref) else ""


BUILDER_FILES = ("index.html", "app.html", "logic.js", "ui.js", "builder.js", "cloud.js", "builder.css", "py-worker.js")


INSTALLER_IMPORTS = re.compile(r'^import \{[^}]*\} from "\.\./(?:fm1base/)?(?:fm1ota|fm1pkg|fm1ota_optimist|install_route)\.js";\n', re.M)
# fm-1-base's three files (site/fm1base/, MPL-2.0, unchanged), then Optimist's extras: the order they are inlined in
LIB_FILES = ("fm1base/fm1pkg.js", "fm1base/fm1ports.js", "fm1base/fm1ota.js", "fm1ota_optimist.js", "install_route.js")
MBOOT_VERSION = "3.1"                              # site/fm1base/m-bootloader/fm1-uboot-X.Y.fwsc (MIT): the installer's extra choice
MBOOT_NAME = f"m-bootloader-{MBOOT_VERSION}.fwsc"
CSS_MARK = "const BUNDLED_CSS = null;"


STOCK_NAME = "FM-1_015.fwsc"                       # site/stock/: M-VAVE's FM-1 V15, unchanged (its FM1 Open kit, Apache-2.0)
STOCK_SHA256 = "db1642b2b6fa5c2cccb11ffd13878068bb28601678d3644049f99dc40e7edb8a"   # (site/fm1base/fm1pkg.js STOCK_FILES, tools/fm1_rescue.py)


def installer_module(inline):
    """site/installer/installer.js as one file: site/fm1base/*.js and site/fm1ota_optimist.js in place of its imports (their exports
    dropped), site/installer/installer.css in BUNDLED_CSS. inline=False: a module that still exports mountInstaller and
    its helpers (webapp/installer/installer.js, for the one-page app); inline=True: the page's own <script type=module>"""
    src = (HERE / "installer" / "installer.js").read_text(encoding="utf-8")
    if len(INSTALLER_IMPORTS.findall(src)) != 3 or src.count(CSS_MARK) != 1:
        raise SystemExit("site/installer/installer.js: its three imports or BUNDLED_CSS moved; update make_site.py")
    lib = "".join(as_plain_script((HERE / f).read_text(encoding="utf-8")) + "\n" for f in LIB_FILES)
    css = (HERE / "installer" / "installer.css").read_text(encoding="utf-8")
    src = INSTALLER_IMPORTS.sub("", src).replace(CSS_MARK, f"const BUNDLED_CSS = {json.dumps(css)};")
    if not inline:
        return lib + src
    return (lib + re.sub(r"^export\s+", "", src, flags=re.M)).replace("</", "<\\/")   # (an inline script holds no closing tag)


def logo_svg():
    """an Optimist logo, inline (assets/logo/optimist-logo.svg; none: the name alone)"""
    logo = HERE.parent / "assets" / "logo" / "optimist-logo.svg"
    return logo.read_text(encoding="utf-8") if logo.exists() else ""


STYLE_MARK = "/*OPTIMIST-CSS*/"                    # where a page takes site/style/optimist.css (docs/WEB-STYLE.md)
HEADER_MARK = "<!--OPTIMIST-HEADER-->"             # where a page takes the shared header
REPO = os.environ.get("GITHUB_REPOSITORY") or "w0ts/optimist"   # (the header's GitHub link; a fork's cloud build: its own)
APPS = (("builder", "Builder"), ("installer", "Installer"), ("editor", "Editor"))
GITHUB_ICON = ('<svg width="16" height="16" viewBox="0 0 16 16" fill="currentColor" aria-hidden="true">'   # (the GitHub mark, MIT: primer/octicons mark-github)
               '<path d="M8 0C3.58 0 0 3.58 0 8c0 3.54 2.29 6.53 5.47 7.59.4.07.55-.17.55-.38 0-.19-.01-.82-.01-1.49-2.01.37-2.53-.49-2.69-.94-.09-.23-.48-.94-.82-1.13-.28-.15-.68-.52-.01-.53.63-.01 1.08.58 1.23.82.72 1.21 1.87.87 2.33.66.07-.52.28-.87.51-1.07-1.78-.2-3.64-.89-3.64-3.95 0-.87.31-1.59.82-2.15-.08-.2-.36-1.02.08-2.12 0 0 .67-.21 2.2.82.64-.18 1.32-.27 2-.27.68 0 1.36.09 2 .27 1.53-1.04 2.2-.82 2.2-.82.44 1.1.16 1.92.08 2.12.51.56.82 1.27.82 2.15 0 3.07-1.87 3.75-3.65 3.95.29.25.54.73.54 1.48 0 1.07-.01 1.93-.01 2.2 0 .21.15.46.55.38A8.013 8.013 0 0 0 16 8c0-4.42-3.58-8-8-8z"/></svg>')
EDITOR_ICON = ('<svg width="14" height="14" viewBox="0 0 14 14" fill="currentColor" aria-hidden="true">'
               '<rect x="2" y="1" width="1.5" height="12"/><rect x="6.2" y="1" width="1.5" height="12"/><rect x="10.5" y="1" width="1.5" height="12"/>'
               '<rect x="0.5" y="8" width="4.5" height="2.5"/><rect x="4.7" y="3" width="4.5" height="2.5"/><rect x="9" y="6" width="4.5" height="2.5"/></svg>')


APP_STORE = "https://apps.apple.com/app/id6826362906"   # (Optimist Mirror: one record, iPhone, iPad and Mac)


BADGE_TINT = "grey"          # THE ONE-LINE SWITCH of the App Store badges' tint: "grey" (the style's --dim) or "accent" (--accent-text: #b13c9a light, #da92cc dark)
BADGES = (("app-store.svg", "Download on the App Store", "9.5 8 100.5 26"),          # (the file, its words, the crop: the Apple logo and
          ("mac-app-store.svg", "Download on the Mac App Store", "9.5 8 137 26"))     # the text, without Apple's black plate and padding)
BADGE_CSS = (".o-badges { --badge: var(--dim, light-dark(#6b6a65, #9c9b94)); display: inline-flex; gap: 14px; align-items: center; flex: none; }"
             " .o-badges.accent { --badge: var(--accent-text, light-dark(#b13c9a, #da92cc)); }"
             " .o-badges a { display: inline-flex; padding: 0; background: none; text-decoration: none; }"
             " .o-badges a:hover, .o-badges a:focus-visible { opacity: .7; }"
             " .o-badges svg { height: 20px; width: auto; display: block; fill: currentColor; }")


def badge_glyph(name, label, crop):
    """one of Apple's badges (site/style/badges/, as Apple gives them) as a tintable glyph: the black plate and its grey
    outline dropped, the white logo and words in currentColor, the view box cropped to them. Inline (no request to
    Apple; the tint is CSS). This departs from Apple's badge rules, the owner's choice (2026-11-21)"""
    svg = (HERE / "style" / "badges" / name).read_text(encoding="utf-8")
    svg = re.sub(r"<title>.*?</title>", "", svg)
    svg = re.sub(r'<path (?:id="[^"]*" )?(?:data-name="[^"]*" )?d="[^"]*"(?: style="fill: #a6a6a6")?/>', lambda m: "" if "a6a6a6" in m.group(0) else m.group(0), svg, count=1)
    svg = re.sub(r'<path d="[^"]*"/>', "", svg, count=1)                    # (the black plate: the one path with no fill)
    svg = re.sub(r'\s(?:id|data-name|width)="[^"]*"', "", svg).replace(' style="fill: #fff"', "")
    svg = re.sub(r'height="40" viewBox="[^"]*"', f'viewBox="{crop}" role="img" aria-label="{label}"', svg, count=1)
    return re.sub(r">\s+<", "><", svg)


def app_badges(auto=True):
    """the two App Store badges, tinted to the style (BADGE_TINT), linking to the app's record"""
    imgs, push = [], ";margin-left:auto" if auto else ""
    for f, alt, crop in BADGES:
        imgs.append(f'<a href="{APP_STORE}" target="_blank" rel="noopener" title="{alt}" style="color:var(--badge)">{badge_glyph(f, alt, crop)}</a>')
    cls = "o-badges" + (" accent" if BADGE_TINT == "accent" else "")
    return f'<style>{BADGE_CSS}</style><span class="{cls}" style="{push.lstrip(";")}">{"".join(imgs)}</span>'


COMMON_CSS = "https://w0ts.github.io/site-style/common.css"
SWITCHER = '<script src="https://w0ts.github.io/site-style/switcher.js" defer></script>'   # the w0ts project switcher after the title (every page; online only: offline the caret is simply not there)   # the one shared style, loaded by URL (the pages are not offline files)


def shared_css():
    """Optimist's own part of the style (site/style/optimist.css: the accent); the page links common.css before it"""
    return (HERE / "style" / "optimist.css").read_text(encoding="utf-8")


PAGE_TITLES = {"about": "Optimist", "installer": "Optimist", "builder": "Optimist", "editor": "Optimist"}   # (the title bar reads "w0ts / <app>")
W0TS = "https://w0ts.github.io/"
TITLE_ICON = os.environ.get("OPTIMIST_TITLE_ICON", "after")   # THE ONE-LINE SWITCH of the title bar's dinghy: "after" (after the name, in the title block) or "none"


def brand_svg():
    """the logo for inside the title's h1: no <title> and no whitespace between its tags (the h1's text stays the title alone)"""
    svg = re.sub(r'<title>.*?</title>|\s(?:role|aria-label)="[^"]*"', "", logo_svg(), flags=re.S)
    return re.sub(r">\s+<", "><", svg).strip()


TITLE_ICON_MARK = "<!--TITLE-ICON-->"              # where a hand-written title bar (the editor's, the privacy page's) takes the dinghy


def title_icon():
    """the dinghy after the name in the title block (TITLE_ICON = "after"), else nothing; decorative (the text names it)"""
    if TITLE_ICON != "after":
        return ""
    return brand_svg().replace("<svg ", '<svg class="titleicon" aria-hidden="true" focusable="false" ', 1)


def shared_header(app, title=None, root=False):
    """the page header of the shared style (site-style's canonical markup), directly in <body>: ONE row, the title on the
    left (the dinghy, linking to the site's root, then the page's title, on the accent block) and the apps as tabs on the
    right (the current one aria-current), both in the content's width; the App Store badges and GitHub close the tabs"""
    base = "webapp/" if root else "../"          # (the site's front page sits beside webapp/, the apps' pages inside it)
    items = [("./" if root else "../../", "about", "About")] + [(f"{base}{a}/", a, t) for a, t in APPS]
    items.insert(3, (f"{base}editor/#sim", "simulator", "Simulator"))   # (a tab of the editor's page, no page of its own: site/sim/)
    items.append((f"{base}manual/", "manual", "Manual"))                # (the user manual: site/site_manual.py, site/manual/*.html)
    items.append((f"{base}launchpad/", "launchpad", "Link + Launchpad"))      # (a Launchpad X on the USB host: site/site_launchpad.py, site/launchpad/*.html)
    items.append((f"{base}sd-card/", "sd-card", "SD card"))          # (the SD board: site/site_sdcard.py)
    links = '<span class="sep" role="separator" aria-orientation="vertical"></span>'.join(
        f'<a href="{href}"' + (' aria-current="page"' if a == app else "") + f">{(EDITOR_ICON + ' ' if a == 'editor' else '')}{t}</a>"
        for href, a, t in items)
    icon = title_icon()
    return (f'<header class="site"><div class="titlebar"><h1><a href="{W0TS}">w0ts</a> / {title or PAGE_TITLES[app]}{icon}</h1></div>'
            f'<nav class="site" aria-label="Optimist apps">{links}{app_badges(auto=False)}'
            f'<a href="https://github.com/{REPO}" target="_blank" rel="noopener" title="Optimist on GitHub" aria-label="Optimist on GitHub">{GITHUB_ICON}</a></nav></header>')


def with_switcher(html, page):
    """the page with the project switcher's script at the end of its head (one </head>, else the build stops)"""
    if html.count("</head>") != 1:
        raise SystemExit(f"{page} must contain </head> once; update make_site.py")
    return html.replace("</head>", SWITCHER + "\n</head>")


def styled(html, app, page):
    """a page with the shared style and header put in (each mark exactly once, else the build stops)"""
    for mark in (STYLE_MARK, HEADER_MARK):
        if html.count(mark) != 1:
            raise SystemExit(f"{page} must contain {mark} once; update make_site.py")
    return with_switcher(html.replace(STYLE_MARK, shared_css()).replace(HEADER_MARK, shared_header(app)), page)


def editor_page():
    """site/editor.html as it is: its Install and Build tabs load the modules from beside it (editor_modules)"""
    html = (HERE / "editor.html").read_text(encoding="utf-8")
    head = re.search(r"<!--SITE-HEADER-->.*?<!--/SITE-HEADER-->", html, re.S)
    if not head or html.count("<!--SITE-HEADER-->") != 1:
        raise SystemExit("site/editor.html must contain <!--SITE-HEADER-->...<!--/SITE-HEADER--> once; update make_site.py")
    # the one header of the site, as every page (the editor's own tabs below it are the connected FM-1's pages); scoped through .o-host
    return with_switcher(html.replace(head.group(0), f'<div class="o-host sitehead" id="sitehead">{shared_header("editor", title="Optimist")}</div>'), "site/editor.html")


def site_commit():
    """the full commit the site is made from, for the builder's cloud key: None when the tracked files differ from it
    (the key would name a source nobody can fetch) or there is no git"""
    def git(*args):
        try:
            p = subprocess.run(["git", "-C", str(HERE.parent), *args], capture_output=True, text=True)
        except OSError:
            return None
        return p.stdout.strip() if p.returncode == 0 else None
    sha, dirty = git("rev-parse", "HEAD"), git("status", "--porcelain", "--untracked-files=no")
    return sha if sha and re.fullmatch(r"[0-9a-f]{40}", sha) and dirty == "" else None


def builder_site(out, dst=None):
    """webapp/builder/: the web builder (site/builder/, docs/WEB.md), its data exported fresh from this source
    (tools/export_builder_web.py) and build-info.json (the commit, for the cloud key). dst: another directory (the
    editor's builder/, for its Build tab: the same files, no index.html page needed but harmless)"""
    dst = Path(dst) if dst else Path(out) / "webapp" / "builder"
    (dst / "data").mkdir(parents=True, exist_ok=True)
    for f in BUILDER_FILES:
        text = (HERE / "builder" / f).read_text(encoding="utf-8")
        if f == "index.html":
            text = styled(text, "builder", "site/builder/index.html")
        elif f == "app.html":                           # (the Mirror app's page: the style, no header; the app adds its look)
            if text.count(STYLE_MARK) != 1:
                raise SystemExit(f"site/builder/app.html must contain {STYLE_MARK} once; update make_site.py")
            text = text.replace(STYLE_MARK, (HERE / "style" / "common.css").read_text(encoding="utf-8") + shared_css())   # (inlined: the app works offline)
        (dst / f).write_text(text, encoding="utf-8")
    sys.path.insert(0, str(HERE.parent / "tools"))
    import export_builder_web
    export_builder_web.write(dst / "data")
    commit = site_commit()
    info = dict({"commit": commit} if commit else {}, repo=os.environ.get("GITHUB_REPOSITORY") or "w0ts/optimist")
    (dst / "build-info.json").write_text(json.dumps(info) + "\n", encoding="utf-8")
    return dst


def editor_modules(ed, out, site):
    """what the editor's Install and Build tabs import, next to webapp/editor/index.html (editor.html loads ./style/optimist.css,
    ./installer/installer.js + installer.css + site.json and ./builder/builder.js on first use; installer.js imports ../fm1base/fm1pkg.js
    and ../fm1ota_optimist.js): the shared style and its font, fm1ota_optimist.js, fm1base/ (the two files it imports), installer/, builder/
    (with its data)"""
    (ed / "style").mkdir(parents=True, exist_ok=True)
    (ed / "installer").mkdir(parents=True, exist_ok=True)
    for f in ("optimist.css", "common.css"):
        shutil.copy(HERE / "style" / f, ed / "style" / f)
    (ed / "fm1base").mkdir(parents=True, exist_ok=True)
    for f in LIB_FILES:
        shutil.copy(HERE / f, ed / f)
    shutil.copy(HERE / "fm1base" / "README.md", ed / "fm1base" / "README.md")
    for f in ("installer.js", "installer.css"):
        shutil.copy(HERE / "installer" / f, ed / "installer" / f)
    (ed / "sim").mkdir(parents=True, exist_ok=True)
    for f in sorted(x.name for x in (HERE / "sim").iterdir() if x.suffix in (".js", ".css")):   # the Simulator tab (site/sim/: every
        # module it imports, bk.js too; docs/WEB.md)
        shutil.copy(HERE / "sim" / f, ed / "sim" / f)
    (ed / "installer" / "site.json").write_text(json.dumps(site, indent=1) + "\n", encoding="utf-8")
    builder_site(out, ed / "builder")


def flavours_of(manifest):
    """the manifest's entries as [{id, title, description, profile, pkg}], pkg the newest file matching its "file" glob"""
    out = []
    for f in json.loads(Path(manifest).read_text(encoding="utf-8"))["flavours"]:
        if not re.fullmatch(r"[a-z0-9-]+", f["id"]):
            raise SystemExit(f"{manifest}: flavour id {f['id']!r} must be lowercase letters, digits and -")
        hits = sorted(map(Path, glob.glob(str(HERE.parent / f["file"]))), key=lambda p: p.stat().st_mtime)
        if not hits:
            raise SystemExit(f"{manifest}: flavour {f['id']}: no package matches {f['file']} (build its profile first)")
        sims = sorted(map(Path, glob.glob(str(HERE.parent / f["sim"]))), key=lambda p: p.stat().st_mtime) if f.get("sim") else []
        out.append({**f, "pkg": hits[-1], "sim": sims[-1] if sims else None})   # (its simulator: tools/sim.py --wasm)
    return out


def published_profiles():
    """the profiles marked "# publish: yes" (config/profiles): the flavours a release offers on the site -> {id: its
    "# name:" (else the id)}"""
    out = {}
    for f in (HERE.parent / "config" / "profiles").glob("*.config"):
        text = f.read_text(encoding="utf-8")
        if re.search(r"^#\s*publish:\s*yes\b", text, re.M | re.I):
            m = re.search(r"^#\s*name:\s*(.+?)\s*$", text, re.M)
            out[f.stem] = m.group(1) if m else f.stem
    return out


# a release's packages left off the site: v0.1's user-default was a personal default, not a flavour (the user, 2026-10-25)
HIDDEN_RELEASE_PROFILES = {"user-default"}


SHA_RE = re.compile(r"[0-9a-f]{40}")
RELEASE_PKG = re.compile(r"optimist-[0-9][0-9A-Za-z.]*-([A-Za-z0-9_-]+)")   # (a profile id: mots-config)


def releases_of(folder, manifest=HERE / "flavours.json"):
    """DIR/TAG/release.json ({tag, date, sha}) + DIR/TAG/optimist-VER-PROFILE.fwsc (release.yml's names) -> the releases,
    highest version first (release_order):[{tag, date, sha, flavours: [{id, title, description, pkg, sim}]}]: every package the release carries (a
    release is what it shipped: v0.1's profiles were renamed since, and today's "# publish" marks hid it, the user
    2026-10-25), titled as site/flavours.json titles a flavour of that profile, else by the profile's "# name:", else its
    id. sha: the tag's commit ("" when unknown); sim: DIR/TAG/optimist-sim-PROFILE.wasm when pages.yml built it from the
    tag's source (else None)"""
    listed = json.loads(Path(manifest).read_text(encoding="utf-8"))["flavours"]
    titled = {f["profile"]: f for f in listed}
    rank = {f["profile"]: k for k, f in enumerate(listed)}   # (the manifest's flavours first, in its order: the default first)
    published = published_profiles()
    out = []
    for d in sorted(Path(folder).iterdir()) if Path(folder).is_dir() else []:
        meta = d / "release.json"
        if not meta.is_file():
            continue
        info = json.loads(meta.read_text(encoding="utf-8"))
        tag, date = str(info.get("tag", "")), str(info.get("date", ""))
        sha = str(info.get("sha", ""))
        if not re.fullmatch(r"v[0-9A-Za-z._-]{1,32}", tag):
            raise SystemExit(f"{meta}: tag {tag!r} is not a release tag (v0.1, v0.2-rc1)")
        flavours = []
        for f in sorted(d.glob("optimist-*.fwsc")):
            m = RELEASE_PKG.fullmatch(f.stem)
            if not m or m.group(1) in HIDDEN_RELEASE_PROFILES:
                continue                                 # (not a release package, or one left off)
            t = titled.get(m.group(1), {})
            sim = d / f"optimist-sim-{m.group(1)}.wasm"
            flavours.append({"id": m.group(1), "title": t.get("title", published.get(m.group(1), m.group(1))),
                             "description": t.get("description", ""), "pkg": f, "sim": sim if sim.is_file() else None})
        if flavours:
            flavours.sort(key=lambda f: (rank.get(f["id"], len(rank)), f["id"]))
            out.append({"tag": tag, "date": date, "sha": sha if SHA_RE.fullmatch(sha) else "", "flavours": flavours})
    return sorted(out, key=release_order, reverse=True)


def release_order(release):
    """a release's place in the list, highest version first: (the tag's numbers, a final release above its -rc, the
    date). Not the date alone: v0.2.1, a backport published the day after v0.4, became "latest" and the builder started
    on a commit on no branch, which the cloud build refuses (issue 331, 2026-12-02)"""
    m = re.fullmatch(r"v(\d+(?:\.\d+)*)(.*)", release["tag"])
    nums = tuple(int(n) for n in m.group(1).split(".")) if m else ()
    suffix = m.group(2) if m else release["tag"]
    return (nums, suffix == "", suffix, release["date"])


def latest_of(releases):
    """the latest published release (releases_of: newest first) as site.json's "latest", {tag, sha, date}: where the
    builder and the simulator start (the user, 2026-10-26: "by default it should pick the last release tag, not main");
    None when there is none or its commit is unknown (the pages then start from main, the site's own copy)"""
    if not releases or not SHA_RE.fullmatch(releases[0].get("sha") or ""):
        return None
    r = releases[0]
    return {"tag": r["tag"], "sha": r["sha"], "date": r["date"]}


def release_sims(folder):
    """what pages.yml builds from the latest release's own source: [(tag, sha, profile)] for each of its packages
    (releases_of: the ones the site lists); none when the latest release's commit is unknown"""
    rs = releases_of(folder)
    latest = latest_of(rs)
    return [(latest["tag"], latest["sha"], f["id"]) for f in rs[0]["flavours"]] if latest else []


# the identities a site's package may have: Optimist's own (FM-1_7NN), Felucca's (FM-1_9NN), and the release on fm1-base's
# (FM-1_709NN, FM-1_709NNNNNN, before 0.4 FM-1_79NN, FM-1_79NNNNNN: tools/flash.py OPTIMIST_ID; 2026-10-29 the 3-digit check refused the user's FM-1_7900 build)
SITE_ID = re.compile(r"FM-1_[79]\d\d|FM-1_(79|709)\d{2}(\d{4})?")


def mflasher_release():
    """the pinned M-Flasher release (tools/mflasher.py: the one source of truth) for the installer's download-mode help"""
    sys.path.insert(0, str(HERE.parent / "tools"))
    import mflasher
    return mflasher.site_data()


def package_entry(path, name, flavour, release="", date=""):
    """one package of the site: checked (an Optimist / Felucca identity, the update loader in it) -> its site.json entry"""
    raw = Path(path).read_bytes()
    product = package_identity(raw)
    if not SITE_ID.fullmatch(product):
        raise SystemExit(f"{path}: identity {product!r} is not an Optimist (FM-1_7xx, FM-1_709.., FM-1_79..) or Felucca (FM-1_9xx) "
                         "package")
    if raw.find(b"FELUCCA-LOADER-1") < 0:              # the update loader (firmware/loader) carries this tag
        raise SystemExit(f"{path}: no Felucca update loader in it")
    digest = hashlib.sha256(raw).hexdigest()
    entry = {"id": flavour["id"], "title": flavour["title"], "description": flavour.get("description", ""),
             "pkg": "../../firmware/" + name, "product": product, "release": release, "date": date,
             "sha256": digest}   # the page checks the download against it
    boot = install_bootloader(path, digest)
    return {**entry, "bootloader": boot} if boot else entry


def install_bootloader(path, digest):
    """the builder's BOOTLOADER from PACKAGE.install.json beside the package (tools/install_meta.py), when it is for this very
    package (its SHA-256); None otherwise (the page then shows: no build setting)"""
    side = Path(path).with_name(Path(path).stem + ".install.json")
    try:
        meta = json.loads(side.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return None
    ok = isinstance(meta, dict) and meta.get("sha256") == digest and meta.get("bootloader") in ("keep", "m-bootloader")
    return meta["bootloader"] if ok else None


def landing_page():
    """the site's About page, its front page (https://w0ts.github.io/optimist/): the shared header and style, and the README's
    content as sections (site/site_about.py). No redirect: every old deep link (webapp/..., privacy.html) is unchanged"""
    import site_about
    head = "".join(('<!doctype html>\n<html lang="en">\n<head>\n<meta charset="utf-8">\n<meta name="viewport" content="initial-scale=1, width=device-width">\n',
                    "<title>w0ts / Optimist</title>\n",
                    '<meta name="description" content="Optimist, a modular, free, open-source firmware for the M-VAVE FM-1: installer, builder, simulator and editor.">\n',
                    '<link rel="icon" href="icon.svg" type="image/svg+xml"><link rel="icon" href="favicon.ico" sizes="32x32">\n',
                    '<link rel="apple-touch-icon" href="apple-touch-icon.png"><link rel="manifest" href="manifest.webmanifest">\n',
                    f'<link rel="stylesheet" href="{COMMON_CSS}">\n<style>{shared_css()}</style>\n{SWITCHER}\n</head>\n'))
    return (head + f'<body>\n{shared_header("about", "Optimist", root=True)}\n<main>\n{site_about.about_body(app_badges(auto=False))}</main>\n</body>\n</html>\n')


def sdcard_page():
    """the SD card page (webapp/sd-card/, site/site_sdcard.py): the shared header (its SD card tab current) and style"""
    import site_sdcard
    head = "".join(('<!doctype html>\n<html lang="en">\n<head>\n<meta charset="utf-8">\n<meta name="viewport" content="initial-scale=1, width=device-width">\n',
                    "<title>w0ts / Optimist SD card</title>\n",
                    '<meta name="description" content="The SD card board for the M-VAVE FM-1: order it from JLCPCB, print its tray, fit it.">\n',
                    '<link rel="icon" href="../../icon.svg" type="image/svg+xml"><link rel="icon" href="../../favicon.ico" sizes="32x32">\n',
                    f'<link rel="stylesheet" href="{COMMON_CSS}">\n<style>{shared_css()}</style>\n{SWITCHER}\n</head>\n'))
    return (head + f'<body>\n{shared_header("sd-card", "Optimist")}\n<main>\n{site_sdcard.sdcard_body()}</main>\n</body>\n</html>\n')


def sdcard_site(out):
    """webapp/sd-card/index.html and its pictures (assets/sd-card/); -> the photos still to come"""
    import site_sdcard
    html = sdcard_page()
    page = out / "webapp" / "sd-card"
    page.mkdir(parents=True, exist_ok=True)
    (page / "index.html").write_text(html, encoding="utf-8")
    pics = out / "assets" / "sd-card"
    pics.mkdir(parents=True, exist_ok=True)
    for name in site_sdcard.PICTURES:
        shutil.copy(HERE.parent / "assets" / "sd-card" / name, pics / name)
    return site_sdcard.todo_photos(html)


def manual_page(title, body):
    """a page of the user manual (webapp/manual/, site/site_manual.py): the shared header (its Manual tab current) and style"""
    import site_manual
    head = "".join(('<!doctype html>\n<html lang="en">\n<head>\n<meta charset="utf-8">\n<meta name="viewport" content="initial-scale=1, width=device-width">\n',
                    f"<title>w0ts / Optimist manual / {html_escape(title)}</title>\n",
                    '<meta name="description" content="The Optimist manual: how to use Optimist on the M-VAVE FM-1.">\n',
                    '<link rel="icon" href="../../icon.svg" type="image/svg+xml"><link rel="icon" href="../../favicon.ico" sizes="32x32">\n',
                    f'<link rel="stylesheet" href="{COMMON_CSS}">\n<style>{shared_css()}\n{site_manual.STYLE}</style>\n{SWITCHER}\n</head>\n'))
    return head + f'<body>\n{shared_header("manual", "Optimist")}\n<main>\n{body}</main>\n</body>\n</html>\n'


def manual_site(out):
    """webapp/manual/: the contents page and one page a topic"""
    import site_manual
    page = out / "webapp" / "manual"
    page.mkdir(parents=True, exist_ok=True)
    for name, (title, body) in site_manual.pages().items():
        (page / name).write_text(manual_page(title, body), encoding="utf-8")


def launchpad_page(title, body):
    """a page of the Launchpad pages (webapp/launchpad/, site/site_launchpad.py): the shared header (its Launchpad tab current) and style"""
    import site_launchpad
    head = "".join(('<!doctype html>\n<html lang="en">\n<head>\n<meta charset="utf-8">\n<meta name="viewport" content="initial-scale=1, width=device-width">\n',
                    f"<title>w0ts / Optimist / {html_escape(title)}</title>\n",
                    '<meta name="description" content="Ableton Link and jank, and a Novation Launchpad that plays and edits the M-VAVE FM-1 running Optimist.">\n',
                    '<link rel="icon" href="../../icon.svg" type="image/svg+xml"><link rel="icon" href="../../favicon.ico" sizes="32x32">\n',
                    f'<link rel="stylesheet" href="{COMMON_CSS}">\n<style>{shared_css()}\n{site_launchpad.STYLE}</style>\n{SWITCHER}\n</head>\n'))
    return head + f'<body>\n{shared_header("launchpad", "Optimist")}\n<main>\n{body}</main>\n</body>\n</html>\n'


def launchpad_site(out):
    """webapp/launchpad/: one page a part"""
    import site_launchpad
    page = out / "webapp" / "launchpad"
    page.mkdir(parents=True, exist_ok=True)
    for name, (title, body) in site_launchpad.pages().items():
        (page / name).write_text(launchpad_page(title, body), encoding="utf-8")


def main(version, out, flavours=None, releases=None, sims=None):
    """flavours: the development packages, flavours_of(manifest) (this commit's build); releases: releases_of(DIR); neither:
    a site with no firmware (the local one). sims: [{id, title, sim}] simulators with no package (the local one, make web):
    the Simulator tab lists them, the installer does not"""
    out = Path(out)
    flavours, releases, sims = flavours or [], releases or [], sims or []
    html = (HERE / "installer" / "index.html").read_text(encoding="utf-8")
    ver = re.sub(r"[^A-Za-z0-9.-]", "-", version)
    packages, files = [], []
    for r in releases:                                  # the releases first, newest first: the installer's default pick
        for fl in r["flavours"]:
            name = f"r/{r['tag']}/{Path(fl['pkg']).name}"
            packages.append(package_entry(fl["pkg"], name, fl, r["tag"], r["date"]))
            files.append((Path(fl["pkg"]), name))
            if fl.get("sim"):                           # its simulator, built from the tag's source (pages.yml)
                packages[-1]["sim"] = "../../firmware/" + name.replace(".fwsc", ".wasm")
                files.append((Path(fl["sim"]), name.replace(".fwsc", ".wasm")))
    for fl in flavours:
        name = f"optimist-{ver}-{fl['id']}.fwsc"
        packages.append(package_entry(fl["pkg"], name, fl))
        files.append((Path(fl["pkg"]), name))
        if fl.get("sim"):                               # the flavour's simulator (the Simulator tab: site/sim/sim.js)
            packages[-1]["sim"] = "../../firmware/" + name.replace(".fwsc", ".wasm")
            files.append((Path(fl["sim"]), name.replace(".fwsc", ".wasm")))
    stock = HERE / "stock" / STOCK_NAME              # M-VAVE's V15 (Apache-2.0): the installer's return to stock, no download
    stock_sha = hashlib.sha256(stock.read_bytes()).hexdigest()
    if stock_sha != STOCK_SHA256:
        raise SystemExit(f"{stock}: sha256 {stock_sha}, not M-VAVE's V15 ({STOCK_SHA256})")
    files.append((stock, STOCK_NAME))
    boot = HERE / "fm1base" / "m-bootloader" / f"fm1-uboot-{MBOOT_VERSION}.fwsc"   # m-bootloader (MIT): offered after the firmware
    files.append((boot, MBOOT_NAME))
    boot_file = boot.with_suffix(".boot")               # (M-Flasher's: m-flasher bootloader --file)
    boot_file_name = MBOOT_NAME.replace(".fwsc", ".boot")
    files.append((boot_file, boot_file_name))
    files.append((HERE / "fm1base" / "m-bootloader" / "LICENSE", "m-bootloader-LICENSE.txt"))
    sim_list = []
    for x in sims:                                      # (a simulator alone: no firmware to install from it)
        name = f"optimist-sim-{x['id']}.wasm"
        sim_list.append({"id": x["id"], "title": x["title"], "sim": "../../firmware/" + name})
        files.append((Path(x["sim"]), name))
    site = {"version": version, "source": source_ref(), "packages": packages, "sims": sim_list,
            "repo": os.environ.get("GITHUB_REPOSITORY") or "w0ts/optimist",     # (the cloud builds' list: installer.js)
            "stock": {"pkg": "../../firmware/" + STOCK_NAME, "sha256": stock_sha},
            "boot": {"pkg": "../../firmware/" + MBOOT_NAME, "version": MBOOT_VERSION, "sha256": hashlib.sha256(boot.read_bytes()).hexdigest(),
                     "file": {"url": "../../firmware/" + boot_file_name, "name": boot_file_name,
                              "sha256": hashlib.sha256(boot_file.read_bytes()).hexdigest()}}}
    site["mflasher"] = mflasher_release()
    latest = latest_of(releases)
    if latest:                                          # (the builder's and the simulator's default: builder.js, sim.js)
        site["latest"] = latest
    meta = json.dumps(site)
    missing = [m for m in ("/*INSTALLER*/", "/*META*/") if html.count(m) != 1]
    if missing:          # each placeholder exactly once, or the page and this script disagree
        raise SystemExit(f"site/installer/index.html must contain {missing[0]} once; update make_site.py")
    html = html.replace("/*INSTALLER*/", installer_module(inline=True)).replace("/*META*/", meta)
    html = styled(html, "installer", "site/installer/index.html")
    webapp, fw = out / "webapp", out / "firmware"
    inst, ed = webapp / "installer", webapp / "editor"
    for folder in (inst, ed, fw):
        folder.mkdir(parents=True, exist_ok=True)
    stale = ("felucca-*.fwsc", "sloop-*.fwsc", "optimist-*.fwsc", "optimist-*.wasm")    # only the current packages stay
    for old in [hit for pattern in stale for hit in fw.glob(pattern)]:
        os.remove(old)
    shutil.rmtree(fw / "r", ignore_errors=True)
    (inst / "index.html").write_text(html, encoding="utf-8")   # the standalone installer
    (inst / "installer.js").write_text(installer_module(inline=False), encoding="utf-8")   # for the one-page app
    (inst / "site.json").write_text(json.dumps(site, indent=1) + "\n", encoding="utf-8")
    for src, name in files:
        (fw / name).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy(src, fw / name)
    (ed / "index.html").write_text(editor_page(), encoding="utf-8")
    words = out / "words"                                  # the screen reader's words files (fm1-reader; site/words: every one
    words.mkdir(parents=True, exist_ok=True)               # a firmware ever pointed at, never changed: the HELLO's link names it)
    for f in sorted((HERE / "words").glob("*.json")):
        shutil.copy(f, words / f.name)
    builder_site(out)
    editor_modules(ed, out, site)
    shutil.copy(HERE / "TERMINUS-LICENSE.txt", inst / "TERMINUS-LICENSE.txt")      # (the style's font)
    fonts = ("fukiai.ttf", "FUKIAI-LICENSE.txt", "TERMINUS-LICENSE.txt", "JETBRAINSMONO-LICENSE.txt")
    for name in filter(lambda n: (HERE / n).exists(), fonts):     # the editor's font files, those present
        shutil.copy(HERE / name, ed / name)
    for f in ICONS:                                 # the icon: the site root, linked relatively by every page
        shutil.copy(HERE.parent / "assets" / "logo" / f, out / f)
    (out / "manifest.webmanifest").write_text(json.dumps({
        "name": "Optimist", "short_name": "Optimist", "start_url": "webapp/editor/", "display": "standalone",
        "background_color": "#141617", "theme_color": "#141617",
        "icons": [{"src": "icon-192.png", "sizes": "192x192", "type": "image/png"},
                  {"src": "icon-512.png", "sizes": "512x512", "type": "image/png"}]}, indent=2) + "\n", encoding="utf-8")
    (out / "assets" / "screens").mkdir(parents=True, exist_ok=True)       # the About page's pictures of the FM-1's screen
    import site_about
    for f in site_about.SCREENS:
        shutil.copy(HERE.parent / "assets" / "screens" / f, out / "assets" / "screens" / f)
    for f in NOTICES:                               # the site root: ../../LICENSE etc. from the installer page
        dst = out / f
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy(HERE.parent / f, dst)
    landing = landing_page()
    (out / "index.html").write_text(landing, encoding="utf-8")
    todo = sdcard_site(out)
    manual_site(out)
    launchpad_site(out)
    if todo:
        print(f"site: webapp/sd-card: {len(todo)} photo(s) still to come: " + "; ".join(todo))
    privacy = (HERE.parent / "ios" / "OptimistMirror" / "privacy.html").read_text(encoding="utf-8")   # (the app's policy URL)
    if privacy.count(TITLE_ICON_MARK) != 1:
        raise SystemExit(f"ios/OptimistMirror/privacy.html must contain {TITLE_ICON_MARK} once; update make_site.py")
    (out / "privacy.html").write_text(privacy.replace(TITLE_ICON_MARK, title_icon()), encoding="utf-8")
    print(f"site: {out}: webapp/installer, webapp/editor, webapp/builder, " + ", ".join(f"firmware/{n}" for _, n in files))


def release_site(version, out, pkg, emu=True):
    """the release's own site (the release build: Optimist as an fm1-base app) into out: its front page, install page (the
    package, m-bootloader offered after it), manual, emulator and package (tools/fm1base.py site)"""
    sys.path.insert(0, str(HERE.parent / "tools"))
    import fm1base
    try:
        print(fm1base.site(pkg, version, out, emu=emu))
    except fm1base.FM1BaseError as e:
        raise SystemExit(f"release site: {e}")


if __name__ == "__main__":
    args = sys.argv[1:]
    release_pkg = None
    if "--release-pkg" in args:                 # (beside --local or --flavours: the release's site under OUT_DIR/release)
        k = args.index("--release-pkg")
        release_pkg = args[k + 1] if k + 1 < len(args) else sys.exit(__doc__)
        del args[k:k + 2]
    if args[:1] == ["--builder"] and len(args) == 2:
        Path(args[1]).mkdir(parents=True, exist_ok=True)
        for f in ICONS:                             # (the page's icon links: ../../icon.svg ...)
            shutil.copy(HERE.parent / "assets" / "logo" / f, Path(args[1]) / f)
        print(f"builder: {builder_site(args[1])}")
    elif args[:1] == ["--profiles"]:
        print("\n".join(f["profile"] for f in json.loads((HERE / "flavours.json").read_text(encoding="utf-8"))["flavours"]))
    elif args[:1] == ["--release-sims"] and len(args) == 2:
        print("\n".join(" ".join(x) for x in release_sims(args[1])))
    elif args[:1] == ["--flavours"] and len(args) in (4, 6) and (len(args) == 4 or args[4] == "--releases"):
        main(args[2], args[3], flavours_of(args[1]), releases_of(args[5], args[1]) if len(args) == 6 else None)
    elif args[:1] == ["--local"] and len(args) == 3:
        main(args[1], args[2])
    elif args[:1] == ["--release-site"] and len(args) == 4:
        release_site(args[1], args[2], args[3])
        release_pkg = None
    else:
        sys.exit(__doc__)          # a usage error: the docstring is the usage
    if release_pkg and args[:1] in (["--local"], ["--flavours"]):
        version = args[1] if args[0] == "--local" else args[2]
        release_site(version, str(Path(args[-1] if args[0] == "--local" else args[3]) / "release"), release_pkg)
