// Differential test: C reconstruction (built with avr-gcc) vs original machine code, plus the HID descriptor path.
// args: <avr8js package> <avr-gcc bin dir>
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { mkdtempSync, readFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { createRequire } from 'node:module';
import { join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
const { CPU, avrInstruction } = createRequire(import.meta.url)(resolve(process.argv[2]));
const bin = resolve(process.argv[3]), dir = mkdtempSync(join(tmpdir(), 'cmx-'));
const src = ['controller_pipeline', 'controller_feedback'].map((n) => fileURLToPath(new URL(`../src/${n}.c`, import.meta.url)));
const env = { ...process.env }; delete env.ELECTRON_RUN_AS_NODE;
const run = (t, a) => execFileSync(join(bin, `avr-${t}${process.platform === "win32" ? ".exe" : ""}`), a, { env, encoding: 'utf8' });
const elf = join(dir, 'p.elf'), out = join(dir, 'p.bin');
run('gcc', ['-mmcu=at90usb1286', '-Os', '-Wall', '-Werror', '-nostartfiles', '-Wl,-e,0', '-Wl,--section-start=.data=0x801800', '-o', elf, ...src, '-lm']);
run('objcopy', ['-O', 'binary', '-j', '.text', elf, out]);
const sym = Object.fromEntries(run('nm', [elf]).split(/\r?\n/).map((l) => l.split(' ')).filter((p) => p.length === 3).map((p) => [p[2], parseInt(p[0], 16)]));
const dataImg = (() => { const f = join(dir, 'd.bin'); try { run('objcopy', ['-O', 'binary', '-j', '.data', '-j', '.rodata', elf, f]); return readFileSync(f); } catch { return Buffer.alloc(0); } })();
const mk = (img) => { const c = new CPU(new Uint16Array(0x10000), 0x2100); c.progBytes.set(img, 0); return c; };
const fw = mk(readFileSync(new URL('../build/v124.bin', import.meta.url))), cc = mk(readFileSync(out));
const TR = 0xfff0, IO = 0xe00, RAW = 0x1000, REMAP = 0x173d;
const w = (c, a, v) => c.dataView.setUint16(a, v & 0xffff, true);
function init(c) { c.reset(); c.data.fill(0, 0x100); if (c === cc) c.data.set(dataImg, 0x1800); }
function call(c, entry, regs) {
  for (const [r, v] of regs) w(c, r, v);
  c.SP = 0x20ff; c.progMem[TR] = 0x940e; c.progMem[TR + 1] = entry / 2; c.pc = TR;
  for (let n = 0; c.pc !== TR + 2; n++) { assert.ok(n < 900000, 'no return'); avrInstruction(c); c.tick(); }
}
let seed = 7; const rnd = (n) => ((seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0) >>> 8) % n;
const bytes = (n) => Uint8Array.from({ length: n }, () => rnd(256));
const stats = {};
const calib = () => { const b = new Uint8Array(24), v = new DataView(b.buffer); // zero ~512, range 20..219 of either sign
  for (let i = 0; i < 6; i++) { v.setInt16(4 * i, 400 + rnd(224), true); v.setInt16(4 * i + 2, (20 + rnd(200)) * (rnd(2) ? 1 : -1), true); } return b; };
const CAL = 0x532;
function input(type, raw, map, cells, now, ext = 0, cal = null) {
  const got = [fw, cc].map((c) => { init(c); c.data.set(raw, RAW); c.data.set(cells, IO); if (map) c.data.set(map, 0x507); if (cal) c.data.set(cal, CAL); return c; });
  if (type > 0x10) fw.data[0x4fa] = type - 0x10; else fw.data[0x4f9] = type;
  fw.data[0x4fb] = ext; fw.data[0x531] = cal ? 1 : 0; w(fw, 0x49b, RAW); call(fw, 0x55f8, [[24, IO], [22, now]]);
  call(cc, sym.decode_report, [[24, type], [22, RAW], [20, 0x507], [18, IO], [16, now], [14, ext], [12, cal ? CAL : 0]]);
  const [a, b] = got.map((c) => Buffer.from(c.data.slice(IO, IO + 120)).toString('hex'));
  for (let i = 0; i < 30; i++) assert.equal(b.slice(8 * i, 8 * i + 8), a.slice(8 * i, 8 * i + 8), `input type ${type} ext ${ext} cal ${!!cal} cell ${i} raw ${Buffer.from(raw).toString('hex')}`);
}
const N = 300;
for (const type of [2, 3, 7, 8]) { for (let k = 0; k < N; k++) { const r = bytes(64); if (type === 7) r[4] = (r[4] & 0xf0) | rnd(9);
  input(type, r, null, bytes(120), rnd(65536), 0, type === 2 && k & 1 ? calib() : null); } stats[`in${type}`] = N; }
for (const [name, type, ext] of [['wii', 0x12, 0], ['wii_nunchuk', 0x12, 1], ['wii_classic', 0x12, 2], ['wiiu_pro', 0x14, 2], ['wiiu_pro_noext', 0x14, 0]]) {
  for (let k = 0; k < N; k++) { const r = bytes(64); if (type === 0x14) for (const i of [3, 5, 7, 9]) r[i] &= 15;
    input(type, r, null, bytes(120), rnd(65536), ext, k & 1 ? calib() : null); } stats[name] = N; }
for (const [type, mask] of [[1, () => 0], [2, () => 0], [3, () => 0], [4, (i) => i === 2]]) {
  for (let k = 0; k < N; k++) {
    const v = Array.from({ length: 30 }, (_, i) => (rnd(3) ? rnd(201) - 100 : 0)); if (type === 4) v[0] = 0;
    const raw = bytes(64), ds4 = rnd(2), bat = rnd(11), chg = rnd(2), script = rnd(2) ? 0xffff : 5;
    for (const c of [fw, cc]) { init(c); c.data.set(raw, RAW); v.forEach((x, i) => { c.data[IO + 4 * i] = x; w(c, REMAP + 2 * i, IO + 4 * i); }); w(c, IO + 118, script); }
    w(fw, 0x499, RAW); fw.data[0x4f9] = ds4 ? 7 : 3; w(fw, 0x11e, 0x5a3); fw.data[0x5a4] = bat; fw.data[0x5a5] = chg;
    fw.data[0x158] = type; fw.data[0x159] = 4; call(fw, 0x3254, [[24, REMAP]]);
    call(cc, sym.encode_report, [[24, type], [22, REMAP], [20, 0x15b], [18, RAW], [16, ds4], [14, bat], [12, chg]]);
    const n = fw.data[0x19b]; assert.equal(cc.data[24], n);
    for (let i = 0; i < n; i++) if (!mask(i)) assert.equal(cc.data[0x15b + i], fw.data[0x15b + i], `out ${type} byte ${i} cells ${v}`);
  } stats[`out${type}`] = N;
}
// Generic HID gamepad: X Y Z Rz (8 bit), hat, 12 buttons, vendor pad. Parsed by original 0x1594.
const desc = Uint8Array.from('05010905a101 150026ff00 7508 9504 0930093109320935 8102 1500 2507 7504 9501 0939 8142 0509 1901 290c 1500 2501 7501 950c 8102 c0'
  .replace(/ /g, '').match(/../g).map((x) => parseInt(x, 16)));
init(fw); fw.data.set(desc, 0x1200);
call(fw, 0x1594, [[24, 0x1234], [22, 0x1200], [20, desc.length], [18, 0x504]]);
const ok = fw.data[24], map = fw.data.slice(0x507, 0x507 + 42);
console.log('HID parser returned', ok, 'map', Array.from({ length: 21 }, (_, i) => `${i}:${map[2 * i]}/${map[2 * i + 1].toString(16)}`).join(' '));
assert.equal(ok, 1);
for (let k = 0; k < N; k++) { const r = bytes(64); r[4] = (r[4] & 0xf0) | rnd(9); input(6, r, map, bytes(120), rnd(65536)); } stats.hid = N;
// Rumble/LED packets. Senders are compared by the payload the original queues for the ISP1161 (0x77b4).
const FB = 0x1e2, PKT = 0x49d, QUEUE = 0x1400;
const outputs = [ // name, original entry, pad type, C function, leading C args, packet queued?
  ['x360_led', 0xa886, 3, 'x360_led', [0], false], ['x360w_led', 0xa886, 4, 'x360_led', [1], false],
  ['x360_rumble', 0xa938, 3, 'x360_rumble', [0], true], ['x360w_rumble', 0xa938, 4, 'x360_rumble', [1], true],
  ['xb1_rumble', 0xa43a, 8, 'xb1_rumble', [], true], ['ps4_output', 0x9bf2, 7, 'ps4_output', [null], true],
  ['ps3_output', 0x9f04, 2, 'ps3_output', [], false]];
for (const [name, entry, type, fn, extra, queued] of outputs) {
  for (let k = 0; k < N; k++) {
    const fb = bytes(18), bright = rnd(256);
    for (let i = 6; i < 10; i++) fb[i] = rnd(4);
    fb[0] = rnd(2); fb[11] = rnd(4) ? 0 : 1; if (!rnd(4)) fb[17] = 100;
    for (const c of [fw, cc]) { init(c); c.data.set(fb, FB); }
    fw.data[0x4f9] = type; w(fw, 0x138, FB); fw.data[0x150] = bright; w(fw, 0x32f, QUEUE);
    for (let i = 0; i < 4; i++) fw.data[0x4ff + i] = fb[12 + i] ^ 0x80; // force "changed"
    call(fw, entry, []);
    const args = [FB, ...extra.map((x) => x ?? bright), PKT];
    call(cc, sym[fn], args.map((v, i) => [24 - 2 * i, v]));
    const n = cc.data[24], hex = (c, a) => Buffer.from(c.data.slice(a, a + n)).toString('hex');
    if (queued) assert.equal(fw.data[QUEUE + 4], n, `${name} length`);
    assert.equal(hex(cc, PKT), hex(fw, queued ? QUEUE + 8 : PKT), `${name} fb ${Buffer.from(fb).toString('hex')}`);
  } stats[name] = N;
}
console.log('OK differential:', JSON.stringify(stats));
