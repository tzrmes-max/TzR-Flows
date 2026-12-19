#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Make the LOOP.Y Flow site for GitHub Pages (https://tzrmes-max.github.io/TzR-Flows/):

  index.html          the landing page: what LOOP.Y Flow is, the installer, the simulator, Loopy Pro setup
  install/index.html  the web installer (Web MIDI, Chrome or Edge): DnBOX's installer (web/x0x_installer.html)
                      with the LOOP.Y Flow name, colours and links; its install code is not changed
  try/index.html      the simulator: the firmware's own code compiled to WebAssembly (copied from --sim)
  tzr/index.html      TzR Flows: its logo, YouTube and Facebook (web/tzr_flows.html)
  firmware/           published packages (none yet: the installer takes a local .fwsc file)

  The site shows the version in web/RELEASED, the last one the owner has tested on his keyboard. Build the
  simulator (--sim) from that version's firmware: a newer version goes on the site only after his OK.
  versions.json       the catalog the installer reads (also inlined into install/)

  python3 tools/make_loopy_site.py OUT_DIR [--sim SIM_PAGE.html]
"""
import argparse
import json
import shutil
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


def installer(catalog):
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
    page = rep(page, "/*CATALOG*/", json.dumps(catalog, separators=(",", ":")))
    return page


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out", type=Path)
    ap.add_argument("--sim", type=Path, help="the simulator page (one HTML file with its WebAssembly inside)")
    a = ap.parse_args()
    out = a.out
    if out.resolve() == SRC.resolve() or out.resolve() in SRC.resolve().parents:
        raise SystemExit("the site must not replace the source tree")
    catalog = {"repo": REPO, "pages": PAGES, "latest": None, "versions": []}
    if out.exists():
        shutil.rmtree(out)
    for d in ("install", "firmware", "try"):
        (out / d).mkdir(parents=True)
    (out / "install" / "index.html").write_text(installer(catalog), encoding="utf-8")
    (out / "versions.json").write_text(json.dumps(catalog, indent=2) + "\n", encoding="utf-8")
    shutil.copy(SRC / "web" / "site.css", out / "site.css")
    shutil.copytree(SRC / "web" / "assets", out / "assets")
    landing = (SRC / "web" / "loopy_landing.html").read_text(encoding="utf-8")
    if landing.count("__LF_VERSION__") != 1:
        raise SystemExit("loopy_landing.html: expected 1 __LF_VERSION__")
    (out / "index.html").write_text(landing.replace("__LF_VERSION__", released()), encoding="utf-8")
    (out / "tzr").mkdir()
    shutil.copy(SRC / "web" / "tzr_flows.html", out / "tzr" / "index.html")      # TzR Flows: YouTube and Facebook
    if a.sim:
        if f"LOOP.Y Flow</span> {released()} · simulator" not in a.sim.read_text(encoding="utf-8"):
            raise SystemExit(f"the simulator isn't {released()} (web/RELEASED): build it from that version's firmware")
        shutil.copy(a.sim, out / "try" / "index.html")
    (out / ".nojekyll").write_text("")
    print("site:", ", ".join(sorted(str(p.relative_to(out)) for p in out.rglob("*") if p.is_file())))


if __name__ == "__main__":
    main()
