// SPDX-License-Identifier: GPL-3.0-only
// LOOP.Y Flow 1.0.17: the screen version end to end, on the firmware's own UI. The simulator built with
// SIM_EXTRA=-DX0X_TZR_SCREEN=1 draws its real screens; its USB batches (tzr_scr_take) go to the viewer page's own
// decoder (web/loopy_screen.html, between DECODER-BEGIN and DECODER-END). After each scene the viewer must show
// exactly the keyboard's pixels.
//   SIM_EXTRA=-DX0X_TZR_SCREEN=1 sh tools/simulator/build.sh /tmp/sim.html && node tools/simulator/screen_e2e_test.mjs
import { readFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

const here = dirname(fileURLToPath(import.meta.url));
const root = join(here, '..', '..');
const page = readFileSync(join(root, 'web', 'loopy_screen.html'), 'utf8');
const src = page.slice(page.indexOf('// DECODER-BEGIN'), page.indexOf('// DECODER-END'));
const lfDecode = new Function(src + '\nreturn lfDecode;')();

let now = 0;
const { instance } = await WebAssembly.instantiate(readFileSync(join(here, 'build', 'x0x.wasm')), {
  env: { js_now_ms: () => now, js_write: () => 0 },
});
const ex = instance.exports;
if (!ex.sim_scr_pump) { console.log('FAIL: the simulator was built without X0X_TZR_SCREEN=1'); process.exit(1); }

const view = new Uint16Array(57600);
let fails = 0, msgs = 0, bytes = 0, hellos = 0, gaps = 0, expect = -1, version = '';
let sysex = [], speed = 2;
const put = (i, c) => { view[i] = c; };

function batch() {
  const n = ex.sim_scr_pump(now);
  if (!n) return 0;
  const ep = new Uint8Array(ex.memory.buffer, ex.sim_scr_ep(), 64);
  for (let i = 0; i < n; i += 4) {
    const cin = ep[i] & 15, cable = ep[i] >> 4;
    if (cable !== 1 || cin < 4 || cin > 7) { fails++; console.log('FAIL: a packet', cable, cin); continue; }
    const nb = cin === 4 || cin === 7 ? 3 : cin === 6 ? 2 : 1;
    for (let k = 0; k < nb; k++) {
      const b = ep[i + 1 + k];
      if (b === 0xF0) sysex = [];
      sysex.push(b);
    }
    if (cin !== 4) {
      const r = lfDecode(Uint8Array.from(sysex), put);
      msgs++; bytes += sysex.length;
      if (!r || sysex.length > 48) { fails++; console.log('FAIL: a message', sysex.length); }
      else if (r.op === 1) { hellos++; version = r.version; }
      else if (expect >= 0 && r.seq !== expect) gaps++;
      if (r) expect = (r.seq + 1) & 31;
    }
  }
  return n;
}
// time goes on: the app (sim_tick, 1 ms), two USB batches a millisecond, the viewer's START every second
function run(ms, tick = true) {
  for (let i = 0; i < ms; i++) {
    now++;
    if (now % 1000 === 0) ex.sim_scr_cmd(0x70, speed);
    if (tick) ex.sim_tick(1);
    batch(); batch();
  }
}
// the screen stands still: the stream catches up, then the viewer must match the keyboard pixel for pixel
function check(name) {
  const m0 = msgs, b0 = bytes, t0 = now;
  let idle = 0;
  while (idle < 200 && now - t0 < 60000) { const before = msgs; run(1, false); idle = msgs === before ? idle + 1 : 0; }
  const fb = new Uint16Array(ex.memory.buffer, ex.sim_fb(), 57600);
  let diff = 0;
  for (let i = 0; i < 57600; i++) if (view[i] !== (((fb[i] & 255) << 8) | (fb[i] >> 8))) diff++;
  const ms = now - t0 - 100;
  console.log(`${diff ? 'FAIL' : 'ok  '} ${name}: ${diff} pixels differ; caught up in ${ms} ms, ${msgs - m0} messages, ${((bytes - b0) / 1024).toFixed(1)} KB`);
  if (diff) fails++;
}

ex.sim_init();
ex.sim_boot_screen();
ex.sim_scr_cmd(0x70, speed);                  // the viewer opens before the keyboard starts
run(1, false);
check('the boot screen, the whole screen');
for (let t = 0; t <= 1200; t += 16) { ex.sim_boot_frame(t); run(16, false); }
check('the boot flower, drawn in');
ex.sim_boot_end(); ex.sim_start(); run(300);
check('Loopy mode, waiting for Loopy');
for (let n = 8; n < 40; n++) ex.sim_apc_in(0x90, n, [0, 5, 9, 13, 21, 37, 45, 49, 53, 57, 3, 0][n % 12]);
run(300);
check('Loopy mode, 40 clips in their colours');
ex.sim_apc_in(0x90, 32, 1); ex.sim_apc_in(0xFA, 0, 0);   // a clip plays, Loopy's clock runs
for (let i = 0; i < 2000; i++) { if (i % 22 === 0) ex.sim_apc_in(0xF8, 0, 0); run(1); }
check('a clip plays for 2 s (the screen moves all the time)');
ex.sim_xbtn(0, 1); run(700); ex.sim_xbtn(0, 0); run(300);
check('the drum machine');
ex.sim_btn(5, 1); run(80); ex.sim_btn(5, 0); run(300);
check('GLOBE, a menu');
speed = 8; ex.sim_scr_cmd(0x70, speed); ex.sim_scr_cmd(0x72, 0); run(10, false);
check('REFRESH at the lightest speed');

console.log(`${fails ? 'FAIL' : 'PASS'}: ${msgs} messages, ${(bytes / 1024).toFixed(1)} KB, ${hellos} HELLO (${version}), ${gaps} gaps`);
if (hellos !== 1 || gaps || version !== '1.0.17') { fails++; console.log('FAIL: HELLO or seq'); }
process.exit(fails ? 1 : 0);
