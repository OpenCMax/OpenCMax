// Runs the whole linked reconstruction next to the original v1.24 image, both from the reset vector: same inputs, then
// bus traffic, EEPROM, USB endpoint traffic and RAM are compared at every pass of the main loop.
// args: <avr8js package> <avr-gcc bin dir> [passes] [seed] [version] [scene]
// scene: a pad of PADS, e.g. "hub dualsense": it is plugged in and played undisturbed on a PS4 that asks for signatures
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { createRequire } from 'node:module';
import { resolve } from 'node:path';
import { coverage, link, machine, random } from './combined_image.mjs';
const { avrInstruction } = createRequire(import.meta.url)(resolve(process.argv[2]));
const PASSES = +(process.argv[4] ?? 6000), SEED = +(process.argv[5] ?? 1);
// The parts that are not reconstructed are passed over in both programs
const ABSENT = { device_identity_check: 0x1f000, fuse_check: 0x1f010, firmware_crc_step: 0x1f020, alloc_session: 0x1f030 };
const VERSION = Number(process.argv[6] ?? 124), SCENE = process.argv[7], OURS = VERSION >= 150;
const at = (a) => a, move = (o) => Object.fromEntries(Object.entries(o).map(([k, v]) => [at(+k), typeof v === 'number' ? at(v) : v]));
const C = link(ABSENT, VERSION), O = { fw: readFileSync(new URL(`../build/v${VERSION}.bin`, import.meta.url)), code: Buffer.alloc(0) };
const SESSION = 0x17cf, alloc = (c) => { const p = c.data[24] | c.data[25] << 8; c.data[p] = SESSION & 255; c.data[p + 1] = SESSION >> 8; for (let i = 0; i < 64; i++) c.data[SESSION + i] = i * 17; c.data[SESSION] = SESSION + 17 & 255; c.data[SESSION + 1] = SESSION + 17 >> 8; };
const seen = new Set();
const JUMP = { 0x802c: 0x8300, 0xf7e6: 0x10496, 0xfb7e: 0x10496, 0xfee6: 0x10496, 0x101f6: 0x10486, 0x1c5a: 0x1caa };
const A = setup(O, 'original', move({ 0x10aa0: alloc, 0x10c36: () => {}, 0x1f800: 'boot' }), move(JUMP)), B = setup(C, 'C', { 0x1f030: alloc, 0x1f000: () => {}, 0x1f010: () => {}, 0x1f020: () => {}, 0x1f800: 'boot' }, {});
A.isr = { host: 8, console: 0xc, button: 0x1c, gen: 0x28, com: 0x2c, animation: 0x80 }; B.isr = A.isr;
function setup(img, name, calls, jumps) {
  const m = machine(img), { c } = m; Object.assign(m, { name, calls, jumps, tick: 0, dt: 40, rnd: random(SEED + 77), cmd: 0, k: 0, block: [], out: [], irq: 0, hostIrq: 0, pad: 'none', last: 3, pin: 0, minSP: 0x20ff, setup: [], packet: [] });
  c.writeHooks[0x2e] = (v) => { const lines = c.data[0x2b] & 9;
    if (!(v & 1) && m.last & 1) { const x = c.data[0x22] | c.data[0x28] << 8; busWrite(m, lines, x); m.log.push('w', lines, x); }
    if (!(v & 2) && m.last & 2) { m.pin = busRead(m, lines); m.log.push('r', lines); } m.last = v; c.data[0x2e] = v; return true; };
  c.readHooks[0x20] = () => m.pin & 255; c.readHooks[0x26] = () => m.pin >> 8;
  c.readHooks[0x84] = () => { m.tick = m.tick + m.dt & 0xffff; c.data[0x85] = m.tick >> 8; return m.tick & 255; };
  c.readHooks[0x49] = () => c.data[0x49] | 1; // PLL lock
  c.writeHooks[0x60] = (v) => { m.loop = (v & 0x18) === 8; c.data[0x60] = v; return true; }; // watchdog on: the main loop has begun
  // AVR USB endpoints: 0 control with a queued SETUP packet, 1 always free, 2 with a queued command
  c.readHooks[0xe8] = () => { const e = c.data[0xe9]; return e === 0 ? (m.setup.length ? 9 : m.data0 ? 5 : 1) : e === 1 ? 0x21 : m.packet.length ? 0x24 : 0; };
  c.writeHooks[0xe8] = (v) => { m.log.push('ueintx', c.data[0xe9], v); if (c.data[0xe9] === 2) m.packet = []; return true; };
  c.readHooks[0xf1] = () => (c.data[0xe9] === 0 ? m.setup.shift() : m.packet.shift()) ?? 0;
  for (const a of [0xe0, 0xe3, 0xea, 0xeb, 0xec, 0xed, 0xf0, 0xf1]) c.writeHooks[a] = (v) => { m.log.push(a, c.data[0xe9], v); c.data[a] = v; return true; };
  return m;
}
// ISP1161A1 with a pad on the host side that answers enumeration and a console on the device side
const D = (vid, pid, cls, sub, proto) => ({ device: [18, 1, 0, 2, 0, 0, 0, 64, vid & 255, vid >> 8, pid & 255, pid >> 8, 0, 1, 1, 2, 0, 1], config: [9, 2, 64, 0, 1, 1, 0, 128, 250, 9, 4, 0, 0, 2, cls, sub, proto, 0, 9, 33, 17, 1, 0, 1, 34, 49, 0, 7, 5, 0x81, 3, 64, 0, 4, 7, 5, 2, 3, 64, 0, 4] });
const HID = [0x05, 1, 9, 5, 0xa1, 1, 0x15, 0, 0x26, 255, 0, 0x75, 8, 0x95, 4, 9, 0x30, 9, 0x31, 9, 0x32, 9, 0x35, 0x81, 2, 0x25, 7, 0x75, 4, 0x95, 1, 9, 0x39, 0x81, 0x42, 5, 9, 0x19, 1, 0x29, 12, 0x25, 1, 0x75, 1, 0x95, 12, 0x81, 2, 0xc0];
const PADS = { ps4: D(0x54c, 0x5c4, 3, 0, 0), ps3: D(0x54c, 0x268, 3, 0, 0), x360: D(0x45e, 0x28e, 0xff, 0x5d, 1), xb1: D(0x45e, 0x2d1, 0xff, 0x47, 0xd0), hid: D(0x1234, 0x5678, 3, 0, 0), none: null };
const SETUPS = [[0x21, 9, 0xf0, 3, 0, 0, 64, 0], [0x21, 9, 0xf0, 3, 0, 0, 64, 0], [0xa1, 1, 0xf1, 3, 0, 0, 64, 0], [0xa1, 1, 0xf2, 3, 0, 0, 16, 0], [0x80, 6, 0, 1, 0, 0, 18, 0], [0x80, 6, 0, 1, 0, 0, 64, 0], [0x80, 6, 0, 1, 0, 0, 8, 0], [0x80, 6, 0, 2, 0, 0, 9, 0], [0x80, 6, 0, 2, 0, 0, 255, 0], [0x80, 6, 0, 2, 0, 0, 49, 0], [0, 5, 5, 0, 0, 0, 0, 0], [0, 9, 1, 0, 0, 0, 0, 0], [0x80, 6, 1, 3, 9, 4, 255, 0], [0x80, 6, 2, 3, 9, 4, 255, 0], [0x81, 6, 0, 34, 0, 0, 200, 0], [0xa1, 1, 1, 3, 0, 0, 64, 0], [0xa1, 1, 0xf2, 3, 0, 0, 64, 0], [0xa1, 1, 0xf7, 3, 0, 0, 64, 0], [0xa1, 1, 0xef, 3, 0, 0, 64, 0], [0xa1, 1, 0xf3, 3, 0, 0, 64, 0], [0x21, 9, 0xf4, 3, 0, 0, 4, 0], [0x21, 9, 1, 2, 0, 0, 48, 0], [0x21, 10, 0, 0, 0, 0, 0, 0], [0xc1, 1, 0, 1, 0, 0, 20, 0], [0xc0, 0x90, 0, 0, 4, 0, 16, 0], [0x80, 0, 0, 0, 0, 0, 2, 0], [0x80, 8, 0, 0, 0, 0, 1, 0]];
const DS = JSON.parse(readFileSync(new URL('./data/dualsense.json', import.meta.url))), hex2 = (s) => [...Buffer.from(s, 'hex')], DS_REPORTS = Object.values(DS.reports).map(hex2); // recorded from a real DualSense
PADS.dualsense = { device: hex2(DS.device), config: hex2(DS.config) };
const length = (d, n) => { d.config[2] = n; return d; }, composite = (d, n) => { d.config[4] = n; return d; };
Object.assign(PADS, { nacon: D(0x146b, 0xd01, 3, 0, 0), razer: D(0x1532, 0x1000, 3, 0, 0), 'ds4 v2': length(D(0x54c, 0x9cc, 3, 0, 0), 0xe7), 'ds4 audio': length(D(0x54c, 0x9cc, 3, 0, 0), 0xe1), 'xb1 composite': composite(D(0x45e, 0x2dd, 0xff, 0x47, 0xd0), 3), 'x360 wireless': D(0x45e, 0x719, 0xff, 0x5d, 0x81) });
// A hub: its own descriptors, and the devices behind ports 1 and 2
const HUB = { device: [18, 1, 0, 2, 9, 0, 0, 64, 0x24, 4, 0x12, 0x25, 0, 0, 0, 0, 0, 1], config: [9, 2, 25, 0, 1, 1, 0, 0xe0, 1, 9, 4, 0, 0, 1, 9, 0, 0, 0, 7, 5, 0x81, 3, 1, 0, 12] };
PADS['hub ps4'] = { hub: [PADS.ps4, PADS.nacon] }; PADS['hub xb1'] = { hub: [PADS.xb1, PADS.ps4] }; PADS['hub one'] = { hub: [PADS.x360] };
function behindHub(m, pad, address, q) { // follows SET_ADDRESS and port resets, returns the device that answers
  const h = m.hub ??= { at: {}, port: 0 }; let dev = address ? h.at[address] : h.port ? (pad.hub[h.port - 1] ?? undefined) : pad.root ?? HUB;
  if (q && q[1] === 5 && !q[0]) { const old = h.at[q[2]]; if (OURS) assert.ok(!old || old === dev, `two devices at address ${q[2]}`); h.at[q[2]] = dev; }
  if (q && q[0] === 0x23 && (q[1] === 3 && q[2] === 4 || q[1] === 1 && q[2] === 1)) { // port reset or switched off: its device loses the address
    for (const a in h.at) if (h.at[a] === pad.hub[q[4] - 1]) delete h.at[a]; if (q[1] === 3) h.port = q[4]; else if (h.port === q[4]) h.port = 0; }
  return dev;
}
// A hub, a Bluetooth dongle and a DualShock 4 v2 as they are used; the last number of a scene is the slow device
const REAL = Object.fromEntries(Object.entries(JSON.parse(readFileSync(new URL('./data/hub_setup.json', import.meta.url)))).map(([k, v]) => [k, { device: hex2(v.device), config: hex2(v.config) }]));
// Input reports in the formats the drivers accept
const BT_DS = ['DualSense Wireless Controller', 'Wireless Controller'];
const report = (name, rnd, len) => { if (/edge/.test(name) || name === 'dualsense' || name === 'hub dualsense' || name === 'hub only dualsense' || name === 'hub late' || /^real .*cable/.test(name)) return [...DS_REPORTS[rnd(DS_REPORTS.length)]].slice(0, len); const v = () => rnd(3) ? 0 : rnd(256), d = Array.from({ length: len }, v);
  if (/ps4|ds4|nacon|razer/.test(name)) d[0] = 1; else if (/xb1/.test(name)) { const k = rnd(6); d.splice(0, 4, ...(k === 0 ? [7, 0x20, 1, 2] : k === 1 ? [7, 0x30, rnd(256), 2] : k === 2 ? [0x20, 0, 1, 0x1d] : k === 3 ? [2, 0x20, 1, 0x1c] : [0x20, 0, 1, 14])); }
  else if (name === 'x360 wireless') { const k = rnd(4); d.splice(0, 6, ...(k === 0 ? [8, 0x80, 0, 0, 0, 0] : k === 1 ? [0, 0, 0, 0x13, v(), 0] : [0, 1, 0, 0xf0, 0, 0x13])); } return d; };
PADS['bt ds4'] = PADS['bt wii'] = { device: [18, 1, 0, 2, 0xe0, 1, 1, 64, 0x12, 0x0a, 1, 0, 0, 1, 1, 2, 0, 1], config: [9, 2, 39, 0, 1, 1, 0, 128, 250, 9, 4, 0, 0, 3, 0xe0, 1, 1, 0, 7, 5, 0x81, 3, 16, 0, 1, 7, 5, 0x82, 2, 64, 0, 0, 7, 5, 2, 2, 64, 0, 0] };
if (OURS) PADS['bt dualsense'] = PADS['bt dualsense old'] = PADS['bt ds4'];
if (OURS) { PADS['hub dualsense'] = { hub: [PADS.dualsense, PADS.ps4] }; PADS['hub bt dualsense'] = { hub: [PADS['bt ds4'], PADS.ps4] }; } // ports are searched from the last one: the DualShock 4 signs
if (OURS) { PADS['hub only ds4'] = { hub: [null, PADS.ps4, null, null] }; PADS['hub only dualsense'] = { hub: [PADS.dualsense] }; PADS.edge = { device: DS.device ? hex2(DS.device).map((x, i) => i === 10 ? 0xf2 : i === 11 ? 0x0d : x) : [], config: PADS.dualsense.config }; PADS['bt edge'] = PADS['bt ds4']; PADS['hub edge'] = { hub: [PADS.edge, PADS.ps4] }; for (const n of [-1, 0, 3]) for (const swap of [0, 1]) for (const way of ['cable', 'bt']) { const x = way === 'bt' ? (PADS['real dongle'] = REAL.dongle) : PADS.dualsense; PADS[`real hub ${way}${swap ? ' swapped' : ''} ${n}`] = { hub: swap ? [REAL.ds4, null, null, x] : [x, null, null, REAL.ds4], late: n, root: REAL.hub }; } PADS['hub late'] = { hub: [PADS.dualsense, null, PADS.ps4], late: 0 }; }
const CRC = (d) => { let c = ~0; for (const x of d) { c ^= x; for (let i = 8; i--;) c = c >>> 1 ^ (c & 1 ? 0xedb88320 : 0); } return ~c >>> 0; };
// Bluetooth dongle with one controller: HCI commands and L2CAP packets in, event and ACL queues out
function dongle(ds4, rnd, sense) { // sense: name of a DualSense; it may connect by itself and then refuses to pair
  const incoming = sense && rnd(2); let full = false;
  const BD = [0x11, 0x22, 0x33, 0x44, 0x55, 0x66], HANDLE = 0x0b, le = (v) => [v & 255, v >> 8 & 255], cid = {}, b = { events: [], acl: [], ready: false }; let sig = 1, opened = 0;
  const ev = (code, p) => { const e = [code, p.length, ...p]; for (let i = 0; i < e.length; i += 16) b.events.push(e.slice(i, i + 16)); }, done = (op, p = []) => ev(0x0e, [1, ...le(op), 0, ...p]), status = (op) => ev(0x0f, [0, 1, ...le(op)]);
  const l2 = (c, p) => { const a = [...le(HANDLE | 0x2000), ...le(p.length + 4), ...le(p.length), ...le(c), ...p]; for (let i = 0; i < a.length; i += 64) b.acl.push(a.slice(i, i + 64)); }, signal = (code, id, p) => l2(1, [code, id, ...le(p.length), ...p]);
  b.command = (c) => { const op = c[0] | c[1] << 8;  if (op === 0x0401) b.lit = false; // a new connection
   
    if (op === 0x1009) done(op, [9, 8, 7, 6, 5, 4]); else if (op === 0x0401) { status(op); if (incoming) { ev(4, [...BD, 8, 0x25, 0, 1]); return; } ev(2, [1, ...BD, 1, 0, 0, ...(ds4 ? [8, 0x25, 0] : [4, 0x25, 0]), 0, 0]); ev(1, [0]); }
    else if (op === 0x0405 || op === 0x0409) { status(op); ev(3, [0, ...le(HANDLE), ...BD, 1, 0]); } else if (op === 0x0419) { status(op); ev(7, [0, ...BD, ...Buffer.from((sense ?? (ds4 ? 'Wireless Controller' : 'Nintendo RVL-CNT-01')).padEnd(248, '\0'))]); }
    else if (op === 0x0411) { status(op); ev(0x17, BD); } else if (op === 0x040c) { done(op, BD); ev(0x16, BD); } else if (op === 0x040d) { done(op, BD); ev(6, [incoming ? 0x18 : 0, ...le(HANDLE)]); } else if (op === 0x0406) { status(op); ev(5, [0, ...le(HANDLE), 0x16]); b.ready = false; } else done(op); };
  b.data = (a) => { const c = a[6] | a[7] << 8, p = a.slice(8), [code, id] = p, x = p[4] | p[5] << 8, y = p[6] | p[7] << 8, by = (v) => Object.keys(cid).map(Number).find((k) => cid[k].dev === v);
    if (c !== 1) { const psm = by(c); if (!psm) return; b.ready = true; if (sense) { if (p[0] === 0x43 && p[1] === 9) { full = true; note('bt dualsense: full reports'); l2(cid[0x11].host, [0xa3, 9, ...Array(19).fill(0)]); } else if (p[0] === 0x4b) l2(cid[0x11].host, [2]);
      else if (p[0] === 0xa2 && p[1] === 0x31) { assert.equal(p.length, 79); assert.equal(Buffer.from(p).readUInt32LE(75), CRC(p.slice(0, 75))); if (!OURS) assert.deepEqual([p[3], p[4], p[5], p[42]], [0x10, 3, 0, 4]); else { assert.deepEqual([p[3], p[4], p[5], p[42]], full && b.lit ? [0x10, 3, 4, 4] : [0x10, 3, 0, 6]); b.lit = true; } note('bt dualsense: rumble'); } } else if (ds4) { if (psm === 0x11 && p[0] === 0x4b) l2(cid[0x11].host, [0xa3, 6, ...Array(52).fill(0)]); }
      else if (p[0] === 0xa2) { const h = cid[0x13].host; if (p[1] === 0x15) l2(h, [0xa1, 0x20, 0, 0, 0, 0, 0, 0x80]); else if (p[1] === 0x17) l2(h, [0xa1, 0x21, 0, 0, (p[6] - 1 & 15) << 4, p[4], p[5], ...Array(16).fill(0x80)]); else if (p[1] === 0x16 || p[1] === 0x13 || p[1] === 0x1a) l2(h, [0xa1, 0x22, 0, 0, p[1], 0]); } return; }
    if (code === 2) { cid[x] = { dev: 0x70 + x, host: y }; signal(3, id, [...le(0x70 + x), ...le(y), 0, 0, 0, 0]); } else if (code === 3 && by(y)) { const q = by(y); cid[q].host = x; cid[q].mine = true; signal(4, sig++, [...le(x), 0, 0]); }
    else if (code === 4 && by(x)) { const q = by(x); signal(5, id, [...le(cid[q].host), 0, 0, 0, 0]); if (cid[q].mine) { if (++opened === 1) { cid[0x13] = { dev: 0x83 }; signal(2, sig++, [0x13, 0, 0x83, 0]); } } else signal(4, sig++, [...le(cid[q].host), 0, 0]); } else if (code === 6) signal(7, id, [...le(x), ...le(y)]); };
  b.report = () => { const h = cid[0x13]?.host; if (!h || !b.ready || b.acl.length || b.events.length) return; const v = () => rnd(3) ? 0 : rnd(256); if (sense) { const r = DS_REPORTS[rnd(DS_REPORTS.length)]; if (full && !SCENE && !rnd(8)) { l2(h, [0xa1, 0x31, 0, ...r.slice(1)].slice(0, 2 + rnd(54))); note('bt dualsense: report cut off'); return; } l2(h, full ? [0xa1, 0x31, rnd(16) << 4, ...r.slice(1), ...Array(13).fill(0)] : [0xa1, 1, ...r.slice(1, 5), ...r.slice(8, 11), ...r.slice(5, 7)]); return; } l2(h, ds4 ? [0xa1, 0x11, 0xc0, 0, ...Array.from({ length: 75 }, v)] : [0xa1, 0x37, ...Array.from({ length: 21 }, v)]); };
  return b;
}
function busWrite(m, lines, x) {
  if (lines & 1) { m.cmd = x & 255; m.k = 0; if (!(lines & 8) && m.cmd === 0xc1) m.block = []; return; }
  if (!(lines & 8) && m.cmd === 0xc1) m.block.push(x & 255, x >> 8); if (SCENE && lines & 8) (m.toConsole ??= []).push(x & 255, x >> 8);
}
function answer(m) { // completes every transfer of the block that was written last
  const b = [...m.block], plug = PADS[m.pad];
  for (let i = 0; i + 8 <= b.length;) {
    const len = b[i + 4], dir = b[i + 5], end = b[i + 3] & 8, r = m.bt || SCENE ? 99 : m.rnd(plug?.hub ? 3000 : 200); /* transfer errors, rarer for a hub: it takes some hundred transfers to start */ let data = [];
    if (dir === 0) m.request = b.slice(i + 8, i + 16);
    const ep0 = !(b[i + 3] >> 4), q0 = m.request ?? [], pad = plug?.hub ? behindHub(m, plug, b[i + 6] & 127, dir === 0 ? q0 : null) : plug;
    if (dir === 8) { const q = m.request ?? []; data = pad && !ep0 && !m.bt ? report(m.pad, m.rnd, len) : (pad === HUB || pad === REAL.hub) && q[0] === 0xa0 ? [9, 0x29, plug.hub.length, 0, 0, 50, 0, 0, 255] : q[0] === 0xa3 && plug?.hub ? (plug.hub[q[4] - 1] && !(plug.late === q[4] - 1 && (m.asked = (m.asked ?? 0) + 1) < 6) ? [3, 1, 0, 0] : [0, 1, 0, 0]) : !ep0 || !pad ? Array.from({ length: len }, () => m.rnd(3) ? 0 : m.rnd(256)) : q[1] === 6 && q[3] === 1 ? pad.device : q[1] === 6 && q[3] === 2 ? pad.config : q[1] === 6 && q[3] === 34 ? HID : Array.from({ length: len }, () => m.rnd(256)); }
    if (SCENE && /^hub.*(dualsense|edge)|^real/.test(m.pad) && dir === 0 && q0[3] === 3 && q0[2] >= 0xf0) { assert.equal(b[i + 6] & 127, 0x11); if (pad) assert.ok(pad === PADS.ps4 || pad === REAL.ds4, 'the DualShock 4 has to sign'); if (m === A) note(`${m.pad}: PS4 request ${hex(q0[2])} ${pad ? 'to the DualShock 4' : 'before it is found'}`); }
    if (m.bt && (!plug?.hub || (pad === PADS['bt ds4'] || pad === REAL.dongle) && (b[i + 6] & 127) !== 0x11)) { const e = b[i + 3] >> 4, out = b.slice(i + 8, i + 8 + len); if (dir === 4 && len) { if (e) m.bt.data(out); else m.bt.command(out); }
      if (dir === 8 && e) { if (e === 2 && !m.rnd(4)) m.bt.report(); const q = e === 1 ? m.bt.events : m.bt.acl; if (!q.length) { b[i + 1] |= 8; i += 8 + len + 3 & ~3; if (end) break; continue; } data = q.shift(); } }
    if (OURS && !SCENE && dir === 8 && !ep0 && !m.bt && /dualsense|edge/.test(m.pad) && !m.rnd(8)) { data = data.slice(0, m.rnd(64)); if (m === A) note('DualSense: report cut off'); }
    if (SCENE && dir === 8 && (b[i + 6] & 127) === 0x11 && q0[0] === 0xa1) (m.signed ??= []).push([q0[2], Buffer.from(data.slice(0, len))]);
    const got = dir === 8 ? Math.min(len, data.length) : len; b[i] = got; b[i + 1] = b[i + 1] & 4 | (r === 0 ? 0x08 : r === 1 ? 0x40 : r === 2 ? 0xf0 : got < len ? 0x90 : 0); for (let k = 0; k < got && dir === 8; k++) b[i + 8 + k] = data[k];
    i += 8 + len + 3 & ~3; if (end) break;
  }
  return b;
}
function busRead(m, lines) {
  const k = m.k++, w = (a) => (a[2 * k] ?? 0) | (a[2 * k + 1] ?? 0) << 8;
  if (lines & 8) { // device part
    if (m.cmd === 0xb5) return 0x6110; if (m.cmd === 0xc0) { const v = m.irq; if (k) m.irq = 0; return k ? v >> 16 : v & 0xffff; }
    if (m.cmd >= 0x10 && m.cmd < 0x20) { if (!k) return m.out.length; const o = m.out, i = 2 * (k - 1); return (o[i] ?? 0) | (o[i + 1] ?? 0) << 8; }
    return m.cmd === 0x50 || m.cmd === 0xd0 ? (m.out.length === 8 ? 4 : 0) : m.rnd(64) & ~4;
  }
  if (m.cmd === 0x27) return m.noChip ? 0xffff : 0x6110; if (m.cmd === 0x24) return m.hostIrq;
  if (m.cmd === 0x2c) return m.block.length ? 0x20 : 0;
  if (m.cmd === 0x41) { if (!k) { m.reply = answer(m); m.block = []; } return w(m.reply); }
  if (m.cmd === 0x15) return k ? (m.hostIrq & 0x10 ? 1 : 0) : m.pad === 'none' ? 0x100 : 0x103;
  return m.rnd(65536);
}
function interrupt(m, vector) { const { c } = m, pc = c.pc; c.data[c.SP] = pc & 255; c.data[c.SP - 1] = pc >> 8; c.SP -= 2; c.data[0x5f] &= 0x7f; c.pc = vector / 2; const sp = c.SP; run(m, () => c.SP === sp + 2 && c.pc === pc); }
function run(m, stop) {
  const { c } = m;
  for (let n = 0; n < 4e6; n++) {
    const a = c.pc * 2, h = m.calls[a]; if (a === m.vm) m.vmSP = c.SP; else if (m.vmSP && c.SP > m.vmSP) m.vmSP = 0; // inside the script interpreter?
    if (h) { if (h === 'boot') return 'boot'; h(c); const sp = c.SP; c.pc = c.data[sp + 1] << 8 | c.data[sp + 2]; c.SP = sp + 2; }
    else if (m.jumps[a]) { c.pc = m.jumps[a] / 2; }
    else if (c.data[0x57] & 1 && (c.progMem[c.pc] & 0xfe0e) === 0x9004) { // LPM of a fuse, lock or signature byte
      const op = c.progMem[c.pc], z = c.data[30] | c.data[31] << 8; c.data[op >> 4 & 31] = z * 37 + c.data[0x57] & 255; if (op & 1) { c.data[30] = z + 1; c.data[31] = z + 1 >> 8; } c.data[0x57] = 0; c.pc++;
    } else { if (m.name === 'original') seen.add(c.pc); avrInstruction(c); c.tick(); if (m.loop && c.SP < m.minSP && c.data[0x5f] & 0x80) m.minSP = c.SP; }
    if (stop(c)) return 'ok';
  }
  // A random script may jump to itself for ever: on the device the watchdog ends it
  if (m.loop && m.vmSP) return 'watchdog';
  throw new Error(`${m.name}: no end, pc 0x${(c.pc * 2).toString(16)}`);
}
const WDR = 0x95a8, pass = (m) => { let moved = 0; return run(m, (c) => { const at = c.progMem[c.pc] === WDR && m.loop; if (at && moved) return true; moved = 1; return false; }); };
// Function pointers differ in value, they must name the same function
const FUNCTIONS = { parse_ps4: 0x2a84, parse_ps3: 0x2b0a, parse_x360: 0x2c0c, parse_xb1: 0x2d8c, pad_task_ps4: 0x9ca6, pad_task_ps3: 0xa052, pad_task_hid: 0x95ca, pad_task_xb1: 0xa4dc, pad_task_x360: 0xa9ec, pad_task_x360_wireless: 0xab90, pad_task_bluetooth: 0xc532 };
const POINTERS = [0x1e0, 0x54a], word = (m, a) => (m.c.data[a] | m.c.data[a + 1] << 8) * 2, toOriginal = new Map(Object.entries(FUNCTIONS).map(([k, a]) => { assert.ok(C.sym[k], k); return [C.sym[k], at(a)]; }));
for (let n = 0; n < 200; n++) { // crc32 is used only in authentication and Bluetooth, which the run below does not reach
  const len = n % 80, buf = Uint8Array.from({ length: len }, (_, i) => i * n * 31 + (n ^ i)), v = [[O, at(0x10cf0)], [C, C.sym.crc32]].map(([img, a]) => { const m = machine(img); m.c.data.set(buf, 0x600); const hi = m.call(a, [[24, 0x600], [22, len]]); return [m.c.data[22], m.c.data[23], hi]; });
  assert.deepEqual(v[1], v[0], `crc32, length ${len}`);
}
const RANGES = [[0x100, 0x17cd], [0x1d00, 0x1da6]], hex = (v) => '0x' + v.toString(16);
A.vm = at(0xd3ba); B.vm = C.sym.gpc_runtime_step; assert.ok(B.vm);
// Without an ISP1161 the firmware shows an error and stops
{ const seenEnd = [O, C].map((img, i) => { const m = setup(img, i ? 'C' : 'original', (i ? B : A).calls, (i ? B : A).jumps); m.noChip = true; m.c.reset(); m.c.data[0xe0] = 1; m.isr = A.isr; let k = 0; run(m, () => ++k > 3e5); for (let j = 0; j < 40; j++) { if (m.c.data[0x71] & 2) interrupt(m, m.isr.animation); let q = 0; run(m, () => ++q > 50); }
    return { ram: Buffer.from(m.c.data.subarray(0x100, 0x17cd)).toString('hex'), log: m.log.join(), ports: [0x2b, 0x2e, 0x31, 0x34, 0x71, 0x3d - 0x20, 0x60, 0xd8, 0xe0, 0xe2].map((a) => m.c.data[a]) }; });
  assert.deepEqual(seenEnd[1], seenEnd[0], 'start without an ISP1161'); }
let last = ''; const reached = {}, note = (k) => { reached[k] = (reached[k] ?? 0) + 1; };
function compare(n) {
  const x = A.log, y = B.log; for (let i = 0; i < Math.max(x.length, y.length); i++) if (x[i] !== y[i]) assert.fail(`pass ${n}, traffic item ${i}: original ${x.slice(Math.max(0, i - 6), i + 3)}, C ${y.slice(Math.max(0, i - 6), i + 3)}; ${last}`);
  for (const p of POINTERS) { const v = word(B, p); assert.equal(toOriginal.get(v) ?? v, word(A, p), `function pointer ${hex(p)}, pass ${n}`); }
  for (const [s, e] of RANGES) for (let i = s; i < e; i++) if (!POINTERS.includes(i) && !POINTERS.includes(i - 1) && A.c.data[i] !== B.c.data[i]) assert.fail(`pass ${n}, RAM ${hex(i)}: original ${A.c.data[i]}, C ${B.c.data[i]}; ${last}`);
  assert.equal(B.c.data[0x2e] & 0x38, A.c.data[0x2e] & 0x38, `LED of the device, pass ${n}; ${last}`); assert.deepEqual(B.ee, A.ee, `EEPROM, pass ${n}`); assert.equal(B.tick, A.tick, `clock reads, pass ${n}`); traffic += x.length; A.log = []; B.log = [];
}
let traffic = 0, passes = 0; const rnd = random(SEED), pick = (...a) => a[rnd(a.length)], both = (f) => { f(A); f(B); }, count = {};
const ee = Uint8Array.from({ length: 4096 }, () => 255); both((m) => { m.ee.set(ee); m.c.reset(); m.c.data.fill(0, 0x20); for (let i = 0x100; i < 0x2100; i++) m.c.data[i] = i * 7 & 255; });
const event = (name, f) => { count[name] = (count[name] ?? 0) + 1; last = name; both(f); };
for (let n = 0; n < PASSES; n++) {
  // Before the first pass with a pad the original reads the report through a null pointer, that is from its CPU registers
  if (!word(A, 0x499)) both((m) => { m.c.data[0x499] = 0x33; m.c.data[0x49a] = 4; });
  const [p, q] = [A, B].map(pass); if (A.c.data[0x12e] >= 0x26 && A.c.data[0x12e] < 0x2a) note('request to the pad behind a hub'); if (A.c.data[0x12e] === 11 && (!A.bt || A.c.data[0x203] === 1)) note(`pad ${A.pad} works`); if (A.c.data[0x159] > 3) note(`console ${A.c.data[0x158]} linked`); assert.equal(q, p, `pass ${n}: ${last}`); if (p === 'watchdog') { console.log(`pass ${n}: a script without end in both, the watchdog would reset the device`); break; } if (p === 'boot') break; compare(n);
  if (n < 3) continue;
  const dt = pick(1, 13, 26, 39, 40, 200); both((m) => { m.dt = dt; }); passes = n + 1;
  // After a hub is unplugged its flag stays set; a request of the console then makes the original build a transfer at the cleared pointer 0, over its CPU registers
  const enter = (m, v) => { if (!OURS && !word(m, 0x32f)) { m.c.data[0x32f] = 0x2f; m.c.data[0x330] = 2; } if (m.c.data[0x5f] & 0x80) interrupt(m, m.isr[v]); };
  if (SCENE) {
    if (n === 5) event(`plug ${SCENE}`, (m) => { m.pad = SCENE; m.bt = /bt/.test(SCENE) ? dongle(true, random(n), BT_DS[0]) : null; if (m.bt) m.ee[0x38] = 1; m.hostIrq = 0x10; enter(m, 'host'); });
    for (let i = 0; i < 5; i++) event('host frame', (m) => { m.hostIrq = 1; enter(m, 'host'); });
    const plays = A.c.data[0x12e] === 11 && (!A.bt || A.c.data[0x203] === 1); if (plays) both((m) => { m.c.data[0x158] = 3; if (m.c.data[0x159] < 4) m.c.data[0x159] = 4; });
    if (plays) { const r = A.c.data.subarray(0x15b, 0x15b + 64); if (r[5] !== 8 || r[6] || r[7] & 3) (A.buttons ??= new Set()).add(`${r[5]},${r[6]},${r[7] & 3}`); }
    event('console frame', (m) => { m.irq = 0x10; enter(m, 'console'); }); event('console reads', (m) => { m.irq = 0x600; enter(m, 'console'); });
    if (SCENE === 'hub late' || !/dualsense|edge|^real/.test(SCENE)) both((m) => { m.c.data[0x1e2 + 12] = 90; m.c.data[0x1e2 + 13] = 1; });
    if (n === PASSES - 400 && OURS) { event('unplug the hub', (m) => { m.pad = "none"; m.hub = null; m.bt = null; m.hostIrq = 0x10; enter(m, 'host'); }); A.gone = B.gone = true; }
    const k = n % 60, ask = (id, dir, len) => [dir, dir === 0xa1 ? 1 : 9, id, 3, 0, 0, len, 0], out = k === 0 ? ask(0xf0, 0x21, 64) : k === 1 ? Array.from({ length: 64 }, (_, i) => i * 3 + n & 255) : k === 20 ? ask(0xf2, 0xa1, 16) : k === 40 ? ask(0xf1, 0xa1, 64) : null;
    if (out && (plays || k === 1 || (OURS && n > 5))) event('console request', (m) => { m.out = out; m.irq = 0x100; enter(m, 'console'); });
    continue;
  }
  if (n === 5 || !rnd(900)) { const pad = OURS && rnd(2) ? (OURS ? pick('dualsense', 'bt dualsense', 'bt dualsense old', ...(OURS ? ['hub dualsense', 'hub bt dualsense', 'hub dualsense', 'hub bt dualsense', ...(OURS ? ['edge', 'bt edge', 'edge', 'bt edge', 'hub edge'] : [])] : [])) : 'dualsense') : rnd(4) ? pick(...Object.keys(PADS)) : pick('hub ps4', 'hub xb1', 'hub one'); event(`plug ${pad}`, (m) => { m.pad = pad; m.hub = null; m.bt = /^(hub )?bt/.test(pad) ? dongle(pad !== 'bt wii', random(n), { 'bt edge': 'DualSense Edge Wireless Controller', 'bt dualsense': BT_DS[0], 'hub bt dualsense': BT_DS[0], 'bt dualsense old': BT_DS[1] }[pad]) : null; if (m.bt) m.ee[0x38] = 1; m.hostIrq = 0x10; enter(m, 'host'); }); }
  for (let i = rnd(7); i--;) event('host frame', (m) => { m.hostIrq = 1; enter(m, 'host'); });
  if (!rnd(2)) event('console frame', (m) => { m.irq = 0x10; enter(m, 'console'); });
  if (!rnd(3)) { const out = pick(...SETUPS); event('console request', (m) => { m.out = out; m.irq = 0x100; enter(m, 'console'); }); }
  const irq0 = pick(0x200, 0x400, 0x600), irq1 = pick(0x800, 0x800, 0x100);
  if (!rnd(3)) event('console reads', (m) => { m.irq = irq0; enter(m, 'console'); });
  if (!rnd(9) && word(A, 0x1e0) && A.c.data[0x159] > 3) { const out = Array.from({ length: pick(32, 48, 64, 5) }, () => rnd(256)); if (rnd(2)) out[0] = pick(0, 1, 5, 7, 9, 0x20);
    if (rnd(3)) { const v = () => rnd(4) ? rnd(256) : 0, valid = { 1: [1, 1, v(), rnd(2), v(), v(), ...Array(43).fill(0)], 2: rnd(4) ? [0, 8, 0, v(), v(), 0, 0, 0] : [1, 3, rnd(16)], 3: [5, 255, 0, 0, v(), v(), v(), v(), v(), ...Array(23).fill(0)], 4: [9, 0, rnd(256), 9, 0, 15, v(), v(), v(), v(), 255, 0, 0] }[A.c.data[0x158]]; if (valid) out.splice(0, 64, ...valid); }
    event('console output', (m) => { m.out = out; m.irq = irq1; enter(m, 'console'); }); }
  if (!rnd(400)) { const irq = pick(1, 0x20); event('console reset', (m) => { m.irq = irq; enter(m, 'console'); }); }
  for (const v of ['button', 'animation']) if (!rnd(9)) event(v, (m) => enter(m, v));
  if (!rnd(9)) { const irq = pick(4, 4, 4, 8), vbus = rnd(9) ? 0 : 1, power = rnd(2); event('PC bus', (m) => { m.c.data[0xe1] = irq; m.c.data[0xda] = vbus; m.c.data[0xd9] = power; enter(m, 'gen'); }); }
  if (!rnd(6)) { const s = pick([0x80, 6, 0, 1, 0, 0, 18, 0], [0x80, 6, 0, 2, 0, 0, 255, 0], [0x81, 6, 0, 0x22, 0, 0, 64, 0], [0x80, 6, 1, 3, 9, 4, 255, 0], [0, 9, 1, 0, 0, 0, 0, 0], [0, 9, 1, 0, 0, 0, 0, 0], [0, 5, rnd(128), 0, 0, 0, 0, 0], [2, 1, 0, 0, 0x81, 0, 0, 0], [0x82, 0, 0, 0, 1, 0, 2, 0], [0x80, 8, 0, 0, 0, 0, 1, 0], [0x21, 9, 0, 2, 0, 0, 64, 0], [rnd(256), rnd(12), 0, rnd(4), 0, 0, 8, 0]);
    event('setup', (m) => { m.setup = [...s]; m.data0 = s[0] === 0x21 && s[1] === 9; /* SET_REPORT: the host sends its data */ if (m.c.data[0x5f] & 0x80) interrupt(m, m.isr.com); m.setup = []; }); }
  if (!rnd(4)) { const d = Array.from({ length: 64 }, () => rnd(3) ? 0 : rnd(256)); d[0] = pick(1, 2, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 0xe0, 0xe1, 0xf0, 0xf1, 0xfe, 3); d[1] = rnd(61); d[2] = 0; d[3] = 1; event(`command ${d[0].toString(16)}`, (m) => { m.packet = [...d]; }); }
  if (!rnd(200)) { // a device in the middle of its work
    const v = [[0x158, 1 + rnd(4)], [0x159, 4 + rnd(2)], [0x107, 0], [0x15a, rnd(2)], ...Array.from({ length: 51 }, (_, i) => [0x433 + i, rnd(3) ? 0 : rnd(256)])];
    event('state', (m) => { for (const [a, x] of v) m.c.data[a] = x; });
  }
}
if (SCENE && /only/.test(SCENE)) { assert.ok(reached[`pad ${SCENE} works`] > 1000, `one device in a hub: ${JSON.stringify(reached)}`); assert.equal(A.c.data[0x1d38], 0); console.log(`OK ${SCENE}: works, ${reached[`pad ${SCENE} works`]} passes`); }
else if (SCENE) { // every answer of the DualShock 4 reached the console, and the buttons of the DualSense do as well
  const sent = Buffer.from(A.toConsole), ids = [0xf1, 0xf2].map((id) => (A.signed ?? []).filter(([x]) => x === id)); ids.forEach((v, i) => { assert.ok(v.length > 5, `0xf${i + 1} asked ${v.length} times`); });
  const missing = A.signed.slice(0, -2).filter(([, v]) => !sent.includes(v)); assert.equal(missing.length, 0, `${missing.length} of ${A.signed.length} answers did not reach the console`);
  assert.ok(A.buttons?.size >= 18, `buttons on the PS4: ${A.buttons?.size}`); console.log(`OK ${SCENE} on a PS4: ${A.signed.length} answers of the DualShock 4 passed on, ${A.buttons.size} button states of the DualSense`);
}
const cov = coverage(seen, [[at(0x1594), at(0x10d8e)]], VERSION);
console.log(`OK whole firmware v${VERSION}: ${passes} passes of the main loop identical, ${traffic} traffic items; C image ${C.fw.length} bytes; ${cov.percent}% of the original instructions executed; lowest stack: original ${hex(A.minSP)}, C ${hex(B.minSP)}; ${Object.entries(reached).map(([k, v]) => `${k} ${v}`).join(', ')}; events: ${Object.entries(count).map(([k, v]) => `${k} ${v}`).join(', ')}`);
