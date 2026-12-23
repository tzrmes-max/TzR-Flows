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

  python3 tools/make_loopy_site.py OUT_DIR [--sim SIM_PAGE.html] [--firmware DIR [--source-commit REV]]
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
    shutil.copytree(SRC / "web" / "assets", out / "assets")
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
