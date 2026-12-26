// Runs synthetic GPC bytecode on the ORIGINAL interpreter (0xd3ba) in avr8js.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { createRequire } from 'node:module';
import { resolve } from 'node:path';
const require = createRequire(import.meta.url);
const { CPU, avrInstruction } = require(process.argv[2] ? resolve(process.argv[2]) : 'avr8js');
const image = readFileSync(new URL('../build/v124.bin', import.meta.url));
const cpu = new CPU(new Uint16Array(0x10000), 0x2100);
cpu.progBytes.set(image, 0);
const CODE = 0x73d, VAR = 0x5a7, IO = 0x6a7, STACK = 0xc00, INIO = 0xe00, FB = 0x1e2, TR = 0xfff0;
const w = (a, v) => cpu.dataView.setUint16(a, v & 0xffff, true);
const s16 = (v) => (v << 16) >> 16;
let covered = new Set();
function run(code, { vars = [], io = [], now = 0, elapsed = 0, ram = [] } = {}) {
  cpu.reset(); cpu.data.fill(0, 0x100); cpu.SP = 0x20ff;
  cpu.data.set(code, CODE); w(0x143, CODE); w(0x73b, STACK); w(0x145, FB);
  vars.forEach((v, i) => w(VAR + 2 * i, v));
  for (const [i, cur, prev, t] of io) { cpu.data[INIO + 4 * i] = cur; cpu.data[INIO + 4 * i + 1] = prev; w(INIO + 4 * i + 2, t); }
  for (const [a, v] of ram) cpu.data[a] = v;
  w(24, INIO); w(22, now); w(20, elapsed);
  cpu.progMem[TR] = 0x940e; cpu.progMem[TR + 1] = 0xd3ba / 2; cpu.pc = TR;
  for (let n = 0; cpu.pc !== TR + 2; n++) {
    assert.ok(n < 300000, 'VM did not finish');
    if (cpu.pc === 0xd442 / 2) { const y = cpu.dataView.getUint16(28, true); covered.add(cpu.data[cpu.dataView.getUint16(y + 19, true)]); }
    avrInstruction(cpu); cpu.tick();
  }
  return { v: (i) => cpu.dataView.getInt16(VAR + 2 * i, true), m: (a) => cpu.data[a] };
}
const i16 = (v) => [v & 255, (v >> 8) & 255], P = (v) => [5, ...i16(v)], POP = (n) => [6, n, 0], END = 0;
const ev = (code, o) => run([...code, ...POP(9), END], o).v(9);
let seed = 1; const rnd = () => s16((seed = (Math.imul(seed, 1103515245) + 12345) >>> 0) >>> 12);
const b = Number;
const bin = {
  0x0a: (x, y) => b(!!x && !!y), 0x0b: (x, y) => b(!!x || !!y), 0x0c: (x, y) => b(x === y), 0x0d: (x, y) => b(x !== y),
  0x0e: (x, y) => b(x < y), 0x0f: (x, y) => b(x <= y), 0x10: (x, y) => b(x > y), 0x11: (x, y) => b(x >= y),
  0x12: (x, y) => s16(x + y), 0x13: (x, y) => s16(x - y), 0x14: (x, y) => s16(Math.imul(x, y)),
  0x15: (x, y) => s16(Math.trunc(x / y)), 0x33: (x, y) => s16(x % y), 0x3e: (x, y) => b(!x !== !y),
};
const un = { 0x16: (x) => b(!x), 0x27: (x) => s16(Math.abs(x)), 0x2c: (x) => s16(-x), 0x2f: (x) => Math.floor(Math.sqrt(Math.abs(x))) };
let n = 0;
const edge = [0, 1, -1, 2, 100, -100, 32767, -32767];
for (let k = 0; k < 120; k++) {
  const x = k < 64 ? edge[k >> 3] : rnd(), y = k < 64 ? edge[k & 7] : rnd();
  for (const [op, f] of Object.entries(bin)) { if ((op == 0x15 || op == 0x33) && !y) continue;
    assert.equal(ev([...P(x), ...P(y), +op]), f(x, y) + 0, `op ${(+op).toString(16)} ${x} ${y}`); n++; }
  for (const [op, f] of Object.entries(un)) { assert.equal(ev([...P(x), +op]), f(x) + 0, `op ${(+op).toString(16)} ${x}`); n++; }
}
const eq = (a, e, msg) => { assert.equal(a, e, msg); n++; };
eq(ev([...P(3), ...P(5), 0x2e]), 243, 'pow');
eq(ev([4, 2, 0], { vars: [0, 0, -77] }), -77, 'load');
eq(ev([...P(1), 0x3f, 2, 0], { vars: [0, 0, 5, 66] }), 66, 'load_index');
eq(run([...P(1), ...P(42), 0x40, 2, 0, END]).v(3), 42, 'store_index');
eq(run([...P(8), 7, 0, 0, END], { vars: [0] }).v(0), 8, 'store_if_idle idle');
eq(run([...P(8), 7, 0, 0, END], { vars: [3] }).v(0), 3, 'store_if_idle busy');
// if (c) v0=11 else v0=22
for (const [c, e] of [[1, 11], [0, 22]]) eq(run([...P(c), 9, 15, 0, ...P(11), ...POP(0), 8, 21, 0, ...P(22), ...POP(0), END]).v(0), e, 'jz/jmp');
// v0 = f(50, 8), f(a,b) = a - b
eq(run([...P(50), ...P(8), 0x36, 15, 0, 2, 1, ...POP(0), END, 0x38, 0, 0, 0x38, 1, 0, 0x13, 0x37, 1]).v(0), 42, 'call/ret/local');
eq(run([...P(3), 0x42, 0, 0, END], { vars: [1] }).v(0), 9, 'set_bit');
eq(run([...P(3), 0x43, 0, 0, END], { vars: [9] }).v(0), 1, 'clear_bit');
eq(ev([...P(12), ...P(3), 0x44]), 8, 'test_bit');
// GPC I/O
const io = [[4, 0x9c, 0, 1000], [5, 0, 70, 2000]];
eq(ev([...P(4), 0x19], { io }), -100, 'get_val'); eq(ev([...P(5), 0x1a], { io }), 70, 'get_lval');
eq(ev([...P(4), 0x1c], { io }), 1, 'press'); eq(ev([...P(5), 0x1c], { io }), 0, 'press');
eq(ev([...P(5), 0x1d], { io }), 1, 'release'); eq(ev([...P(4), 0x1d], { io }), 0, 'release');
eq(ev([...P(4), 0x1b], { io, now: 2553 }), 100, 'get_ptime'); eq(ev([0x17], { elapsed: 3106 }), 200, 'get_rtime');
eq(run([...P(6), ...P(-5), 0x18, END]).m(IO + 24), 251, 'set_val');
const sw = run([...P(4), ...P(5), 0x1f, END], { io }); eq(sw.m(IO + 20), 0x9c, 'swap'); eq(sw.m(IO + 17), 70, 'swap');
eq(run([...P(4), ...P(200), 0x20, END], { io, now: 2553 }).m(IO + 16), 0, 'block'); eq(run([...P(4), ...P(50), 0x20, END], { io, now: 2553 }).m(IO + 16), 0x9c, 'block');
// console enumeration (0x158 -> get_console) and rumble/LED block
[1, 2, 4, 5].forEach((e, i) => eq(ev([0x3c], { ram: [[0x158, i + 1], [0x159, 4]] }), e, 'get_console'));
eq(ev([0x3c], { ram: [[0x158, 1], [0x159, 3]] }), 0, 'get_console not configured');
for (const [r9, ra, e] of [[2, 0, 1], [3, 0, 2], [0, 2, 3], [7, 0, 4], [8, 0, 5]]) eq(ev([0x3d], { ram: [[0x4f9, r9], [0x4fa, ra]] }), e, 'get_controller');
{ const r = run([...P(1), ...P(100), 0x24, END]).m(FB + 13); assert.ok(r === 254 || r === 255, `set_rumble ${r}`); n++; }
eq(ev([...P(0), 0x25], { ram: [[FB + 12, 255]] }), 100, 'get_rumble');
// console -> device feedback parsers, called directly
function parser(entry, bytes, ram = []) {
  cpu.reset(); cpu.data.fill(0, 0x100); cpu.SP = 0x20ff; cpu.data.set(bytes, 0x19d); cpu.data[0x1dd] = bytes.length;
  for (const [a, v] of ram) cpu.data[a] = v;
  cpu.progMem[TR] = 0x940e; cpu.progMem[TR + 1] = entry / 2; cpu.pc = TR;
  for (let k = 0; cpu.pc !== TR + 2; k++) { assert.ok(k < 20000); avrInstruction(cpu); cpu.tick(); }
  return [...cpu.data.slice(FB, FB + 17)];
}
// deadzone(axisX, axisY, radiusX, radiusY); radiusX 101 = circular with radius radiusY
for (let k = 0; k < 200; k++) {
  const x = rnd() % 101, y = rnd() % 101, circle = k & 1, ry = Math.abs(rnd() % 101), rx = circle ? 101 : Math.abs(rnd() % 101);
  const m = Math.floor(Math.sqrt(x * x + y * y)), z = !x && !y;
  const add = (v, d) => (v ? Math.max(-100, Math.min(100, v + Math.sign(v) * d)) : 0) & 255;
  const d = circle && !z ? [x, y].map((v) => Math.abs(Math.trunc(v * ry / m))) : [rx, ry];
  const o = run([...P(11), ...P(12), ...P(rx), ...P(ry), 0x32, ...P(7), ...POP(0), END], { io: [[11, x & 255, 0, 0], [12, y & 255, 0, 0]] });
  assert.deepEqual([o.m(IO + 44), o.m(IO + 48), o.v(0)], [add(x, d[0]), add(y, d[1]), 7], `deadzone ${x} ${y} ${rx} ${ry}`); n++;
}
{ // DualShock 4 touch points, battery, adapter settings
  const R = 0x1000, t = [[0x4f9, 7], [0x499, 0], [0x49a, 0x10], [R + 0x22, 5], [R + 0x23, 0x34], [R + 0x24, 0x52], [R + 0x25, 0x1a],
    [R + 0x26, 0x85], [R + 0x27, 0xff], [R + 0x28, 0x0f], [R + 0x29, 0]];
  const tp = (id) => ev([0x4d, id, 0], { ram: t }), sc = (v, k) => Math.trunc(v / k - 100);
  eq(tp(1), 100, 'touch 1 active'); eq(tp(2), sc(0x234, 9.595), 'touch 1 x'); eq(tp(3), sc(0x1a5, 4.705), 'touch 1 y');
  eq(tp(0x10), 0, 'touch 2 active'); eq(tp(0x20), sc(0xfff, 9.595), 'touch 2 x'); eq(tp(0x30), -100, 'touch 2 y');
  eq(ev([0x4d, 1, 0], { ram: t.slice(1) }), 0, 'touch without DS4');
  eq(ev([0x4e], { ram: [[0x5a4, 7]] }), 7, 'battery'); eq(ev([0x50], { ram: [[0x1de, 22]] }), 22, 'auth countdown');
  eq(ev([0x52], { ram: [[0x40, 14]] }), 14, 'control button');
}
const pad = (a, l) => Uint8Array.from({ length: l }, (_, i) => a[i] ?? 0);
let f = parser(0x2a84, pad([5, 0xff, 0, 0, 0x11, 0x22, 1, 2, 3], 32), [[0x4f9, 7]]);
assert.deepEqual([f[12], f[13], f[16], f[1], f[2], f[3]], [0x22, 0x11, 1, 3, 1, 2], 'DS4 output report 05'); n++;
f = parser(0x2d8c, pad([9, 0, 0, 9, 0, 15, 0xa, 0xb, 0xc, 0xd], 13));
assert.deepEqual(f.slice(12), [0xc, 0xd, 0xb, 0xa, 1], 'Xbox One rumble 09'); n++;
console.log(`OK: ${n} checks, ${covered.size} distinct opcodes executed on the original interpreter`);
console.log('executed:', [...covered].sort((x, y) => x - y).map((x) => x.toString(16)).join(' '));
