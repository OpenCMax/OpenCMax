// Differential test of src/gpc_vm.c. The C code is linked at 0x18000 into a copy of the
// original image and uses the original RAM map and helper functions, so all of RAM and EEPROM can be compared.
// args: <avr8js package> <avr-gcc bin dir> [flash dump of a device, addresses from 0: also runs the scripts left in its slots]
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { build, coverage, machine, random } from './combined_image.mjs';
const RAMSYM = { vm: 0x5a7, main_ip: 0x143, gpc_fb: 0x145, active_slot: 0x142, period_offset: 0x140, blink_led: 0x108, blink_left: 0x13c,
  blink_timer: 0x13a, console_forced: 0x13f, battery_level: 0x5a4, auth_countdown: 0x1de };
const FN = { leds_to_porte: 0x1b24, set_console_type: 0x31b6, get_console_type: 0x321a, console_rebind: 0x4340, get_controller_type: 0x559a,
  ps4_touch_query: 0x9a84, load_gpc_slot: 0xd15e, load_ctrl_button: 0x105a0 };
const img = build(['gpc_vm.c'], RAMSYM, FN), A = machine(img), B = machine(img); A.entry = 0xd3ba; B.entry = img.sym.gpc_runtime_step;
const VAR = 0x5a7, IO = 0x6a7, CODE = 0x73d, NV = 24, rnd = random(11);
const hits = new Map();
const seen = new Set();
const HOOK = new Map([0x31b6, 0x2f24, 0xd15e].map((a) => [a, (c, m) => { m.log.push(a, c.data[24]); }])); // console rebind and slot loading are recorded, not executed
function step(m, s) {
  const { c, w } = m;
  c.reset(); c.data.fill(0, 0x100); m.ee.set(s.ee); m.log = [];
  c.data.set(s.ram, 0x100); c.data.set(s.code, CODE); w(0x143, s.nip ? 0 : CODE); w(0x145, 0x1e2); w(0x73b, VAR + 2 * NV); c.data.fill(0, 0x737, 0x73b);
  s.vars.forEach((v, i) => w(VAR + 2 * i, v)); c.data.set(s.io, 0x1f00 - 0x100); w(0x84, s.tcnt);
  const ret = m.call(m.entry, [[24, 0x1e00], [22, s.now], [20, s.elapsed]], HOOK, m === A && ((c) => { seen.add(c.pc);
    if (c.pc === 0xd442 / 2) { const y = c.dataView.getUint16(28, true), op = c.data[c.dataView.getUint16(y + 19, true)]; hits.set(op, (hits.get(op) ?? 0) + 1); } }));
  return { ret, porte: c.data[0x2e] };
}
const i16 = (v) => [v & 255, v >> 8 & 255], P = (v) => [5, ...i16(v)], any = () => rnd(4) ? rnd(401) - 200 : rnd(65536) - 32768;
const cell = () => rnd(30), pct = () => rnd(301) - 100, vr = () => i16(rnd(NV)), sh = () => rnd(18) - 1, nz = () => any() || 3, small = () => rnd(12) - 1, lim = () => rnd(2) ? rnd(7) - 3 : any();
// opcode -> [argument generators, immediate bytes, pushes a result]
const OPS = { 2: [[], () => [rnd(5) ? cell() : 255, cell()], 0], 3: null, 4: [[], vr, 1], 5: [[], () => i16(any()), 1], 6: [[any], vr, 0], 7: [[any], vr, 0],
  0x17: [[], , 1], 0x18: [[cell, any], , 0], 0x19: [[cell], , 1], 0x1a: [[cell], , 1], 0x1b: [[cell], , 1], 0x1c: [[cell], , 1], 0x1d: [[cell], , 1], 0x1e: [[], , 0],
  0x1f: [[cell, cell], , 0], 0x20: [[cell, () => rnd(5000) - 100], , 0], 0x21: [[cell, () => rnd(101), pct], , 0], 0x22: [[() => rnd(4), () => rnd(4)], , 0], 0x23: [[() => rnd(4)], , 1],
  0x24: [[() => rnd(4), () => rnd(130)], , 0], 0x25: [[() => rnd(4)], , 1], 0x27: [[any], , 1], 0x28: [[], , 0], 0x29: [[], , 0], 0x2a: [[], , 0], 0x2b: [[() => rnd(21) - 10], , 0],
  0x2c: [[any], , 1], 0x2d: [[], , 1], 0x2e: [[any, small], , 1], 0x2f: [[any], , 1], 0x30: [[cell, cell, () => rnd(141)], , 0], 0x31: [[], () => [rnd(6) ? cell() : 255], 0],
  0x32: [[cell, cell, () => rnd(3) ? rnd(100) : 101, () => rnd(101)], , 0], 0x33: [[any, nz], , 1], 0x15: [[any, nz], , 1],
  0x34: [[() => rnd(2) ? rnd(200) : rnd(16) - 32768, any], , 0], 0x35: [[() => rnd(2) ? rnd(200) : rnd(16) - 32768, lim, lim, any], , 1],
  0x3a: [[() => rnd(5) - 1, () => rnd(6)], , 0], 0x3b: [[], , 1], 0x3c: [[], , 1], 0x3d: [[], , 1], 0x3f: [[() => rnd(12)], () => i16(rnd(12)), 1], 0x40: [[() => rnd(12), any], () => i16(rnd(12)), 0],
  0x41: [[], , 1], 0x42: [[sh], vr, 0], 0x43: [[sh], vr, 0], 0x44: [[any, sh], , 1], 0x45: [[any, sh, any], vr, 0], 0x46: [[any, sh, any], , 1],
  0x47: [[() => rnd(60)], , 1], 0x48: [[() => rnd(60)], , 1], 0x49: [[() => rnd(60)], , 1], 0x4d: [[], () => [[1, 2, 3, 0x10, 0x20, 0x30, 9][rnd(7)], 0], 1], 0x4e: [[], , 1], 0x4f: [[], , 0], 0x50: [[], , 1],
  0x51: [[], , 0], 0x52: [[], , 1], 0x53: [[], () => [rnd(7)], 0], 0x54: [[any, any], , 0], 0x55: [[any, any], , 1] };
delete OPS[3]; for (const o of [0xa, 0xb, 0xc, 0xd, 0xe, 0xf, 0x10, 0x11, 0x12, 0x13, 0x14, 0x3e]) OPS[o] = [[any, any], , 1]; OPS[0x16] = [[any], , 1];
const keys = Object.keys(OPS).map(Number);
const op1 = (o) => { const [g, imm, r] = OPS[o]; return [...g.flatMap((f) => P(f())), o, ...(imm ? imm() : []), ...(r ? [6, ...i16(rnd(NV))] : [])]; };
function script() { // function f(argc) with locals first, then main: random statements, branches and calls
  const argc = rnd(4), ret = rnd(2), li = () => i16(rnd(argc)), body = [];
  if (argc) for (let k = 0; k < 6; k++) body.push(...[() => [0x38, ...li(), 6, ...vr()], () => [...P(any()), 0x39, ...li()], () => [...P(sh()), 0x4a, ...li()], () => [...P(sh()), 0x4b, ...li()],
    () => [...P(any()), ...P(sh()), ...P(any()), 0x4c, ...li()]][rnd(5)]());
  const val = rnd(2); body.push(...(val ? P(any()) : []), 0x37, val);
  const f = 3, main = f + body.length, code = [8, ...i16(main), ...body, 3, 2, 1]; // two extra globals, then main_begin
  const stmt = () => op1(keys[rnd(keys.length)]);
  for (let k = 0; k < 14; k++) {
    if (!rnd(6)) { const s = stmt(); code.push(...P(rnd(2)), 9, ...i16(code.length + 6 + s.length), ...s); }
    else if (!rnd(5)) { for (let i = 0; i < argc; i++) code.push(...P(any())); code.push(0x36, ...i16(f), argc, ret, ...(ret ? [6, ...vr()] : [])); }
    else code.push(...stmt());
  }
  code.push([0, 0, 0, 0, 0x26, 0x56, 0xff][rnd(7)]); if (code.at(-1) === 0x26) code.splice(-1, 1, ...P(rnd(11)), 0x26);
  while (code.length < 80) code.push(rnd(256)); return code;
}
const N = 3000;
for (let k = 0; k < N; k++) {
  const ram = Uint8Array.from({ length: 0x4a7 }, () => rnd(3) ? 0 : rnd(256)), set = (a, v) => { ram[a - 0x100] = v; };
  set(0x142, rnd(10)); set(0x13c, rnd(5)); set(0x13b, rnd(20)); set(0x158, rnd(6)); set(0x159, rnd(7)); set(0x4f9, rnd(10)); set(0x4fa, rnd(7)); set(0x499, 0); set(0x49a, 4); set(0x151, 0xe0); set(0x108, rnd(4));
  const io = Uint8Array.from({ length: 120 }, () => rnd(256)); for (let i = 0; i < 30; i++) { io[4 * i] = rnd(201) - 100; if (!rnd(4)) io[4 * i] = 0; if (!rnd(3)) io[4 * i + 1] = 0; } if (rnd(2)) io[114] = io[115] = 255;
  const s = { ram, io, code: script(), vars: Array.from({ length: NV }, any), ee: Uint8Array.from({ length: 4096 }, () => rnd(256)), now: rnd(65536), elapsed: rnd(9000), tcnt: rnd(65536), nip: !rnd(200) };
  if (rnd(2)) for (let i = 0x100; i < 0x260; i += 2) { const v = i16(rnd(7) - 3); s.ee[i] = v[0]; s.ee[i + 1] = v[1]; }
  const a = step(A, s), b = step(B, s), dump = `case ${k} code ${Buffer.from(s.code).toString('hex')}`;
  assert.deepEqual(b, a, dump); assert.deepEqual(B.log, A.log, `calls/EEPROM writes, ${dump}`); assert.deepEqual(B.ee, A.ee, dump);
  const x = A.c.data, y = B.c.data; for (let i = 0x100; i < 0x1f00; i++) {
    if (x[i] === y[i] || (i < IO && i >= VAR && i >= (x[0x73b] | x[0x73c] << 8))) continue;
    assert.fail(`RAM 0x${i.toString(16)}: original ${x[i]}, C ${y[i]}; ${dump}`); }
}
const missing = Array.from({ length: 0x56 }, (_, i) => i).filter((i) => !hits.has(i)).map((i) => i.toString(16));
const cov = coverage(seen, [[0xcf0e, 0xeb44]]);
console.log(`OK ${N} random scripts, ${[...hits.values()].reduce((p, q) => p + q, 0)} instructions, ${hits.size} opcodes incl. invalid; valid opcodes not executed: ${missing.join(' ') || 'none'}; C size ${img.code.length} bytes; original instructions executed ${cov.percent}%, not executed: ${cov.gaps.join(' ')}`);
if (process.argv[4]) for (let slot = 1; slot <= 9; slot++) { // many passes with changing input, state is kept between passes
  const at = 0x15f00 + 4096 * (slot - 1), code = readFileSync(process.argv[4]).subarray(at, at + 4096), PASSES = 1500; if (code.length < 4096 || code[0] === 255) continue;
  for (const m of [A, B]) { m.c.reset(); m.c.data.fill(0, 0x100); m.ee.fill(255); m.c.data.set(code, CODE); m.w(0x143, CODE); m.w(0x145, 0x1e2); m.w(0x73b, VAR); for (let i = 0; i < 37; i++) m.w(0x173d + 2 * i, IO + 4 * i); m.c.data[0x142] = slot; m.c.data[0x158] = 1; m.w(0x499, 0x433); }
  const held = new Uint8Array(120), used = new Set(); let now = 0, n = 0, out = new Set(), stop = '';
  for (let k = 0; k < PASSES && !stop; k++) {
    now = now + 160 & 0xffff; for (let i = 0; i < 30; i++) { held[4 * i + 1] = held[4 * i]; if (!rnd(12)) { held[4 * i] = rnd(2) ? 0 : i > 8 && i < 13 ? rnd(201) - 100 : 100; held[4 * i + 2] = now & 255; held[4 * i + 3] = now >> 8; } }
    const r = []; for (const m of [A, B]) { m.log = []; m.c.data.set(held, 0x1e00); m.w(0x84, now);
      try { r.push(m.call(m.entry, [[24, 0x1e00], [22, now], [20, 160]], HOOK, m === A && ((c) => { if (c.pc === 0xd442 / 2) { n++; const y = c.dataView.getUint16(28, true); used.add(c.dataView.getUint16(y + 19, true)); } }))); } catch (e) { r.push(-1); } }
    if (r[0] < 0) { stop = `original does not return in pass ${k}`; break; }
    assert.equal(r[1], r[0]); assert.deepEqual(B.log, A.log); assert.deepEqual(B.ee, A.ee); const x = A.c.data, y = B.c.data, sp = x[0x73b] | x[0x73c] << 8;
    for (let i = 0x100; i < 0x1f00; i++) if (x[i] !== y[i] && !(i < IO && i >= VAR && i >= sp)) assert.fail(`slot ${slot} pass ${k} RAM 0x${i.toString(16)}: original ${x[i]}, C ${y[i]}`);
    out.add(Buffer.from(x.subarray(IO, IO + 120).filter((_, i) => i % 4 === 0)).toString('hex')); if (A.log.includes(0xd15e)) stop = `loads a slot in pass ${k}`;
  }
  console.log(`slot ${slot}: ${n} instructions, ${used.size} different code positions, ${out.size} different outputs${stop && ', stopped: ' + stop}`);
}
