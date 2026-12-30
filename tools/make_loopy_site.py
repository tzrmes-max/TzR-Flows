#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Make the LOOP.Y Flow site for GitHub Pages (https://tzrmes-max.github.io/TzR-Flows/):

  index.html          the landing page: what LOOP.Y Flow is, the installer, the simulator, Loopy Pro setup
  install/index.html  the web installer (Web MIDI, Chrome or Edge): DnBOX's installer (web/x0x_installer.html)
                      with the LOOP.Y Flow name, colours and links; its install code is not changed: it only tells
                      the progress panel (PROGRESS_JS) what happens, with events
  try/index.html      the simulator: the firmware's own code compiled to WebAssembly (copied from --sim)
  tzr/index.html      TzR Flows: its logo, YouTube and Facebook (web/tzr_flows.html)
  firmware/           the published packages (--firmware DIR: the .fwsc files the owner built, -midi-only, -screen or
                      -SCRNCAST, the screen version's name from 1.0.17B; the gh-pages branch's
                      firmware/ folder keeps them). The installer lists each one, ready to install: a version newer
                      than web/RELEASED says it is a test version, and the screen version always says ALPHA
  screen/index.html   the screen version's viewer (web/loopy_screen.html), ALPHA, not linked from the pages yet
  flasher/index.html  installing with M-Flasher, the desktop app (web/flasher.html)
  mirror/index.html   Screen Mirror, the screen version's side project: what it is and how to use it (web/mirror.html)
  requests/index.html the roadmap, and a form to ask for a feature: it goes by email through FormSubmit (web/requests.html)
  lab/index.html      the Lab: side projects in development (the Screen Mirror) and demos (web/lab.html); the home page
                      links to it instead of giving the Screen Mirror a section of its own
  firmware/licenses/  the licenses and notices that go with every package (LICENSE, NOTICE, LICENSING, Apache-2.0,
                      MPL-2.0, the break generator's MIT notice), as text, and a page that lists them

  The site shows the version in web/RELEASED, the last one the owner has tested on his keyboard. Build the
  simulator (--sim) from that version's firmware: a newer version goes on the site only after his OK.
  versions.json       the catalog the installer reads (also inlined into install/)
  site.css, flow.css  the styles: site.css for the installer and the licenses, flow.css for the pages in the new
                      design (the home page and the guides)
  assets/             the pictures (web/assets), and with --media DIR the files in DIR, such as the demo film
                      (assets/loopy-flow-live.mp4, kept off main: the gh-pages branch keeps it)

  python3 tools/make_loopy_site.py OUT_DIR [--sim SIM_PAGE.html] [--firmware DIR [--source-commit REV]] [--media DIR]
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
  #go, #stockgo { background: linear-gradient(90deg, #ff6a3d, #ff3cc8); color: #fff; border: 0; border-radius: 10px;
    min-height: 44px; padding: 0 22px; font-weight: 700; }
  .workspace-nav, .lf-hide, #sampleprep, #samplesview, #projectsview, .flow-backup-links,
  details:has(> #bootscreen) { display: none !important; }
  /* the page keeps to the install steps (23 Dec 2026): no second USB note, no notes about the samples tools or the
     readback, no second Manual and What's new links (the header has them), and the stock section is the "back" line */
  [data-t="flowPrepare"], [data-t="flowBackupProof"], [data-t="flowResultHelp"], #stock,
  p.small:has(> a[data-t="manual"]) { display: none !important; }
  /* the install's own log shows once it has something in it; the Technical log is the changelog */
  .lf-installlog:has(> #log:empty) { display: none; }
  .lf-changes { margin: 14px 0 0; }
  .lf-legal { margin-top: 28px; }
  /* LOOP.Y Flow's packages come without the Bluetooth controller, for USB: no ctl.img box (package_info) */
  #ble { display: none !important; }
</style>
"""

LICENSES_PAGE = """<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Licenses · LOOP.Y Flow</title>
<link rel="icon" href="../../assets/tzr-flows-128.png">
<style>
:root{color-scheme:dark}
body{margin:0;background:#0b0b10;color:#f2f2f6;font:16px/1.6 Inter,system-ui,-apple-system,"Segoe UI",sans-serif}
main{max-width:720px;margin:0 auto;padding:28px 18px 48px}
h1{font-size:30px;line-height:1.2;margin:0 0 12px}
a{color:#3cc8ff}
li{margin:10px 0}
.small{color:#a6a6b8;font-size:14px}
</style>
</head>
<body>
<main>
<h1>The licenses that come with each package</h1>
<p>Every LOOP.Y Flow package (<b>.fwsc</b>) on this site comes with these licenses and notices.</p>
<ul>
<li><a href="LICENSE.txt">LICENSE.txt</a>: LOOP.Y Flow is free software under the GNU General Public License, version 3, with no warranty.</li>
<li><a href="NOTICE.txt">NOTICE.txt</a>: LOOP.Y Flow is a modified version of DnBOX 0.0.26.</li>
<li><a href="LICENSING.txt">LICENSING.txt</a>: where each part of the code comes from, its authors and its license.</li>
<li><a href="Apache-2.0.txt">Apache-2.0.txt</a>: three files in each package come from JieLi's AC79 SDK, under the Apache License 2.0. The packages carry no Bluetooth controller for now: their Bluetooth block is empty.</li>
<li><a href="MPL-2.0.txt">MPL-2.0.txt</a>: some parts of the code are under the Mozilla Public License 2.0, among them the Bluetooth MIDI host and the Bluetooth controller's interface. LICENSING.txt and each file's header say which.</li>
<li><a href="schwung-breakbeat-MIT.txt">schwung-breakbeat-MIT.txt</a>: the break generator's MIT notice. Its code is in the source; LOOP.Y Flow's packages leave it out.</li>
</ul>
<p>The complete source code of every version: <a href="https://github.com/tzrmes-max/TzR-Flows">github.com/tzrmes-max/TzR-Flows</a>. Each package's source commit is in <a href="../../versions.json">versions.json</a>.</p>
<p class="small">M-VAVE, SMK-37, Loopy Pro and APC40 are trademarks of their owners. LOOP.Y Flow isn't affiliated with them.</p>
<p><a href="../../">LOOP.Y Flow</a></p>
</main>
</body>
</html>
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



# The install's progress: the phase, the percentage and the time left, and what to do when nothing moves. It hears the
# installer through events (lf-install, lf-step, lf-say: installer() adds them) and changes nothing in it.
PROGRESS_STYLE = """<style>
  #bar { height: 12px; border: 0; border-radius: 99px; overflow: hidden; background: #272734; -webkit-appearance: none;
    appearance: none; }
  #bar::-webkit-progress-bar { background: #272734; border-radius: 99px; }
  #bar::-webkit-progress-value { background: linear-gradient(90deg, #ff6a3d, #ff3cc8 52%, #3cc8ff); border-radius: 99px;
    transition: width .25s; }
  #bar::-moz-progress-bar { background: linear-gradient(90deg, #ff6a3d, #ff3cc8 52%, #3cc8ff); border-radius: 99px; }
  .lf-prog { margin: 10px 0 2px; }
  .lf-prog-top { display: flex; justify-content: space-between; align-items: baseline; gap: 12px; }
  .lf-prog-top b { font-size: 17px; }
  #lf-pct { font-size: 30px; font-weight: 800; font-variant-numeric: tabular-nums; line-height: 1.1; }
  .lf-prog-sub { margin: 0; color: var(--dim); font-size: 14.5px; }
  .lf-prog.done b, .lf-prog.done #lf-pct { color: var(--ok); }
  .lf-prog.stopped b, .lf-prog.stopped #lf-pct { color: var(--err); }
  .lf-stuck { margin: 12px 0; padding: 12px 16px; border-radius: 12px; border: 1px solid var(--busy);
    background: #2a1f0e; }
  .lf-stuck.stopped { border-color: var(--err); background: #2b1015; }
  #lf-stuck-head { display: block; color: var(--busy); margin-bottom: 4px; }
  .lf-stuck.stopped #lf-stuck-head { color: var(--err); }
  .lf-stuck p { margin: 6px 0 0; }
  .lf-ifstuck { margin: 12px 0; }
  .lf-ifstuck ul { margin: 6px 0 0; padding-inline-start: 20px; }
  .lf-ifstuck li { margin: 6px 0; }
</style>
"""

# The installer as a wizard, in the site's look (24 Dec 2026): one step at a time, rings for the six steps, Next and
# Back. It only shows and hides the installer's own parts, follows the installer's own six-stage journey (the
# aria-current step that refreshJourney() sets) and its lf-install events, and changes nothing the install does:
# Connect, the version list, the model, the local file and Install are the installer's own controls.
WIZARD_HEAD = """<link rel="preconnect" href="https://fonts.googleapis.com">
<link rel="stylesheet" href="https://fonts.googleapis.com/css2?family=Barlow:wght@400;500;600&amp;family=Barlow+Semi+Condensed:wght@500;600;700&amp;display=swap">
<link rel="stylesheet" href="../flow.css">
<style>
  /* the page */
  body { background: #000; color: var(--ink); font: 18px/1.5 Barlow, system-ui, sans-serif; }
  main { max-width: 820px; margin: 0 auto; padding: 0 clamp(16px, 5vw, 32px) 64px; }
  a { color: var(--ink); }
  #lang, a.small[href="#workspace"], .site-header .site-nav a[data-t] { display: none !important; }
  .site-header { display: flex; align-items: center; gap: 18px; min-height: 68px; margin: 0 0 8px; border-bottom: 1px solid var(--rule); }
  .site-header .home.brand { font: 700 21px/1 'Barlow Semi Condensed', sans-serif; letter-spacing: .01em; color: var(--ink); text-decoration: none; }
  .site-header .home.brand b { background: none; -webkit-background-clip: border-box; background-clip: border-box; color: var(--ink); }
  .site-header .home.brand svg { width: 30px; height: 30px; }
  .site-header .lf-by { margin-inline-start: 0; }
  .site-header .site-nav { margin-inline-start: auto; display: flex; gap: 22px; }
  .wz-nav { display: flex; gap: 22px; font-size: 16px; font-weight: 500; }
  .wz-nav a { color: var(--dim); text-decoration: none; }
  .wz-nav a:hover { color: var(--ink); }
  h1, h2, h3 { font-family: 'Barlow Semi Condensed', Barlow, sans-serif; }
  .small, p.small { font-size: 15px; color: var(--mute); }
  /* the six rings */
  #installer-flow { display: grid; grid-template-columns: repeat(6, minmax(0, 1fr)); gap: 8px; list-style: none;
    margin: clamp(28px, 5vw, 48px) 0 0; padding: 0; counter-reset: none; }
  #installer-flow li { display: flex; flex-direction: column; align-items: center; gap: 10px; margin: 0; padding: 0;
    font: 600 15px/1.1 'Barlow Semi Condensed', sans-serif; letter-spacing: .02em; color: #6E6E7C; text-align: center;
    background: none; border: 0; }
  /* each step's ring, drawn in CSS: the installer writes the steps' names into them, so nothing can go inside */
  @property --wzp { syntax: '<percentage>'; inherits: false; initial-value: 0%; }
  #installer-flow li { position: relative; }
  #installer-flow li::before { content: "" !important; display: block; flex: none; width: 52px; height: 52px; border-radius: 50%;
    background: conic-gradient(var(--c) var(--wzp), var(--wzt, #26262F) 0);
    -webkit-mask: radial-gradient(closest-side, transparent calc(100% - 6px), #000 calc(100% - 5.5px) calc(100% - 1.5px), transparent calc(100% - 1px));
    mask: radial-gradient(closest-side, transparent calc(100% - 6px), #000 calc(100% - 5.5px) calc(100% - 1.5px), transparent calc(100% - 1px));
    transition: --wzp .7s cubic-bezier(.3, .6, .2, 1); }
  #installer-flow li::after { content: "" !important; position: absolute; top: 20.5px; left: calc(50% - 5.5px); width: 11px;
    height: 11px; border-radius: 50%; background: var(--c); opacity: 0; transition: opacity .4s .35s; }
  #installer-flow li.wz-cur { color: var(--ink); }
  #installer-flow li.wz-cur::before { --wzt: var(--ink); }
  #installer-flow li.wz-done { color: var(--dim); }
  #installer-flow li.wz-done::before { --wzp: 100%; }
  #installer-flow li.wz-done::after { opacity: 1; }
  /* a step: its number, its title, one line, then its panel */
  #wzhead { margin-top: clamp(40px, 6vw, 64px); animation: wz-enter .45s cubic-bezier(.2, .7, .2, 1); }
  #wzkick { margin: 0; font: 600 17px/1 'Barlow Semi Condensed', sans-serif; letter-spacing: .03em; color: var(--mute); }
  #wztitle { margin: 12px 0 0; font-weight: 700; font-size: clamp(42px, 6vw, 64px); line-height: .95; letter-spacing: -.01em; }
  #wzlead { margin: 16px 0 0; color: var(--dim); font-size: clamp(17px, 1.5vw, 20px); line-height: 1.55; max-width: 60ch; }
  @keyframes wz-enter { from { opacity: 0; transform: translateY(10px); } to { opacity: 1; transform: none; } }
  @media (prefers-reduced-motion: reduce) { #wzhead, .wz-panel, #connectbar, #pick, #wzdone .wz-emb .ring { animation: none !important; }
    #installer-flow li::before, #installer-flow li::after { transition: none; } }
  .wz-panel, #connectbar, #pick { margin-top: 32px; padding: clamp(20px, 3.5vw, 36px); border: 0; border-radius: 14px;
    background: var(--panel); box-shadow: inset 0 0 0 1px var(--rule); animation: wz-enter .45s cubic-bezier(.2, .7, .2, 1); }
  /* step 1 */
  .wz-ok { display: flex; align-items: center; gap: 22px; }
  .wz-ok .wz-mark { flex: none; width: 56px; height: 56px; border-radius: 50%; display: flex; align-items: center;
    justify-content: center; background: #7cf04a; }
  .wz-ok.no .wz-mark { background: #ff4f6d; }
  .wz-ok b { display: block; font: 600 25px/1.15 'Barlow Semi Condensed', sans-serif; }
  .wz-ok span { display: block; margin-top: 6px; color: var(--dim); font-size: 17px; }
  #browsernotice { margin: 16px 0 0; color: var(--dim); }
  /* step 2: the ticks */
  .wz-tick { display: flex; align-items: center; gap: 18px; width: 100%; min-height: 64px; padding: 14px 18px; border: 0;
    border-radius: 10px; background: none; color: #D2D2DC; font: 400 18px/1.4 Barlow, sans-serif; text-align: left;
    cursor: pointer; transition: background .2s; }
  .wz-tick:hover { background: #121219; }
  .wz-box { flex: none; width: 30px; height: 30px; border-radius: 8px; box-shadow: inset 0 0 0 2px var(--line); display: flex;
    align-items: center; justify-content: center; transition: background .25s, box-shadow .25s; }
  .wz-box path { fill: none; stroke: #000; stroke-width: 3; stroke-linecap: round; stroke-linejoin: round;
    stroke-dasharray: 24; stroke-dashoffset: 24; transition: stroke-dashoffset .35s .05s; }
  .wz-tick[aria-pressed="true"] { color: var(--ink); }
  .wz-tick[aria-pressed="true"] .wz-box { background: #7cf04a; box-shadow: none; }
  .wz-tick[aria-pressed="true"] .wz-box path { stroke-dashoffset: 0; }
  #installview > p[data-t="beta"] { margin: 18px 0 0; font-size: 15px; color: var(--mute); }
  /* step 3: one round Connect button */
  #connectbar { display: flex; flex-direction: column; align-items: center; gap: 18px; text-align: center; }
  #connectbar .led { display: none; }
  #connbtn { order: -1; width: 200px; height: 200px; padding: 0; border: 0; border-radius: 50%; background: #0E0E14;
    box-shadow: inset 0 0 0 4px #2E2E38; color: var(--ink); font: 700 26px/1.1 'Barlow Semi Condensed', sans-serif;
    letter-spacing: .02em; cursor: pointer; transition: box-shadow .4s; }
  #connbtn:not(:disabled):hover { box-shadow: inset 0 0 0 4px #8A8A98; }
  #connbtn:disabled { color: var(--dim); cursor: default; animation: wz-pulse 1.1s ease-in-out infinite; }
  body.wz-connected #connbtn { box-shadow: inset 0 0 0 4px #3cf0c8; color: #3cf0c8; }
  @keyframes wz-pulse { 50% { box-shadow: inset 0 0 0 4px #8A8A98; } }
  #connectbar .ctext b { display: block; font: 600 22px/1.2 'Barlow Semi Condensed', sans-serif; }
  #connectbar .ctext span { display: block; margin-top: 4px; color: var(--dim); font-size: 16px; }
  #wzconnhint { margin: 14px 0 0; text-align: center; font-size: 16px; color: var(--mute); }
  /* step 4: the firmware, as cards */
  #pick h2, #pick h3 { font-weight: 600; }
  #pick h2[data-t="choosefirmware"] { display: none; }
  #wzcards { display: flex; flex-direction: column; gap: 12px; }
  .wz-card { display: flex; gap: 18px; width: 100%; padding: 20px 22px; border: 0; border-radius: 12px; background: #0E0E14;
    box-shadow: inset 0 0 0 1px #2A2A33; color: var(--ink); text-align: left; cursor: pointer; font: inherit;
    transition: box-shadow .2s, background .2s; }
  .wz-card:hover { box-shadow: inset 0 0 0 1px #6E6E7C; }
  .wz-card[aria-checked="true"] { background: #13131B; box-shadow: inset 0 0 0 2px var(--ink); }
  .wz-card b { display: block; font: 600 24px/1.15 'Barlow Semi Condensed', sans-serif; }
  .wz-card small { display: block; margin-top: 4px; color: var(--dim); font-size: 17px; }
  .wz-dot { flex: none; width: 22px; height: 22px; margin-top: 3px; border-radius: 50%; box-shadow: inset 0 0 0 2px #4A4A56;
    display: flex; align-items: center; justify-content: center; }
  .wz-dot i { width: 10px; height: 10px; border-radius: 50%; background: var(--ink); transform: scale(0); transition: transform .2s; }
  .wz-card[aria-checked="true"] .wz-dot { box-shadow: inset 0 0 0 2px var(--ink); }
  .wz-card[aria-checked="true"] .wz-dot i { transform: scale(1); }
  #versionrow { position: absolute !important; width: 1px; height: 1px; overflow: hidden; clip: rect(0 0 0 0); }
  #pick select, #pick input[type=file] { font: inherit; color: var(--ink); }
  #pick input[type=file]::file-selector-button { margin-right: 14px; min-height: 44px; padding: 0 18px; border: 0;
    border-radius: 6px; background: #1A1A22; box-shadow: inset 0 0 0 1px var(--line); color: var(--ink);
    font: 600 17px/1 'Barlow Semi Condensed', sans-serif; cursor: pointer; }
  #stockdrop { border-radius: 12px; border: 1px dashed var(--line); background: #0E0E14; }
  #nightly, #pkgmeta, #dropmeta { color: var(--mute); }
  #download { display: inline-block; margin-top: 8px; color: var(--dim); }
  /* step 5: the ring */
  #wzinstall { text-align: center; }
  #wzline { margin: 0 0 26px; font: 600 20px/1.3 'Barlow Semi Condensed', sans-serif; letter-spacing: .02em; color: var(--dim); }
  #wzline:has(+ #wzfile:not(:empty)) { margin-bottom: 6px; }
  #wzfile { margin: 0 0 26px; font: 500 16px/1.35 Barlow, sans-serif; color: var(--ink); overflow-wrap: anywhere; }
  #wzfile:empty { display: none; }
  #connbtn .wz-found { display: block; font: 600 14px/1.2 Barlow, sans-serif; letter-spacing: .12em; color: var(--dim); }
  #connbtn .wz-model { display: block; margin: 6px 0; font: 700 42px/1 'Barlow Semi Condensed', sans-serif; letter-spacing: .04em; }
  .wz-big { position: relative; width: 220px; height: 220px; margin: 0 auto; }
  .wz-big svg { display: block; width: 220px; height: 220px; }
  .wz-bt { fill: none; stroke: #1E1E27; stroke-width: 8; }
  .wz-bf { fill: none; stroke: url(#wzgrad); stroke-width: 8; stroke-linecap: round; stroke-dasharray: 427.26;
    stroke-dashoffset: 427.26; transition: stroke-dashoffset .25s linear; }
  .wz-big.done .wz-bf { stroke: #7cf04a; }
  .wz-pct { position: absolute; inset: 0; display: flex; align-items: center; justify-content: center;
    font: 700 52px/1 'Barlow Semi Condensed', sans-serif; font-variant-numeric: tabular-nums; }
  #bar { position: absolute !important; width: 1px; height: 1px; overflow: hidden; clip: rect(0 0 0 0); }
  #lf-prog { text-align: center; } #lf-pct { display: none; } .lf-prog-top { justify-content: center; }
  #status { color: var(--dim); text-align: center; }
  p:has(> #go) { text-align: center; }
  #go, #stockgo, .wz-btn { display: inline-flex; align-items: center; justify-content: center; min-height: 50px; min-width: 200px;
    padding: 0 24px; border: 0; border-radius: 6px; background: var(--ink); color: #000;
    font: 600 18px/1 'Barlow Semi Condensed', sans-serif; letter-spacing: .02em; cursor: pointer; }
  #go:disabled, #stockgo:disabled { background: #121217; color: #6E6E7C; box-shadow: inset 0 0 0 1px #2A2A33; cursor: not-allowed; }
  .wz-btn.dim { min-width: 0; background: #121217; color: var(--ink); box-shadow: inset 0 0 0 1px var(--line); }
  .wz-btn:disabled { background: #121217; color: #6E6E7C; box-shadow: inset 0 0 0 1px #2A2A33; cursor: not-allowed; }
  #flow-result:empty, p[data-t="flowResultHelp"] { display: none; }
  /* step 6 */
  #wzdone .wz-emb { display: block; width: 150px; margin: 0 0 8px; }
  #wzdone .wz-emb .ring { fill: none; stroke-width: 7; stroke: var(--c); stroke-dasharray: 138.23;
    animation: wz-draw .9s cubic-bezier(.3, .6, .2, 1) both; }
  @keyframes wz-draw { from { stroke-dashoffset: 138.23; } to { stroke-dashoffset: 0; } }
  .wz-row { display: grid; grid-template-columns: 120px minmax(0, 1fr); gap: 16px; padding: 16px 0; border-top: 1px solid var(--rule); }
  .wz-row:first-child { border-top: 0; }
  .wz-row b { font: 600 22px/1.3 'Barlow Semi Condensed', sans-serif; }
  .wz-row span { color: var(--dim); }
  #wznav { display: flex; align-items: center; gap: 12px; margin-top: 28px; }
  #wznav .wz-gap { flex: 1; }
  #wzstuck { margin: 48px 0 0; padding-top: 24px; border-top: 1px solid var(--rule); font-size: 16px; color: var(--mute); }
  .lf-legal { font-size: 14px; color: var(--mute); }
  /* Dec 30 2026 (the owner: people couldn't find the file for M-Flasher): the files at the top of the installer */
  #dl { margin-top: clamp(24px, 3vw, 32px); padding: 18px 20px; border-radius: 12px; background: #0B0B10; box-shadow: inset 0 0 0 1px #1C1C24;
    display: flex; flex-wrap: wrap; align-items: center; gap: 14px 24px; }
  #dl .dl-head { flex: 1 1 260px; min-width: 0; color: var(--dim); font-size: 16px; line-height: 1.45; }
  #dl .dl-head b { display: block; color: var(--ink); font: 600 22px/1.15 'Barlow Semi Condensed', sans-serif; }
  #dl .dl-btns { display: flex; flex-wrap: wrap; gap: 10px; }
  #dl .dl-btn { display: inline-flex; align-items: center; gap: 10px; min-height: 52px; padding: 8px 14px 8px 16px; border-radius: 8px;
    background: var(--ink); color: #000; text-decoration: none; }
  #dl .dl-btn:hover { color: #000; box-shadow: 0 0 24px rgba(244, 244, 247, .35); }
  #dl .dl-btn b { display: block; font: 600 18px/1.1 'Barlow Semi Condensed', sans-serif; }
  #dl .dl-btn small { display: block; font-size: 13px; color: #3A3A45; }
  #dl .dl-btn.alpha { background: #121217; color: var(--ink); box-shadow: inset 0 0 0 1px #3A3A45; }
  #dl .dl-btn.alpha:hover { background: #1A1A21; box-shadow: inset 0 0 0 1px #8A8A98; }
  #dl .dl-btn.alpha small { color: var(--dim); }
  body[data-wz="5"] #dl { display: none !important; }
  @media (max-width: 560px) { #dl .dl-btns, #dl .dl-btn { width: 100%; } #dl .dl-btn { justify-content: space-between; } }
  /* what each step shows */
  #installview > h1, #installview > p[data-t="intro"], #installview > p[data-t="direct"], #flowready, #recovery { display: none !important; }
  #browsernotice { display: none !important; }
  body:not([data-wz="0"]) #wzbrowser { display: none !important; }
  body:not([data-wz="1"]) #wzready, body:not([data-wz="1"]) #installview > p[data-t="beta"] { display: none !important; }
  body:not([data-wz="2"]) #connectbar, body:not([data-wz="2"]) #wzconnhint { display: none !important; }
  body:not([data-wz="3"]):not([data-wz="4"]) #pick { display: none !important; }
  body[data-wz="3"] #pick > :is(#wzinstall, p:has(> #go), #lf-prog, #lf-stuck, #status, #flow-result, .lf-ifstuck,
    .lf-installlog, .lf-changes, #backupverify) { display: none !important; }
  body[data-wz="3"]:not(.wz-file) #pick > :is(h3[data-t="publishedfirmware"], #nightly) { display: none !important; }
  body[data-wz="3"]:not(.wz-file) #pick > :is(h3[data-t="localfirmware"], #stockdrop, #dropmeta, #localstatus,
    p:has(#stockconfirm), p:has(> #stockgo)) { display: none !important; }
  body[data-wz="3"].wz-file #pick > :is(h3[data-t="publishedfirmware"], #noversion, #nightly, #pkgmeta, #download,
    #modeldetails) { display: none !important; }
  body[data-wz="4"] #pick > :is(#wzcards, h3[data-t="localfirmware"], #stockdrop, #dropmeta, #localstatus,
    p:has(#stockconfirm), p:has(> #stockgo), h3[data-t="publishedfirmware"], #noversion, #nightly, #pkgmeta, #download,
    #modeldetails, #ble) { display: none !important; }
  body:not([data-wz="5"]) #wzdone { display: none !important; }
  body[data-wz="5"] #wznav, body[data-wz="5"] #wzhead { display: none !important; }
  @media (max-width: 560px) { #installer-flow li { font-size: 0; } #installer-flow li::before { width: 44px; height: 44px; }
    #installer-flow li::after { top: 16.5px; }
    .wz-row { grid-template-columns: minmax(0, 1fr); gap: 4px; } #connbtn { width: 170px; height: 170px; }
    .site-header .lf-by { display: none; } }
</style>
"""
WZ_TICK = ('<button type="button" class="wz-tick" aria-pressed="false"><span class="wz-box"><svg viewBox="0 0 24 24" '
           'width="20" height="20" aria-hidden="true"><path d="M5 12.5l4.5 4.5L19 7.5"></path></svg></span><span>{}</span>'
           '</button>')
WIZARD_TOP = """  <div id="wzhead" aria-live="polite"><p id="wzkick"></p><h1 id="wztitle"></h1><p id="wzlead"></p></div>
  <div class="wz-panel" id="wzbrowser"><div class="wz-ok" id="wzbrowserok"><span class="wz-mark" aria-hidden="true"><svg viewBox="0 0 24 24" width="28" height="28"><path id="wzbrowserpath" d="M5 12.5l4.5 4.5L19 7.5" fill="none" stroke="#000" stroke-width="3" stroke-linecap="round" stroke-linejoin="round"></path></svg></span><div><b id="wzbrowserhead"></b><span id="wzbrowsertext"></span></div></div></div>
  <div class="wz-panel" id="wzready" style="display: flex; flex-direction: column; gap: 6px; padding-top: 14px; padding-bottom: 14px">
    """ + "\n    ".join(WZ_TICK.format(t) for t in (
        "The keyboard is plugged straight into the computer, without a hub.",
        "Loopy Pro and any other app that uses MIDI are closed.",
        "First install? The projects and samples you want to keep are backed up.")) + """
  </div>
"""
WIZARD_CONNHINT = ('  <p id="wzconnhint">Not found? Try another USB data cable, or another USB port. Or '
                   '<a href="#dl">download the file</a> and <a href="../flasher/">install with M-Flasher</a>.</p>\n')
WIZARD_CARDS = '    <div id="wzcards" role="radiogroup" aria-label="Firmware"></div>\n'
WIZARD_INSTALL = """    <div id="wzinstall"><p id="wzline"></p><p id="wzfile"></p>
      <div class="wz-big" id="wzbig"><svg viewBox="0 0 160 160" aria-hidden="true"><defs><linearGradient id="wzgrad" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#ff6a3d"/><stop offset=".52" stop-color="#ff3cc8"/><stop offset="1" stop-color="#3cc8ff"/></linearGradient></defs><circle class="wz-bt" cx="80" cy="80" r="68"></circle><circle class="wz-bf" id="wzbf" cx="80" cy="80" r="68" transform="rotate(-90 80 80)"></circle></svg><span class="wz-pct" id="wzpct">0%</span></div>
    </div>
"""
WIZARD_END = """  <div class="wz-panel" id="wzdone" style="background: none; box-shadow: none; padding-left: 0; padding-right: 0">
    <svg class="wz-emb" viewBox="0 0 120 120" role="img" aria-label="The LOOP.Y Flow emblem: eight loop rings">""" + "".join(
        f'<circle class="ring c{k}" cx="{60 + 21 * c:.2f}" cy="{60 + 21 * s:.2f}" r="22" transform="rotate(-90 {60 + 21 * c:.2f} {60 + 21 * s:.2f})"'
        f' style="animation-delay: {k * .12:.2f}s"></circle>'
        for k, (c, s) in enumerate(((0, -1), (0.707, -0.707), (1, 0), (0.707, 0.707), (0, 1), (-0.707, 0.707), (-1, 0),
                                    (-0.707, -0.707)))) + """<circle cx="60" cy="60" r="5.5" fill="#fff"></circle></svg>
    <p style="margin: 0; font: 600 17px/1 'Barlow Semi Condensed', sans-serif; letter-spacing: .03em; color: var(--mute)">Step 6 of 6</p>
    <h1 style="margin: 12px 0 0; font-weight: 700; font-size: clamp(42px, 6vw, 64px); line-height: .95">LOOP.Y Flow is on your keyboard</h1>
    <p style="margin: 16px 0 0; color: var(--dim); font-size: 20px">It restarts straight into Loopy mode. Now set up Loopy Pro once.</p>
    <div class="panel" style="margin-top: 32px; padding-top: 8px; padding-bottom: 8px">
      <div class="wz-row"><b>Clips</b><span>Add an APC40 mkII controller on LOOP.Y Control.</span></div>
      <div class="wz-row"><b>Clock</b><span>Synchronization, MIDI Clock Destinations: LOOP.Y Drums.</span></div>
      <div class="wz-row"><b>Drums</b><span>Your drum app's MIDI source: LOOP.Y Drums, channel 10.</span></div>
      <div class="wz-row"><b>Keys</b><span>Your instrument's MIDI source: LOOP.Y Control, Channel Filter 11.</span></div>
    </div>
    <p style="margin: 32px 0 0; display: flex; flex-wrap: wrap; gap: 12px"><a class="wz-btn" href="../" style="text-decoration: none">Back to the home page</a><a class="wz-btn dim" href="../try/" style="text-decoration: none">Try the simulator</a></p>
  </div>
  <div id="wznav"><button type="button" class="wz-btn dim" id="wzback" hidden>Back</button><span class="wz-gap"></span><button type="button" class="wz-btn" id="wznext">Next</button></div>
  <p id="wzstuck">Stuck? Hold OCT− and OCT+ together for 5 seconds: the keyboard goes into update mode. Then try again, or <a href="#dl">download the file</a> and <a href="../flasher/">install with M-Flasher</a>.</p>
"""
WIZARD_JS = r"""<script>
// LOOP.Y Flow: the installer, one step at a time (tools/make_loopy_site.py). It shows and hides the installer's own
// parts; what each step shows follows the installer's own journey (aria-current) and events. It starts nothing.
(() => {
  const $ = (id) => document.getElementById(id);
  const steps = [...document.querySelectorAll("#installer-flow > li")];
  const TEXT = [
    ["Your browser", "LOOP.Y Flow installs from this page, over the keyboard's USB cable."],
    ["Get ready", "Three things before you connect. Tick them as you go."],
    ["Connect the keyboard", "Press Connect, then let the browser use your MIDI devices."],
    ["Choose the firmware", ""],
    ["Back up and install", "The installer keeps what it can't carry over, then writes LOOP.Y Flow. Keep the cable in until it says Done."],
    ["Done", ""],
  ];
  steps.forEach((li, i) => li.classList.add("c" + i));
  const capable = typeof navigator.requestMIDIAccess === "function" && globalThis.isSecureContext !== false;
  let S = capable ? 1 : 0, writing = false, fileMode = false, shown = -1;
  const stage = () => Math.max(0, steps.findIndex((li) => li.getAttribute("aria-current") === "step"));
  const model = () => (($("version").value || "").match(/SMK-37 (Elite|Pro)/) || [])[1] || "";
  function cards() {
    const box = $("wzcards"), sel = $("version"), m = model();
    box.innerHTML = "";
    const add = (title, small, on, pick) => {
      const b = document.createElement("button");
      b.type = "button"; b.className = "wz-card"; b.setAttribute("role", "radio"); b.setAttribute("aria-checked", on);
      b.innerHTML = '<span class="wz-dot"><i></i></span><span><b></b><small></small></span>';
      b.querySelector("b").textContent = title; b.querySelector("small").textContent = small;
      b.addEventListener("click", pick);
      box.append(b);
    };
    for (const o of sel.options) {
      if (m && !o.value.includes("SMK-37 " + m)) continue;
      const v = (o.value.match(/^\S+/) || [""])[0], alpha = / ALPHA /.test(o.value);
      const testing = !alpha && / — in testing/.test(o.textContent);   // (29.12.2026: newer than the site's version)
      add(alpha ? "ALPHA · SCRNCAST" : testing ? "TEST · MIDI only" : "STABLE · MIDI only",
          alpha ? "LOOP.Y Flow " + v + ", the screen version, for testing: the keyboard's screen, live on your iPad."
                : testing ? "LOOP.Y Flow " + v + ", the next version, in testing. Not sure? Take STABLE."
                : "LOOP.Y Flow " + v + ", the official version. The one to play with.",
          !fileMode && o.value === sel.value,
          () => { fileMode = false; if (sel.value !== o.value) { sel.value = o.value; sel.dispatchEvent(new Event("change")); } render(); });
    }
    add("A file from your computer", "A LOOP.Y Flow package you built or downloaded, ending in .fwsc.", fileMode,
        () => { fileMode = true; render(); });
  }
  function render() {
    const st = stage();
    document.body.dataset.wz = S;
    document.body.classList.toggle("wz-file", fileMode);
    document.body.classList.toggle("wz-connected", st >= 3);
    steps.forEach((li, i) => { li.classList.toggle("wz-done", i < S || (S === 5 && i === 5)); li.classList.toggle("wz-cur", i === S); });
    if (S !== shown) {                                  // a new step: its title, and the enter animation again
      shown = S;
      $("wzkick").textContent = "Step " + (S + 1) + " of 6";
      $("wztitle").textContent = TEXT[S][0];
      const head = $("wzhead"); head.style.animation = "none"; void head.offsetWidth; head.style.animation = "";
    }
    let lead = TEXT[S][1];
    if (S === 3) lead = (model() ? "For your SMK-37 " + model() + ". " : "") + "Not sure? Take STABLE.";
    $("wzlead").textContent = lead;
    if (S === 0) {
      $("wzbrowserok").classList.toggle("no", !capable);
      $("wzbrowserpath").setAttribute("d", capable ? "M5 12.5l4.5 4.5L19 7.5" : "M7 7l10 10M17 7L7 17");
      $("wzbrowserhead").textContent = capable ? "This browser can reach USB MIDI" : "This browser can't reach USB MIDI";
      $("wzbrowsertext").textContent = capable
        ? "Chrome or Edge on Windows, Mac, Linux or ChromeOS, or Chrome on Android."
        : "Open this page in Chrome or Edge on a computer, or in Chrome on Android. Safari on iPad and iPhone can't reach USB MIDI.";
    }
    if (S === 3) cards();
    if (S === 2 && st >= 3) {                           // LOOP.Y Flow (29.12.2026, the owner's request): the circle
      const id = typeof lastId !== "undefined" && lastId ? String(lastId.text || lastId.model || "") : "";   // names the
      const kind = /Elite/i.test(id) ? "ELITE" : /^SMK-37/i.test(id) ? "PRO" : (model() || "").toUpperCase();   // keyboard
      if (kind) {
        $("connbtn").innerHTML = '<span class="wz-found">SMK-37</span><span class="wz-model">' + kind +
          '</span><span class="wz-found">FOUND</span>';
        $("conn").textContent = "SMK-37 " + kind.charAt(0) + kind.slice(1).toLowerCase() + " connected";
      }
    }
    if (S === 4) {                                      // (29.12.2026, the owner's request): what goes in, and its file,
      const v = $("version").value || "", ver = (v.match(/^\S+/) || [""])[0];   // all through the install
      const pkg = ($("download") && $("download").getAttribute("download")) || "";   // (the installer names it there)
      const own = $("stockfile") && $("stockfile").files && $("stockfile").files[0];
      $("wzline").textContent = (fileMode ? "Your file" : "LOOP.Y Flow " + ver + (/ ALPHA /.test(v) ? " · ALPHA SCRNCAST" : / — in testing/.test((($("version").selectedOptions || [])[0] || {}).textContent || "") ? " · TEST" : " · STABLE"))
        + " → SMK-37" + (model() ? " " + model() : "");
      $("wzfile").textContent = fileMode ? (own ? own.name : "") : pkg;
    }
    const next = $("wznext"), back = $("wzback");
    next.hidden = S >= 4 || (S === 3 && fileMode);
    next.disabled = (S === 0 && !capable) || (S === 2 && st < 3) || (S === 3 && st < 4);
    back.hidden = S === 0 || writing;
  }
  $("wznext").addEventListener("click", () => { if (!$("wznext").disabled) { S = Math.min(4, S + 1); render(); scrollTo({ top: 0, behavior: "smooth" }); } });
  $("wzback").addEventListener("click", () => { if (!writing && S > 0) { S = S === 5 ? 1 : S - 1; render(); } });
  document.querySelectorAll(".wz-tick").forEach((b) => b.addEventListener("click", () =>
    b.setAttribute("aria-pressed", b.getAttribute("aria-pressed") === "true" ? "false" : "true")));
  let wasConnected = false;
  function journey() {                                // the installer moved: follow it where it leads
    const st = stage();
    if (writing) S = 4;
    else if (st === 5) S = 5;
    else if (st === 0 && !capable) S = 0;
    else if (st >= 3 && !wasConnected && S === 2) setTimeout(() => { if (S === 2 && stage() >= 3) { S = 3; render(); } }, 1800);   // (time to read the model)
    else if (st < 3 && S >= 3 && S < 5) S = 2;        // the keyboard went away: connect it again
    wasConnected = st >= 3;
    render();
  }
  new MutationObserver(journey).observe($("installer-flow"), { subtree: true, attributes: true, attributeFilter: ["aria-current"] });
  $("version").addEventListener("change", () => setTimeout(render, 0));
  addEventListener("lf-install", (e) => {
    const d = e.detail || {};
    writing = !!d.on;
    if (writing) S = 4;
    else if (d.outcome === "complete") { S = 5; $("wzbig").classList.add("done"); }
    render();
  });
  const bf = $("wzbf"), pct = $("wzpct"), bar = $("bar");
  setInterval(() => {                                 // the ring follows the installer's own progress bar
    const v = Math.max(0, Math.min(100, +bar.value || 0));
    bf.style.strokeDashoffset = String(427.26 * (1 - v / 100));
    pct.textContent = Math.round(v) + "%";
  }, 150);
  journey();
})();
</script>
"""

HELP_ALWAYS = ('Still stuck? Hold <b>OCT−</b> and <b>OCT+</b> together for 5 seconds: the keyboard goes into update '
               'mode. Then press Install again, or <a href="../flasher/">install with M-Flasher</a>.')
PROGRESS_HTML = """    <div class="lf-prog" id="lf-prog" hidden>
      <div class="lf-prog-top"><b id="lf-phase"></b><span id="lf-pct"></span></div>
      <p class="lf-prog-sub" id="lf-sub"></p>
    </div>
    <div class="lf-stuck" id="lf-stuck" role="alert" hidden><b id="lf-stuck-head"></b><span id="lf-stuck-text"></span>
      <p class="small">""" + HELP_ALWAYS + """</p></div>
"""
IFSTUCK_HTML = """    <details class="lf-ifstuck"><summary>If the install stops or gets stuck</summary><ul>
      <li><b>While it checks the keyboard</b>, nothing is written yet. Unplug the USB cable, plug it back in, and press
        Install again.</li>
      <li><b>While it writes</b>, the keyboard stays in update mode until a whole firmware is in. Unplug the cable,
        plug it back in, and press Install again: the write starts over.</li>
      <li><b>If the browser closed or crashed</b>, open this page again, connect, and press Install. It finishes the
        install.</li>
      <li><b>If the keyboard doesn't start</b>, hold OCT− and OCT+ together for 5 seconds to reach update mode, then
        install again.</li>
      <li><b>Rather use an app?</b> <a href="../flasher/">Install with M-Flasher</a>, on Windows, macOS or Linux.</li>
    </ul></details>
"""

PROGRESS_JS = r"""<script>
// LOOP.Y Flow: the install's progress, and what to do when nothing moves (tools/make_loopy_site.py)
(() => {
  const $ = (id) => document.getElementById(id);
  const box = $("lf-prog"), bar = $("bar"), stuck = $("lf-stuck");
  const PHASE = {
    ready: ["Getting ready", "Keep the USB cable in until it says Done."],
    start: ["Starting", "Keep the USB cable in until it says Done."],
    verify: ["Checking the keyboard", "Nothing is written yet."],
    loader: ["Restarting in update mode", "The keyboard restarts: its screen may go dark for a moment."],
    write: ["Writing the firmware", "Keep the USB cable in."],
    reboot: ["Restarting with the new firmware", "Almost there."],
    slots: ["Saving and restoring samples", "Keep the USB cable in."],
  };
  // how long each phase may go without news before the help shows (seconds), and what to do then
  const QUIET = { ready: 45, start: 15, verify: 8, loader: 25, write: 8, reboot: 25, slots: 12 };
  const AGAIN = "Unplug the USB cable, plug it back in, and press Install again.";
  const again = "unplug the USB cable, plug it back in, and press Install again.";
  const HELP = {
    ready: "If the browser asked for MIDI access, allow it. Nothing is written yet. " + AGAIN,
    start: "Nothing is written yet. " + AGAIN,
    verify: "Nothing is written yet. " + AGAIN,
    loader: "The keyboard is switching to update mode, and the installer waits for it up to half a minute. If it " +
      "doesn't come, " + again + " The install goes on from there.",
    write: "Keep the cable in for now: the installer waits up to 3 minutes. If nothing moves for a minute, " + again +
      " The keyboard stays in update mode, and the write starts over.",
    reboot: "The firmware is written. If the keyboard doesn't come back within a minute, switch it off and on again.",
    slots: "Keep the cable in for now. If nothing moves for a minute, " + again,
  };
  const STOPPED = {
    ready: "Nothing was written. " + AGAIN, start: "Nothing was written. " + AGAIN,
    verify: "Nothing was written. " + AGAIN,
    loader: AGAIN + " If the keyboard is in update mode, the install goes on from there.",
    write: "The keyboard stays in update mode until a whole firmware is in. " + AGAIN + " The write starts over.",
    reboot: "The firmware is written. Switch the keyboard off and on, then connect again.",
    slots: AGAIN,
  };
  let on = false, phase = "ready", since = 0, news = 0, waitUser = false, samples = [];
  const secs = (ms) => Math.max(0, Math.round(ms / 1000));
  function show(kind) {
    box.hidden = false;
    box.className = "lf-prog" + (kind ? " " + kind : "");
  }
  function help(head, text, stopped) {
    stuck.hidden = false;
    stuck.className = "lf-stuck" + (stopped ? " stopped" : "");
    $("lf-stuck-head").textContent = head;
    $("lf-stuck-text").textContent = text;
  }
  function left() {                                // the time left, from the last 4 seconds of the write
    const now = Date.now(), v = +bar.value;
    samples.push([now, v]);
    while (samples.length > 2 && now - samples[0][0] > 4000) samples.shift();
    const [t0, v0] = samples[0];
    if (now - t0 < 1500 || v <= v0) return "";
    const s = (100 - v) / ((v - v0) / ((now - t0) / 1000));
    return s < 5 ? "a few seconds left" : "about " + (s < 20 ? Math.round(s) : Math.round(s / 5) * 5) + " s left";
  }
  function tick() {
    if (!on) return;
    const now = Date.now(), pct = Math.round(+bar.value || 0), p = PHASE[phase] || PHASE.ready;
    $("lf-phase").textContent = p[0];
    $("lf-pct").textContent = pct + "%";
    let sub = p[1];
    if (phase === "write") { const l = left(); if (l) sub = l + " · " + sub; }
    if (phase === "loader" || phase === "reboot") sub = secs(now - since) + " s · " + sub;
    $("lf-sub").textContent = sub;
    const quiet = now - news;
    if (!waitUser && quiet > (QUIET[phase] || 15) * 1000) {
      help(phase === "loader" || phase === "reboot" ? "The keyboard hasn't come back yet (" + secs(now - since) + " s)"
        : "No answer from the keyboard for " + secs(quiet) + " s", HELP[phase] || HELP.start);
    } else stuck.hidden = true;
  }
  addEventListener("lf-install", (e) => {
    const d = e.detail || {};
    if (d.on) {
      on = true; phase = "ready"; since = news = Date.now(); waitUser = false; samples = [];
      show(""); stuck.hidden = true; tick();
      return;
    }
    on = false;
    if (d.outcome === "complete") {
      show("done");
      $("lf-phase").textContent = "Done"; $("lf-pct").textContent = "100%";
      $("lf-sub").textContent = "LOOP.Y Flow is installed. You can unplug the keyboard.";
      stuck.hidden = true;
    } else {
      show("stopped");
      $("lf-phase").textContent = "Stopped"; $("lf-pct").textContent = Math.round(+bar.value || 0) + "%";
      $("lf-sub").textContent = "The installer's message, below, says why.";
      help("What to do now", STOPPED[phase] || STOPPED.start, true);
    }
  });
  addEventListener("lf-step", (e) => {
    const k = (e.detail || {}).k;
    if (!on || !PHASE[k] && k !== "done") return;
    if (k !== phase && k !== "done") { phase = k; since = Date.now(); samples = []; }
    news = Date.now(); waitUser = false;
    tick();
  });
  addEventListener("lf-say", (e) => {             // a question to the user, or news: no stuck help meanwhile
    const k = (e.detail || {}).k;
    if (!on || PHASE[k] || k === "done") return;
    news = Date.now();
    waitUser = /backup|slotsave|confirm|choose/i.test(k);
  });
  setInterval(tick, 250);
})();
</script>
"""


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
    "back": "To go back to the M-VAVE firmware, download its .fwsc file from m-vave.com/download, then choose it under "
            "Local firmware file, above. Another firmware goes the same way.",
    "techlog": "Install log",
    "noversion": "No packages are published on this site yet. Choose the LOOP.Y Flow .fwsc file under Local firmware "
                 "file, above.",
    "stock2": "Choose the .fwsc file under Local firmware file, above (or drop it there).",
}


def rep(page, old, new, count=1):
    if page.count(old) != count:
        raise SystemExit(f"x0x_installer.html: expected {count} of {old[:70]!r}, found {page.count(old)}")
    return page.replace(old, new)


PKG = re.compile(r"LOOP\.Y-Flow-(\d+\.\d+\.\d+[A-Z]?)-SMK37-(Elite|Pro)-(midi-only|screen|SCRNCAST)\.fwsc")
# 1.0.17B: a second take of one package (the screen version), after 1.0.17
def vkey(v):
    m = re.fullmatch(r"(\d+)\.(\d+)\.(\d+)([A-Z]?)", v)
    return tuple(int(x) for x in m.groups()[:3]) + (ord(m.group(4)) - 64 if m.group(4) else 0,)

# One entry for each package, named for its keyboard: the MIDI-only package is the official version (STABLE), the
# screen version is experimental (ALPHA)
NAMES = {"midi-only": ("{v} STABLE · SMK-37 {m}", "the official version, MIDI only"),
         "screen": ("{v} ALPHA · SMK-37 {m} · screen", "experimental: the screen version, for testing only"),
         # 1.0.17B: the screen version is called SCRNCAST
         "SCRNCAST": ("{v} ALPHA · SMK-37 {m} · SCRNCAST", "experimental: SCRNCAST, the screen version, for testing only")}


def package_info(path):
    """A package's identity from its bytes (tools/add_ctl.py): the installer checks the same at install time."""
    sys.path.insert(0, str(SRC / "tools"))
    import add_ctl  # noqa: E402
    raw = path.read_bytes()
    product, logical = add_ctl.logical_of(raw)
    # The site's packages carry no Bluetooth controller: an empty Bluetooth block (tools/add_ctl.py --remove), so
    # the keyboard works over USB, and the controller built from JieLi's SDK isn't distributed. The catalog's
    # controller_sha256 is then the SHA-256 of nothing, which no ctl.img matches.
    if add_ctl.controller_of(logical) is not None:
        raise SystemExit(f"{path.name}: it carries the Bluetooth controller. Publish it without: "
                         "tools/add_ctl.py PACKAGE --remove -o NEW")
    return {"product": product, "size": len(raw), "sha256": hashlib.sha256(raw).hexdigest(),
            "controller_sha256": hashlib.sha256(b"").hexdigest()}


def published(fw_dir, out, info=package_info, source="HEAD"):
    """source: the commit the packages were built from, or a dict of version -> commit ("*": the others)"""
    """The catalog's versions and the installer's approval records for the packages in fw_dir, copied to firmware/"""
    rev = lambda spec: subprocess.run(["git", "-C", str(SRC), "rev-parse", spec], capture_output=True, text=True,
                                      check=True).stdout.strip()
    sources = source if isinstance(source, dict) else {"*": source}
    built = lambda ver: (lambda s: (rev(s), rev(f"{s}:firmware")))(sources.get(ver, sources.get("*", "HEAD")))
    versions, approvals = {}, {}
    order = lambda f: (lambda m: (tuple(-x for x in vkey(m.group(1))), m.group(3) != "midi-only",
                                  m.group(2) == "Pro"))(PKG.fullmatch(f.name) or PKG.fullmatch("LOOP.Y-Flow-0.0.0-SMK37-Pro-screen.fwsc"))
    for f in sorted(fw_dir.glob("*.fwsc"), key=order):    # newest first; Elite, then Pro; STABLE, then ALPHA
        m = PKG.fullmatch(f.name)
        if not m:
            raise SystemExit(f"{f.name}: not a LOOP.Y Flow package name")
        ver, model, variant = m.group(1), m.group(2).lower(), m.group(3)
        commit, tree = built(ver)                           # the source this package was built from
        name, label = NAMES[variant]
        key = name.format(v=ver, m=m.group(2))
        if variant == "midi-only" and vkey(ver) > vkey(released()):
            label = "in testing: the next version, MIDI only"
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


def progress_hooks(page):
    """The installer tells the progress panel (PROGRESS_JS) when an install starts and ends, each step and each
    message, with events. Each one stands alone and never throws, so the install goes on as before, whatever the
    panel does (and DnBOX's tests, which run single functions of the page, still run them)."""
    ev = lambda n, d: f'try {{ window.dispatchEvent(new CustomEvent("lf-{n}", {{ detail: {d} }})); }} catch (e) {{}}'
    page = rep(page, '  $("bar").value = 0; // A retry must not inherit a previous installation\'s 100%.\n',
               '  $("bar").value = 0; // A retry must not inherit a previous installation\'s 100%.\n'
               '  ' + ev("install", "{ on: true }") + '\n')
    page = rep(page, '    writing = false;\n    renderConnectionAction(); refreshJourney();\n    sayK(e.code || "denied");',
               '    writing = false;\n    renderConnectionAction(); refreshJourney();\n    sayK(e.code || "denied");\n'
               '    ' + ev("install", '{ on: false, outcome: "incomplete" }'))
    page = rep(page, '  writing = false;\n  renderConnectionAction(); refreshJourney();\n  $("go").disabled',
               '  writing = false;\n  ' + ev("install", "{ on: false, outcome: flowOutcome }") +
               '\n  renderConnectionAction(); refreshJourney();\n  $("go").disabled')
    page = rep(page, '    const step = (k, a) => {\n      log(`${k} ${a ?? ""}`);',
               '    const step = (k, a) => {\n      ' + ev("step", "{ k, a }") + '\n      log(`${k} ${a ?? ""}`);')
    page = rep(page, '        progress: (f) => { $("bar").value = Math.min(100, f * 100); },',
               '        progress: (f) => { $("bar").value = Math.min(100, f * 100); ' + ev("step", '{ k: "slots", a: f }') + ' },')
    page = rep(page, '  lastKey = k; lastArg = arg; $("status").textContent = t(k) + arg; };',
               '  lastKey = k; lastArg = arg; $("status").textContent = t(k) + arg;\n  ' + ev("say", "{ k, arg }") + ' };')
    return page


# a count of the downloads (any package) and of the installs started, on the installer and the M-Flasher guide
COUNTER_JS = '<script>\n/* Dec 30 2026 (the owner): a count of the firmware downloads, any package, and of the installs started here. Abacus\n   (abacus.jasoncameron.dev: free, no account) keeps the numbers; the links and the install are untouched. */\n(() => {\n  const hit = (k) => { try { fetch("https://abacus.jasoncameron.dev/hit/tzr-loopyflow/" + k, { keepalive: true }).catch(() => {}); } catch (e) {} };\n  document.addEventListener("click", (e) => {\n    const t = e.target instanceof Element ? e.target : null;\n    if (!t) return;\n    if (t.closest(\'a[href$=".fwsc"], a#download\')) { hit("downloads"); hit("file-downloads"); }\n    else if (t.closest("#go")) { hit("downloads"); hit("web-installs"); }\n  }, true);\n})();\n</script>\n'

DL_ARROW = ('<svg viewBox="0 0 24 24" width="22" height="22" aria-hidden="true"><path d="M12 4v12m0 0l-5-5m5 5l5-5M5 20h14" '
            'fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round"/></svg>')


def download_buttons(catalog, cls):
    """the published packages of the newest version as download buttons (Dec 30 2026, the owner: people couldn't find
    the file for M-Flasher): STABLE for each keyboard, then the screen version (ALPHA); the files' own addresses"""
    entries = catalog.get("versions") or []
    stable = [v for v in entries if " STABLE " in v["version"] + " "]
    if not stable:
        return ""
    newest = stable[0]["version"].split()[0]
    out = []
    for v in entries:
        number, kind = (v["version"].split() + ["", ""])[:2]
        if number != newest:
            continue
        for model, pkg in v["models"].items():
            name = pkg["pkg"].rsplit("/", 1)[-1]
            alpha = kind == "ALPHA"
            title = (model.capitalize() + " · SCRNCAST") if "SCRNCAST" in v["version"] else "SMK-37 " + model.capitalize()
            small = f"{number} {kind}" + (", for testing" if alpha else "")
            out.append(f'<a class="{cls}{" alpha" if alpha else ""}" href="../firmware/{name}" download>'
                       f'<span><b>{title}</b><small>{small}</small></span>{DL_ARROW}</a>')
    return "".join(out)


def install_downloads(catalog):
    btns = download_buttons(catalog, "dl-btn")
    if not btns:
        return ""
    return ('  <section id="dl" aria-labelledby="dlhead"><div class="dl-head"><b id="dlhead">Installing with M-Flasher?</b>'
            'Download the file for your keyboard here, then follow <a href="../flasher/">the M-Flasher guide</a>.</div>'
            '<div class="dl-btns">' + btns + '</div></section>\n')


def flasher_downloads(catalog):
    btns = download_buttons(catalog, "dl-btn")
    if not btns:
        return ""
    return ('<section class="dl" id="download" aria-labelledby="dlh"><h2 id="dlh">Download LOOP.Y Flow</h2>'
            '<p>The firmware file for your keyboard, ending in .fwsc. STABLE is the official version. SCRNCAST shows the '
            "keyboard's screen on the iPad, and is for testing only.</p>"
            '<div class="dl-btns">' + btns + '</div></section>\n')


def wizard(page):
    """The installer as a wizard in the site's look (WIZARD_*): its parts placed in the page, nothing in the install
    changed"""
    page = rep(page, "</head>", WIZARD_HEAD + "</head>")
    page = rep(page, '<nav class="site-nav" aria-label="Documentation" data-aria="docsnav">\n',
               '<nav class="site-nav" aria-label="Documentation" data-aria="docsnav">\n      <span class="wz-nav">'
               '<a href="../">Home</a><a href="../try/">Try it</a><a href="../lab/">Lab</a><a href="../requests/">Requests</a>'
               '</span>\n')
    page = rep(page, '    <li id="stepdone" data-t="flow6">Done</li>\n  </ol>\n',
               '    <li id="stepdone" data-t="flow6">Done</li>\n  </ol>\n' + WIZARD_TOP)
    page = rep(page, '    <button class="quiet" id="connbtn" type="button" data-t="connect">Connect</button>\n  </div>\n',
               '    <button class="quiet" id="connbtn" type="button" data-t="connect">Connect</button>\n  </div>\n'
               + WIZARD_CONNHINT)
    page = rep(page, '    <h2 data-t="choosefirmware">Choose firmware</h2>\n',
               '    <h2 data-t="choosefirmware">Choose firmware</h2>\n' + WIZARD_CARDS)
    page = rep(page, '    <p><button id="go" disabled data-t="install">Install</button></p>\n',
               WIZARD_INSTALL + '    <p><button id="go" disabled data-t="install">Install</button></p>\n')
    page = rep(page, '  </section>\n\n  <p class="small lf-hide"><a href="../breaks/"',
               '  </section>\n' + WIZARD_END + '\n  <p class="small lf-hide"><a href="../breaks/"')
    page = rep(page, "</body>", WIZARD_JS + "</body>")
    return page


def installer(catalog, approvals=None):
    page = (SRC / "web" / "x0x_installer.html").read_text(encoding="utf-8")
    page = rep(page, "<title>DnBOX · Install and data</title>", "<title>Install LOOP.Y Flow</title>")
    page = rep(page, '<html lang="en">', '<html lang="en" data-theme="dark">')
    page = rep(page, '<link rel="stylesheet" href="../site.css">\n', '<link rel="stylesheet" href="../site.css">\n' + STYLE +
               PROGRESS_STYLE)
    page = rep(page, '<a class="home" href="../">DnBOX</a>', f'<a class="home brand" href="../">{FLOWER}<b>LOOP.Y Flow</b></a><a class="lf-by" href="../tzr/"><img src="../assets/tzr-flows-128.png" alt="" width="24" height="24">By TzR Flows</a>')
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
    page = progress_hooks(page)
    page = rep(page, '    <progress id="bar" max="100" value="0" aria-label="Firmware transfer progress" data-aria="transfer"></progress>\n',
               '    <progress id="bar" max="100" value="0" aria-label="Firmware transfer progress" data-aria="transfer"></progress>\n'
               + PROGRESS_HTML)
    page = rep(page, '    <p class="small" data-t="flowResultHelp"></p>\n',
               '    <p class="small" data-t="flowResultHelp"></p>\n' + IFSTUCK_HTML)
    # the Technical log: every version's changes, in the changelog; the install's own log shows when it has lines
    page = rep(page, '    <details><summary data-t="techlog">Technical log</summary><pre id="log"></pre></details>\n',
               '    <details class="lf-installlog"><summary data-t="techlog">Install log</summary><pre id="log"></pre></details>\n'
               '    <p class="small lf-changes"><a href="' + REPO + '/blob/main/CHANGELOG.md" target="_blank" rel="noopener">'
               "Technical log: every version's changes, from 1.0 to now</a></p>\n")
    page = rep(page, "</body>", PROGRESS_JS + "</body>")
    page = wizard(page)
    page = rep(page, '  <div id="installview">\n', '  <div id="installview">\n' + install_downloads(catalog))
    page = rep(page, "/*CATALOG*/", json.dumps(catalog, separators=(",", ":")))
    if approvals:                                       # the packages the owner published (--firmware)
        page = rep(page, "const NIGHTLY_PUBLISHER_APPROVALS = Object.freeze({});",
                   "const NIGHTLY_PUBLISHER_APPROVALS = Object.freeze(" + json.dumps(approvals, separators=(",", ":")) + ");")
    # the list keeps the catalog's order (one entry for each keyboard: Elite, then Pro), and the first STABLE entry
    # is chosen at first, never the screen version (ALPHA)
    page = rep(page, "    .sort((a, b) => String(b.version).localeCompare(String(a.version), undefined, { numeric: true }));",
               "    ;")
    page = rep(page, "      ? catalogLive.latest : list[0].version);",
               "      ? catalogLive.latest : (list.find((v) => v.version.startsWith(" + json.dumps(released() + " STABLE") + "))"
               " || list.find((v) => !/ ALPHA /.test(v.version)) || list[0]).version);")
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
    page = rep(page, "</body>", COUNTER_JS + "</body>")   # the download count, last
    return page


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out", type=Path)
    ap.add_argument("--sim", type=Path, help="the simulator page (one HTML file with its WebAssembly inside)")
    ap.add_argument("--firmware", type=Path,
                    help="the published packages: LOOP.Y-Flow-X.Y.Z-SMK37-<Elite|Pro>-<midi-only|screen>.fwsc")
    ap.add_argument("--source-commit", action="append", default=[], metavar="[VERSION=]REV",
                    help="the commit the published packages were built from, for their catalog entries (default HEAD); "
                         "VERSION=REV for one version's packages, e.g. 1.0.17=8d5c24e")
    ap.add_argument("--media", type=Path,
                    help="files for assets/ that stay off main, such as the demo film (loopy-flow-live.mp4)")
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
        src = {"*": "HEAD"}
        for s in a.source_commit:
            k, _, v = s.rpartition("=")
            src[k or "*"] = v
        catalog["versions"], approvals = published(a.firmware, out, source=src)
    (out / "install" / "index.html").write_text(installer(catalog, approvals), encoding="utf-8")
    (out / "versions.json").write_text(json.dumps(catalog, indent=2) + "\n", encoding="utf-8")
    shutil.copy(SRC / "web" / "site.css", out / "site.css")
    shutil.copy(SRC / "web" / "flow.css", out / "flow.css")
    shutil.copytree(SRC / "web" / "assets", out / "assets")
    if a.media:
        for f in sorted(a.media.iterdir()):
            if f.is_file():
                shutil.copy(f, out / "assets" / f.name)
    landing = (SRC / "web" / "loopy_landing.html").read_text(encoding="utf-8")
    if landing.count("__LF_VERSION__") != 1:
        raise SystemExit("loopy_landing.html: expected 1 __LF_VERSION__")
    (out / "index.html").write_text(landing.replace("__LF_VERSION__", released()), encoding="utf-8")
    (out / "tzr").mkdir()
    shutil.copy(SRC / "web" / "tzr_flows.html", out / "tzr" / "index.html")      # TzR Flows: YouTube and Facebook
    shutil.copy(SRC / "web" / "loopy_screen.html", out / "screen" / "index.html")  # the screen viewer (ALPHA)
    # the guides: installing with M-Flasher, the Screen Mirror (the screen version, a side project), the roadmap, and
    # the Lab (side projects in development and demos)
    for name, src in (("flasher", "flasher.html"), ("mirror", "mirror.html"), ("requests", "requests.html"),
                      ("lab", "lab.html")):
        guide = (SRC / "web" / src).read_text(encoding="utf-8")
        if guide.count("<!--FLOWER-->") != 1:
            raise SystemExit(f"{src}: expected 1 <!--FLOWER-->")
        (out / name).mkdir()
        if name == "flasher":                       # the files for M-Flasher, at the top of its guide
            if guide.count("<!--DOWNLOADS-->") != 1:
                raise SystemExit(f"{src}: expected 1 <!--DOWNLOADS-->")
            guide = guide.replace("<!--DOWNLOADS-->\n", flasher_downloads(catalog))
            if guide.count("</body>") != 1:
                raise SystemExit(f"{src}: expected 1 </body>")
            guide = guide.replace("</body>", COUNTER_JS + "</body>")
        (out / name / "index.html").write_text(guide.replace("<!--FLOWER-->", FLOWER), encoding="utf-8")
    # the licenses that go with every package (LICENSING.md: LICENSE, LICENSING.md and LICENSES/Apache-2.0.txt with
    # each .fwsc), with the Bluetooth controller's MPL-2.0 and the break generator's MIT notice, as plain text
    lic = out / "firmware" / "licenses"
    lic.mkdir(parents=True, exist_ok=True)
    for src, name in (("LICENSE", "LICENSE.txt"), ("NOTICE.md", "NOTICE.txt"), ("LICENSING.md", "LICENSING.txt"),
                      ("LICENSES/Apache-2.0.txt", "Apache-2.0.txt"), ("LICENSES/MPL-2.0.txt", "MPL-2.0.txt"),
                      ("docs/notices/schwung-breakbeat-MIT.txt", "schwung-breakbeat-MIT.txt")):
        shutil.copy(SRC / src, lic / name)
    (lic / "index.html").write_text(LICENSES_PAGE, encoding="utf-8")
    if a.sim:
        if f"LOOP.Y Flow</span> {released()} · simulator" not in a.sim.read_text(encoding="utf-8"):
            raise SystemExit(f"the simulator isn't {released()} (web/RELEASED): build it from that version's firmware")
        shutil.copy(a.sim, out / "try" / "index.html")
    (out / ".nojekyll").write_text("")
    print("site:", ", ".join(sorted(str(p.relative_to(out)) for p in out.rglob("*") if p.is_file())))


if __name__ == "__main__":
    main()
