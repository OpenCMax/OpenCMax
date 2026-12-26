// End-to-end Bluetooth check: ORIGINAL v1.24 code (HCI task 0xc532 + L2CAP 0xb4b6) against a model of a
// USB dongle and a controller. Only the two USB primitives are replaced: 0x79fa (control) and 0x77b4 (bulk/interrupt).
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { createRequire } from 'node:module';
import { resolve } from 'node:path';
const { CPU, avrInstruction } = createRequire(import.meta.url)(resolve(process.argv[2]));
const verbose = process.argv.includes('-v');
const cpu = new CPU(new Uint16Array(0x10000), 0x2100);
cpu.progBytes.set(readFileSync(new URL('../build/v124.bin', import.meta.url)), 0);
const TR = 0xfff0, EVT = 0x1600, ACL = 0x1680, IO = 0xe00, d = cpu.data;
const w = (a, v) => cpu.dataView.setUint16(a, v & 0xffff, true), rw = (a) => d[a] | d[a + 1] << 8;
const hex = (b) => Buffer.from(b).toString('hex'), le = (v) => [v & 255, v >> 8 & 255], s8 = (v) => (v << 24) >> 24;
const ee = new Uint8Array(4096).fill(0xff); // EECR 0x3f, EEDR 0x40, EEAR 0x41
cpu.writeHooks[0x3f] = (v) => { const a = rw(0x41) & 0xfff; if (v & 1) d[0x40] = ee[a]; if (v & 2) ee[a] = d[0x40]; d[0x3f] = v & ~7; return true; };
let onCmd, onBulk;
function call(entry, regs) {
  for (const [r, v] of regs) w(r, v);
  cpu.SP = 0x20ff; cpu.progMem[TR] = 0x940e; cpu.progMem[TR + 1] = entry / 2; cpu.pc = TR;
  const take = (flash, ram, n) => Uint8Array.from(flash ? cpu.progBytes.slice(flash, flash + n) : ram ? d.slice(ram, ram + n) : []);
  const ret = (v) => { d[24] = v; const sp = cpu.SP; cpu.pc = d[sp + 1] << 8 | d[sp + 2]; cpu.SP = sp + 2; };
  for (let n = 0; cpu.pc !== TR + 2; n++) {
    assert.ok(n < 900000, `no return, pc 0x${(cpu.pc * 2).toString(16)}`);
    if (cpu.pc === 0x79fa / 2) { onCmd(take(rw(20), rw(18), d[16])); ret(1); continue; }
    if (cpu.pc === 0x77b4 / 2) { if (d[24] === 3) onBulk(take(rw(22), rw(20), d[18])); ret(1); continue; }
    avrInstruction(cpu); cpu.tick();
  }
}
const BD = [0x11, 0x22, 0x33, 0x44, 0x55, 0x66], HANDLE = 0x0b;
function session({ name, cod, inbound, type, fb, reports, onHid }) {
  cpu.reset(); d.fill(0, 0x100); ee.fill(0xff); ee[0x38] = inbound ? 0 : 1; w(0x138, 0x1e2); d[0x1f3] = 100;
  const evq = [], aclq = [], log = [], cid = {}; let sig = 1, opened = 0;
  const ev = (code, p) => { const e = [code, p.length, ...p]; for (let i = 0; i < e.length; i += 16) evq.push(e.slice(i, i + 16)); };
  const done = (op, p = []) => ev(0x0e, [1, ...le(op), 0, ...p]);
  const l2 = (c, p) => { const a = [...le(HANDLE | 0x2000), ...le(p.length + 4), ...le(p.length), ...le(c), ...p]; // 64-byte USB packets
    for (let i = 0; i < a.length; i += 64) aclq.push(a.slice(i, i + 64)); };
  const signal = (code, id, p) => l2(1, [code, id, ...le(p.length), ...p]);
  const named = () => ev(0x07, [0, ...BD, ...Buffer.from(name.padEnd(248, '\0'))]);
  onCmd = (c) => {
    const op = c[0] | c[1] << 8; log.push(`HCI ${op.toString(16).padStart(4, '0')} ${hex(c.slice(3))}`);
    if (op === 0x0c03 || op === 0x0c24 || op === 0x0c1a) { done(op); if (op === 0x0c1a && inbound) ev(0x04, [...BD, ...cod, 1]); }
    else if (op === 0x1009) done(op, [9, 8, 7, 6, 5, 4]);
    else if (op === 0x0401) { ev(0x0f, [0, 1, ...le(op)]); ev(0x02, [1, ...BD, 1, 0, 0, ...cod, 0, 0]); ev(0x01, [0]); }
    else if (op === 0x0405 || op === 0x0409) { ev(0x0f, [0, 1, ...le(op)]); ev(0x03, [0, ...le(HANDLE), ...BD, 1, 0]); }
    else if (op === 0x0419) { ev(0x0f, [0, 1, ...le(op)]); named(); }
    else if (op === 0x0411) { ev(0x0f, [0, 1, ...le(op)]); ev(0x17, BD); }
    else if (op === 0x040c) { done(op, BD); ev(0x16, BD); }
    else if (op === 0x040d) { done(op, BD); ev(0x06, [0, ...le(HANDLE)]); }
  };
  const connect = (psm) => { cid[psm] = { dev: 0x70 + psm }; signal(2, sig++, [...le(psm), ...le(0x70 + psm)]); };
  onBulk = (a) => {
    assert.equal(a[0] | a[1] << 8, HANDLE | 0x2000, 'ACL handle'); assert.equal(a[2] | a[3] << 8, a.length - 4, 'ACL length');
    assert.equal(a[4] | a[5] << 8, a.length - 8, 'L2CAP length');
    const c = a[6] | a[7] << 8, p = a.slice(8); log.push(`L2CAP cid ${c.toString(16)} ${hex(p)}`);
    if (c !== 1) { const psm = +Object.keys(cid).find((k) => cid[k].dev === c); assert.ok(psm, `unknown cid ${c}`); return onHid({ psm, p, l2: (q, b) => l2(cid[q].host, b), log }); }
    const [code, id] = p, a1 = p[4] | p[5] << 8, a2 = p[6] | p[7] << 8;
    if (code === 2) { cid[a1] = { dev: 0x70 + a1, host: a2 }; signal(3, id, [...le(0x70 + a1), ...le(a2), 0, 0, 0, 0]); }
    else if (code === 3) { const q = +Object.keys(cid).find((k) => cid[k].dev === a2); cid[q].host = a1; cid[q].mine = true; signal(4, sig++, [...le(a1), 0, 0]); }
    else if (code === 4) { const q = +Object.keys(cid).find((k) => cid[k].dev === a1);
      signal(5, id, [...le(cid[q].host), 0, 0, 0, 0]); if (cid[q].mine) { if (++opened === 1) connect(0x13); } else signal(4, sig++, [...le(cid[q].host), 0, 0]); }
    else if (code === 6) signal(7, id, [...le(a1), ...le(a2)]);
  };
  call(0xc532, [[24, 1]]);
  let start = false, sent = 0, idle = 0;
  for (let k = 0; k < 900 && idle < 12; k++) {
    if (d[0x4f7]) d[0x4f7]--;
    const e = evq.length > 0, b = aclq.length > 0; idle = e || b ? 0 : idle + 1;
    if (e && d[0x21a] !== 2) { const x = evq.shift(); d[EVT] = x.length; d.set(x, EVT + 8); w(0x218, EVT); d[0x21a] = 2; }
    if (b && d[0x224] !== 2 && d[0x598]) { const x = aclq.shift(); d[ACL] = x.length; d.set(x, ACL + 8); w(0x222, ACL); d[0x224] = 2; }
    call(0xc532, [[24, 0]]);
    if (inbound && !start && d[0x598]) { start = true; connect(0x11); }
    if (d[0x203] === 1 && sent < reports.length && !aclq.length && idle > 3) { l2(cid[0x13].host, reports[sent++]); idle = 0; }
  }
  if (verbose) console.log(log.join('\n'));
  const extra = ` (type ${d[0x4fa]}, HCI state ${d[0x124]}, L2CAP state ${d[0x122]}, ready ${d[0x203]})\n${log.join('\n')}`;
  assert.equal(d[0x4fa], type, name + ' type' + extra); assert.equal(d[0x203], 1, name + ' not ready' + extra);
  assert.equal(sent, reports.length, name + extra); if (fb !== undefined) assert.equal(d[0x4fb], fb, name + ' extension' + extra);
  assert.ok(rw(0x49b), name + ' no report buffer' + extra);
  w(24, IO); w(22, 1000); call(0x55f8, []);
  return { cells: Array.from({ length: 30 }, (_, i) => s8(d[IO + 4 * i])), log };
}
const out = {};
{ // DualShock 4: outbound, PIN 0000, extended report 0x11 with Cross + R1, LX = 255
  const r = new Uint8Array(79); r.set([0xa1, 0x11, 0xc0, 0]); r.set([255, 128, 128, 128, 0x28, 0x02, 0, 0, 0], 4);
  let feature; const s = session({ name: 'Wireless Controller', cod: [0x08, 0x25, 0x00], type: 5, reports: [r],
    onHid: ({ psm, p, l2 }) => { if (psm === 0x11 && p[0] === 0x4b) { feature = hex(p); l2(0x11, [0xa3, 6, ...Array(52).fill(0)]); } } });
  assert.equal(feature, '4b063500'); assert.deepEqual([s.cells[19], s.cells[3], s.cells[11], s.cells[20]], [100, 100, 100, 0]);
  out.ds4 = s.log;
}
{ // DualShock 3: it connects to the host itself; report 0x01 with Start, LX = 0
  const r = new Uint8Array(50); r.set([0xa1, 0x01, 0]); r[3] = 0x08; r.set([0, 128, 128, 128], 7);
  const hid = []; const s = session({ name: 'PLAYSTATION(R)3 Controller', cod: [0x08, 0x05, 0x00], inbound: true, type: 1, reports: [r],
    onHid: ({ psm, p, l2 }) => { hid.push(hex(p).slice(0, 10));
      if (psm === 1) l2(1, [7, p[1], p[2], 0, 5, 0, 2, 0x35, 0, 0]); // empty SDP answer, no continuation
      else if ((p[0] & 0xf0) === 0x40) l2(0x11, [0xa3, 0xef, 0xef, ...Array(47).fill(0)]);
      else if ((p[0] & 0xf0) === 0x50) l2(0x11, [0]); } });
  assert.deepEqual([s.cells[2], s.cells[1], s.cells[11]], [100, 0, -100]); out.ds3 = s.log; out.ds3hid = hid;
}
{ // Wii Remote without extension: status report 0x20, then core buttons report 0x37 with A
  const st = [0xa1, 0x20, 0, 0, 0, 0, 0, 0x80];
  const s = session({ name: 'Nintendo RVL-CNT-01', cod: [0x04, 0x25, 0x00], type: 2, fb: 0, reports: [[0xa1, 0x37, 0, 8, ...Array(19).fill(0x80)]],
    onHid: ({ p, l2 }) => { if (p[0] !== 0xa2) return;
      if (p[1] === 0x15) l2(0x13, st);
      else if (p[1] === 0x17) { const n = p[6] - 1 & 15; l2(0x13, [0xa1, 0x21, 0, 0, n << 4, p[4], p[5], ...Array(16).fill(0x80)]); }
      else if (p[1] === 0x16) l2(0x13, [0xa1, 0x22, 0, 0, 0x16, 0]);
      else if (p[1] === 0x13 || p[1] === 0x1a) l2(0x13, [0xa1, 0x22, 0, 0, p[1], 0]); } });
  out.wii = s.log; out.wiicells = s.cells;
}
if (!verbose) for (const [k, v] of Object.entries(out)) console.log(k, v.length, 'steps');
console.log('OK Bluetooth sessions: DualShock 4, DualShock 3, Wii Remote');
