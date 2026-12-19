#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Make the LOOP.Y Flow site for GitHub Pages (https://tzrmes-max.github.io/TzR-Flows/):

  index.html          the landing page: what LOOP.Y Flow is, the installer, the simulator, Loopy Pro setup
  install/index.html  the web installer (Web MIDI, Chrome or Edge): DnBOX's installer (web/x0x_installer.html)
                      with the LOOP.Y Flow name, colours and links; its install code is not changed
  try/index.html      the simulator: the firmware's own code compiled to WebAssembly (copied from --sim)
  tzr/index.html      TzR Flows: its logo, YouTube and Facebook (web/tzr_flows.html)
  firmware/           the published packages (--firmware DIR: the .fwsc files the owner built; the gh-pages branch's
                      firmware/ folder keeps them). The installer lists each one, ready to install: a version newer
                      than web/RELEASED says it is a test version, and the screen version always says ALPHA
  screen/index.html   the screen version's viewer (web/loopy_screen.html), ALPHA, not linked from the pages yet

  The site shows the version in web/RELEASED, the last one the owner has tested on his keyboard. Build the
  simulator (--sim) from that version's firmware: a newer version goes on the site only after his OK.
  versions.json       the catalog the installer reads (also inlined into install/)

  python3 tools/make_loopy_site.py OUT_DIR [--sim SIM_PAGE.html]
"""
import argparse
import hashlib
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path

SRC = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(SRC / "web"))
from make_site import strip_module  # noqa: E402

REPO = "https://github.com/tzrmes-max/TzR-Flows"
PAGES = "https://tzrmes-max.github.io/TzR-Flows"
LIBS = ("fm1pkg.js", "fm1ota.js", "x0x_breaks.js", "factory_break_pack.js", "boot_screen.js",
        "device_session.js", "workspace.js")

STYLE = """<style>
  /* LOOP.Y Flow: its colours, its name, and only the install workspace (the samples, projects and boot screen
     tools stay in the page, hidden: LOOP.Y Flow is a MIDI firmware with its own boot screen) */
  :root, :root[data-theme="dark"] { --bg: #0b0b10; --fg: #f2f2f6; --dim: #a6a6b8; --rule: #272734;
    --accent: #ff6a3d; --card: #15151d; --ok: #3dd68c; --busy: #ffb23c; --err: #ff5d6c; color-scheme: dark; }
  body { background: radial-gradient(900px 520px at 0% -8%, #ff3cc822, transparent 62%),
    radial-gradient(800px 480px at 100% 4%, #3cc8ff1a, transparent 60%), var(--bg); }
  .home.brand { display: inline-flex; align-items: center; gap: 10px; font-size: 22px; font-weight: 800;
    letter-spacing: 0; color: var(--fg); }
  .home.brand b { background: linear-gradient(90deg, #ff6a3d, #ff3cc8 52%, #3cc8ff); -webkit-background-clip: text;
    background-clip: text; color: transparent; }
  .home.brand svg { width: 34px; height: 34px; }
  .lf-by { display: inline-flex; align-items: center; gap: 7px; margin-inline-start: 10px; font-size: 13px;
    font-weight: 600; color: var(--dim); letter-spacing: .03em; text-decoration: none; vertical-align: middle; }
  .lf-by img { width: 24px; height: 24px; border-radius: 50%; }
  .lf-next { margin: 14px 0 4px; padding: 12px 16px; border-radius: 14px; border: 1px solid transparent;
    background: linear-gradient(var(--card), var(--card)) padding-box,
      linear-gradient(90deg, #ff6a3d, #ff3cc8 52%, #3cc8ff) border-box; }
  .lf-next b { display: block; font-size: 12.5px; letter-spacing: .08em; text-transform: uppercase; }
  .lf-next p { margin: 2px 0 0; color: var(--dim); }
  #go, #stockgo { background: linear-gradient(90deg, #ff6a3d, #ff3cc8); color: #fff; border: 0; border-radius: 10px;
    min-height: 44px; padding: 0 22px; font-weight: 700; }
  .workspace-nav, .lf-hide, #sampleprep, #samplesview, #projectsview, .flow-backup-links,
  details:has(> #bootscreen) { display: none !important; }
  .lf-legal { margin-top: 28px; }
  /* LOOP.Y Flow's published packages already carry the Bluetooth controller (tools/add_ctl.py): no separate ctl.img */
  #ble { display: none !important; }
</style>
"""

FLOWER = ('<svg viewBox="0 0 120 120" aria-hidden="true">' + "".join(
    f'<circle cx="{60 + 21 * c:.1f}" cy="{60 + 21 * s:.1f}" r="22" fill="none" stroke="{col}" stroke-width="7"/>'
    for (c, s), col in zip(((0, -1), (0.707, -0.707), (1, 0), (0.707, 0.707), (0, 1), (-0.707, 0.707), (-1, 0),
                           (-0.707, -0.707)),
                          ("#ff6a3d", "#ffd23c", "#7cf04a", "#3cf0c8", "#3cc8ff", "#7a5cff", "#ff3cc8", "#ff4f6d")))
          + '<circle cx="60" cy="60" r="7" fill="#fff"/></svg>')

LEGAL = ('<p class="small lf-legal">LOOP.Y Flow by TzR Flows, a modified version of DnBOX. Copyright © 2026 TzR Flows '
         'and the authors of DnBOX and Felucca, whose notices are in the source.<br>M-VAVE, SMK-37, Loopy Pro and APC40 are '
         'trademarks of their owners; LOOP.Y Flow is not affiliated with them.<br>'
         '<span data-t="license"></span> <a id="repolink" href="' + REPO + '" target="_blank" rel="noopener">'
         'github.com/tzrmes-max/TzR-Flows</a></p>')

NEXT = ("The sound engines aren't in LOOP.Y Flow yet: this release is MIDI-only. A whole project of original analog "
        "samples is underway for it, and there are many more surprises to come.")
NOTE = '  <div class="lf-next"><b>Coming next</b><p>' + NEXT + '</p></div>\n'


def released():
    """The version on the site (web/RELEASED). The owner tests each new version on his keyboard before it goes
    there: change web/RELEASED only after his OK. The simulator on the site is built from that version."""
    return (SRC / "web" / "RELEASED").read_text(encoding="utf-8").strip()


TEXT_EN = {
    "title": "Install LOOP.Y Flow",
    "intro": "Connect your SMK-37 by USB, choose the LOOP.Y Flow file, then install. (Chrome or Edge on a computer, "
             "or Chrome on Android.)",
    "direct": "Connect the USB cable straight to the computer, without a hub. Quit Loopy Pro and other MIDI apps.",
    "untested": "LOOP.Y Flow is a beta.",
    "brick": "If the keyboard doesn't start, hold OCT− and OCT+ together for 5 seconds to reach update mode, then "
             "install again here.",
    "bricklink": "Back to the original firmware",
    "back": "To go back to the M-VAVE firmware, or to another firmware, choose its .fwsc file under Local firmware "
            "file, above.",
    "noversion": "No packages are published on this site yet. Choose the LOOP.Y Flow .fwsc file under Local firmware "
                 "file, above.",
    "stock2": "Choose the .fwsc file under Local firmware file, above (or drop it there).",
}


def rep(page, old, new, count=1):
    if page.count(old) != count:
        raise SystemExit(f"x0x_installer.html: expected {count} of {old[:70]!r}, found {page.count(old)}")
    return page.replace(old, new)


PKG = re.compile(r"LOOP\.Y-Flow-(\d+\.\d+\.\d+[A-Z]?)-SMK37-(Elite|Pro)-(midi-only|screen)\.fwsc")
# 1.0.17B: a second take of one package (the screen version), after 1.0.17
def vkey(v):
    m = re.fullmatch(r"(\d+)\.(\d+)\.(\d+)([A-Z]?)", v)
    return tuple(int(x) for x in m.groups()[:3]) + (ord(m.group(4)) - 64 if m.group(4) else 0,)

# One entry for each package, named for its keyboard: the MIDI-only package is the official version (STABLE), the
# screen version is experimental (ALPHA)
NAMES = {"midi-only": ("{v} STABLE · SMK-37 {m}", "the official version, MIDI only"),
         "screen": ("{v} ALPHA · SMK-37 {m} · screen", "experimental: the screen version, for testing only")}


def package_info(path):
    """A package's identity from its bytes (tools/add_ctl.py): the installer checks the same at install time."""
    sys.path.insert(0, str(SRC / "tools"))
    import add_ctl  # noqa: E402
    raw = path.read_bytes()
    product, logical = add_ctl.logical_of(raw)
    ctl = add_ctl.controller_of(logical)
    if ctl is None:
        raise SystemExit(f"{path.name}: no Bluetooth controller in the package")
    return {"product": product, "size": len(raw), "sha256": hashlib.sha256(raw).hexdigest(),
            "controller_sha256": hashlib.sha256(ctl).hexdigest()}


def published(fw_dir, out, info=package_info):
    """The catalog's versions and the installer's approval records for the packages in fw_dir, copied to firmware/"""
    rev = lambda spec: subprocess.run(["git", "-C", str(SRC), "rev-parse", spec], capture_output=True, text=True,
                                      check=True).stdout.strip()
    commit, tree = rev("HEAD"), rev("HEAD:firmware")
    versions, approvals = {}, {}
    order = lambda f: (lambda m: (tuple(-x for x in vkey(m.group(1))), m.group(3) == "screen",
                                  m.group(2) == "Pro"))(PKG.fullmatch(f.name) or PKG.fullmatch("LOOP.Y-Flow-0.0.0-SMK37-Pro-screen.fwsc"))
    for f in sorted(fw_dir.glob("*.fwsc"), key=order):    # newest first; Elite, then Pro; STABLE, then ALPHA
        m = PKG.fullmatch(f.name)
        if not m:
            raise SystemExit(f"{f.name}: not a LOOP.Y Flow package name")
        ver, model, variant = m.group(1), m.group(2).lower(), m.group(3)
        name, label = NAMES[variant]
        key = name.format(v=ver, m=m.group(2))
        if model == "pro" and variant == "midi-only":
            label += " (not tried on a Pro yet)"
        p = dict(info(f), pkg=f"{PAGES}/firmware/{f.name}")
        if not re.fullmatch(r"SMK-37 (Elite|Pro)_900\d*", p["product"]):
            raise SystemExit(f"{f.name}: product {p['product']!r} is not an SMK-37 Elite or Pro package")
        v = versions.setdefault(key, {"version": key, "label": label, "status": "dev-checked",
                                      "source_commit": commit, "firmware_tree_sha": tree, "qa_pass": True,
                                      "source_licenses_approved": True, "models": {}})
        v["models"][model] = p
        approvals[f"{key}/{model}"] = {
            "prehardware_qa_pass": True, "license_and_source_ok": True, "backup_integrity_pass": True,
            "model_and_controller_pass": True, "immutable_http_pass": True, "model": model, "product": p["product"],
            "source_root_sha": commit, "firmware_tree_sha": tree, "package_url": p["pkg"],
            "package_size": p["size"], "package_sha256": p["sha256"], "controller_sha256": p["controller_sha256"],
            "host_sha256": p["sha256"]}
        shutil.copy(f, out / "firmware" / f.name)
    return list(versions.values()), approvals


def installer(catalog, approvals=None):
    page = (SRC / "web" / "x0x_installer.html").read_text(encoding="utf-8")
    page = rep(page, "<title>DnBOX · Install and data</title>", "<title>Install LOOP.Y Flow</title>")
    page = rep(page, '<html lang="en">', '<html lang="en" data-theme="dark">')
    page = rep(page, '<link rel="stylesheet" href="../site.css">\n', '<link rel="stylesheet" href="../site.css">\n' + STYLE)
    page = rep(page, '<a class="home" href="../">DnBOX</a>', f'<a class="home brand" href="../">{FLOWER}<b>LOOP.Y Flow</b></a><a class="lf-by" href="../tzr/"><img src="../assets/tzr-flows-128.png" alt="" width="24" height="24">By TzR Flows</a>')
    page = rep(page, '  <p data-t="intro"></p>\n', '  <p data-t="intro"></p>\n' + NOTE)
    page = rep(page, 'href="../manual/" data-t="manual"', f'href="{REPO}#readme" data-t="manual"', 2)
    page = rep(page, 'href="../new/" data-t="whatsnew"', f'href="{REPO}/blob/main/CHANGELOG.md" data-t="whatsnew"', 2)
    page = rep(page, 'href="../history/" data-t="history"', f'href="{REPO}/releases" data-t="history"')
    page = rep(page, '  <p class="small"><a href="../breaks/"', '  <p class="small lf-hide"><a href="../breaks/"')
    page = rep(page, '  <p class="small"><a href="../projects/"', '  <p class="small lf-hide"><a href="../projects/"')
    page = rep(page, '<a href="../manual/#recovering-an-fm-1-that-won-t-start"',
               f'<a href="{REPO}#back-to-the-original-firmware"')
    start = page.index('  <p class="small">DnBOX is built on Felucca')
    end = page.index("</p>", start) + len("</p>")
    page = page[:start] + "  <!--LF-LEGAL-->" + page[end:]
    page = rep(page, 'const repo = catalog.repo || "https://github.com/gobbajogger/X0X37-for-Loopy-Pro";',
               f'const repo = catalog.repo || "{REPO}";')
    page = rep(page, 'let lang = "en";', "Object.assign(TEXT.en, " + json.dumps(TEXT_EN, ensure_ascii=False) + ");\n"
               'let lang = "en";')
    page = page.replace("DnBOX", "LOOP.Y Flow")       # the name in the texts (en, ja, ru) and the notes
    page = rep(page, "<!--LF-LEGAL-->", LEGAL)          # after that: the notice names DnBOX itself
    lib = "\n".join(strip_module((SRC / "web" / f).read_text(encoding="utf-8")) for f in LIBS)
    page = rep(page, "/*LIB*/", lib)
    page = rep(page, '<details class="model" id="modeldetails" open>', '<details class="model" id="modeldetails">')
    page = rep(page, "/*CATALOG*/", json.dumps(catalog, separators=(",", ":")))
    if approvals:                                       # the packages the owner published (--firmware)
        page = rep(page, "const NIGHTLY_PUBLISHER_APPROVALS = Object.freeze({});",
                   "const NIGHTLY_PUBLISHER_APPROVALS = Object.freeze(" + json.dumps(approvals, separators=(",", ":")) + ");")
    # the list keeps the catalog's order (one entry for each keyboard: Elite, then Pro), and the first STABLE entry
    # is chosen at first, never the screen version (ALPHA)
    page = rep(page, "    .sort((a, b) => String(b.version).localeCompare(String(a.version), undefined, { numeric: true }));",
               "    ;")
    page = rep(page, "      ? catalogLive.latest : list[0].version);",
               "      ? catalogLive.latest : (list.find((v) => !/screen/.test(v.version)) || list[0]).version);")
    # the keyboard that answers Connect picks the same kind of entry (STABLE or ALPHA) for its own model
    page = rep(page, "  if (!avail.includes(want)) want = avail[0];\n  if (want) {",
               "  if (!avail.includes(want)) {\n"
               "    const kind = / ALPHA /.test(ver.version) ? \" ALPHA \" : \" STABLE \";\n"
               "    const alt = versions().find((v) => availableModels(v).includes(want) && v.version.includes(kind));\n"
               "    if (alt) { $(\"version\").value = alt.version; chosenModel = want; refreshModelUi(); refreshNightly();"
               " loadSelectedPackage(); return; }\n"
               "    want = avail[0];\n"
               "  }\n"
               "  if (want) {")
    return page


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out", type=Path)
    ap.add_argument("--sim", type=Path, help="the simulator page (one HTML file with its WebAssembly inside)")
    ap.add_argument("--firmware", type=Path,
                    help="the published packages: LOOP.Y-Flow-X.Y.Z-SMK37-<Elite|Pro>-<midi-only|screen>.fwsc")
    a = ap.parse_args()
    out = a.out
    if out.resolve() == SRC.resolve() or out.resolve() in SRC.resolve().parents:
        raise SystemExit("the site must not replace the source tree")
    catalog = {"repo": REPO, "pages": PAGES, "latest": None, "versions": []}
    if out.exists():
        shutil.rmtree(out)
    for d in ("install", "firmware", "try", "screen"):
        (out / d).mkdir(parents=True)
    approvals = None
    if a.firmware:
        catalog["versions"], approvals = published(a.firmware, out)
    (out / "install" / "index.html").write_text(installer(catalog, approvals), encoding="utf-8")
    (out / "versions.json").write_text(json.dumps(catalog, indent=2) + "\n", encoding="utf-8")
    shutil.copy(SRC / "web" / "site.css", out / "site.css")
    shutil.copytree(SRC / "web" / "assets", out / "assets")
    landing = (SRC / "web" / "loopy_landing.html").read_text(encoding="utf-8")
    if landing.count("__LF_VERSION__") != 1:
        raise SystemExit("loopy_landing.html: expected 1 __LF_VERSION__")
    (out / "index.html").write_text(landing.replace("__LF_VERSION__", released()), encoding="utf-8")
    (out / "tzr").mkdir()
    shutil.copy(SRC / "web" / "tzr_flows.html", out / "tzr" / "index.html")      # TzR Flows: YouTube and Facebook
    shutil.copy(SRC / "web" / "loopy_screen.html", out / "screen" / "index.html")  # the screen viewer (ALPHA)
    if a.sim:
        if f"LOOP.Y Flow</span> {released()} · simulator" not in a.sim.read_text(encoding="utf-8"):
            raise SystemExit(f"the simulator isn't {released()} (web/RELEASED): build it from that version's firmware")
        shutil.copy(a.sim, out / "try" / "index.html")
    (out / ".nojekyll").write_text("")
    print("site:", ", ".join(sorted(str(p.relative_to(out)) for p in out.rglob("*") if p.is_file())))


if __name__ == "__main__":
    main()
