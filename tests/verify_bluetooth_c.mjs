// Differential test of bluetooth.c against the original image (see combined_image.mjs). args: <avr8js package> <avr-gcc bin dir>
import assert from 'node:assert/strict';
import { build, coverage, machine, random } from './combined_image.mjs';
const RAM = { ep: 0x207, acl_buf: 0x49d, l2cap: 0x1f4, bt: 0x596, l2cap_state: 0x122, hci_state: 0x124, relay_divider: 0x120, channel: 0x121, sdp_transaction: 0x123, rumble_hold: 0x12f, rumble_mode: 0x130,
  host_delay: 0x4f7, pad_type_wireless: 0x4fa, wii_extension: 0x4fb, last_rumble: 0x4ff, battery: 0x5a3, fb: 0x138, led_brightness: 0x150, options: 0x152, relay: 0x54c, accel_calibrated: 0x531, accel_cal: 0x532,
  pad_reports: 0x433, report_cur: 0x499, report_next: 0x49b };
const FN = { usb_host_queue: 0x77b4, usb_host_control: 0x79fa, pad_report_reset: 0x75a6, auth_relay_pump: 0x97ac, ps3_store_calibration: 0x9e76, feedback_resend: 0x4324, rumble_scaled: 0x43be, get_console_type: 0x321a,
  console_connect: 0x2f24, crc32: 0x10cf0, load_discovery: 0x10562, load_bt_rumble: 0x10780, update_host_address: 0x1066e, load_host_address: 0x10690 };
const img = build(['bluetooth.c'], RAM, FN), s = img.sym, A = machine(img), B = machine(img), rnd = random(3), seen = new Set(), hits = new Map();
const byte = () => rnd(256), pick = (...a) => a[rnd(a.length)], arr = (n, f = byte) => Array.from({ length: n }, f);
const HOOK = new Map([[0x2f24, (c, m) => { m.log.push('connect'); }]]);
function compare(name, a, b, regs, st, retMask = 0) {
  const [x, y] = [A, B].map((m, k) => {
    const { c } = m; c.reset(); c.data.fill(0, 0x100); c.data.set(st.ram, 0x100); m.ee.set(st.ee); m.log = []; let r;
    try { r = m.call(k ? b : a, regs, HOOK, k ? undefined : (q) => { seen.add(q.pc); }) & retMask; } catch (e) { throw new Error(`${k ? 'C' : 'original'} ${name}: ${st.note}: ${e.message}`); }
    return { r, log: m.log, ram: c.data.slice(0x100, 0x1f00), ee: m.ee.slice() };
  });
  const i = x.ram.findIndex((v, n) => v !== y.ram[n]); assert.ok(i < 0, `RAM 0x${(i + 256).toString(16)}: original ${x.ram[i]}, C ${y.ram[i]}; ${name}: ${st.note}`);
  assert.equal(y.r, x.r, `result ${name} ${st.note}`); assert.deepEqual(y.log, x.log); assert.deepEqual(y.ee, x.ee); hits.set(name, (hits.get(name) ?? 0) + 1);
}
const PEER = [1, 2, 3, 4, 5, 6];
function state() {
  const ram = new Uint8Array(0x1e00), set = (a, ...v) => v.forEach((x, i) => { ram[a - 0x100 + i] = x; });
  set(0x433, ...arr(102)); set(0x49d, ...arr(88)); set(0x49f, rnd(130), 0, rnd(130), 0); set(0x1e2, ...arr(18, () => pick(0, 0, 1, 2, 3, byte())));
  if (rnd(3)) set(0x1e2, 0);
  for (let n = 0; n < 4; n++) set(0x207 + 10 * n, n << 4, 64, 1, 8, pick(0, 4), rnd(6) ? 0 : 1, 0, 0x33, 3, pick(0, 0, 0, 1, 2));
  const used = pick(0, 0, 0, 64, 200); set(0x32e, used, 0x2f + used & 255, 2 + (0x2f + used >> 8), 0x32, 2); set(0x499, ...pick([0, 0], [0x33, 4], [0x66, 4]), ...pick([0, 0], [0x33, 4], [0x66, 4]));
  set(0x1f4, 0x50, 0, ...pick([0, 0], [0x41, 0]), 0x60, 0, ...pick([0, 0], [0x42, 0]), 0x61, 0, ...pick([0, 0], [0x43, 1]), 0, 0, pick(1, 255, 7), pick(1, 1, 1, 6, 7, 8), 0, 0, pick(0, 2, 255));
  set(0x120, rnd(4), rnd(3), 1, byte(), 1); set(0x12f, rnd(4), rnd(4)); set(0x138, 0xe2, 1); set(0x150, pick(1, 64, 255)); set(0x152, pick(0, 0, 8, 255)); set(0x158, 1 + rnd(4), rnd(8));
  set(0x4f6, 1, rnd(3), 4, 5, pick(0, 1, 1, 2, 2, 4, 5, 5), rnd(3)); set(0x4ff, ...(rnd(2) ? ram.slice(0xee, 0xf0) : arr(2))); set(0x503, rnd(5)); set(0x54c, pick(0, 1, 1, 2, 4, 5), pick(0x21, 0xa1), 1); set(0x553, pick(16, 64, 4), 0); set(0x555, ...arr(64));
  set(0x596, rnd(2), rnd(2), rnd(3) ? 1 : 0, pick(0, 0, 1, 2, 255), 0x2a, 0x20, ...(rnd(4) ? PEER : [0, 0, 0, 0, 0, 0]), rnd(6) ? 0 : pick(1, 16, 200)); set(0x5a3, rnd(3) ? byte() : 0, rnd(11));
  const ee = Uint8Array.from({ length: 4096 }, byte); ee[0x38] = rnd(2); ee[0x58] = rnd(5); if (rnd(3) === 0) ee.fill(255, 0x49, 0x4f);
  return { ram, set, get: (a) => ram[a - 0x100], ee, note: '' };
}
// L2CAP payloads: [cid, data]
const w = (v) => [v & 255, v >> 8 & 255], cid = () => w(pick(0x50, 0x60, 0x61, 0x41, 0x11, 0x13, 1));
const L2 = [
  () => { const o = arr(rnd(12)), c = pick(2, 3, 4, 4, 5, 6, 7, 1, 8), d = [...cid(), ...pick(cid(), w(0)), ...(c === 3 ? [pick(0, 0, 1), 0, 0, 0] : o)]; return [1, [c, byte(), ...w(d.length), ...d]]; },
  () => [0x61, [0xa1, 0x11, 0xc0, 0, ...arr(74)]], () => [0x61, [0xa1, 1, rnd(5) ? 0 : 1, ...arr(47)]], () => [0x61, [0xa1, 0x34, ...arr(21)]], () => [0x61, [0xa1, 0x37, ...arr(21)]], () => [0x61, [0xa1, 0x20, 0, 0, pick(0, 2, 0x12), 0, 0, pick(140, 141, byte())]],
  () => [0x61, [0xa1, 0x21, 0, 0, 0, 0, pick(0x16, 0x20, 0xfa, 0xfa, 0xfa, 1), ...pick([255, 255, 255, 255, 255, 255], [0, 0, 0xa4, 0x20, pick(0, 1, 2), pick(0, 1, 0x20, 5)], [255, 255, 255, 255, 255, 0], arr(6)), ...arr(10)]],
  () => [0x61, [0xa1, 0x22, 0, 0, pick(0x13, 0x1a, 0x11), pick(0, 0, 3)]], () => [0x60, [pick(0, 0, 0, 1, 3)]], () => [0x60, [0xa3, pick(0xef, 0xef, 8), pick(0xef, 0xef, 1), ...arr(63)]],
  () => { const t = pick([0, 0, 0], [2, 0, 9], [2, 5, 0]); return [0x50, [pick(7, 7, 7, 1, 3), 0, 0, 0, 20, ...arr(16), ...t]]; }, () => [pick(0x61, 0x99), arr(rnd(40))] ];
const acl = (hi, data) => [0x2a, hi, ...w(data.length), ...data];
const EV = [() => [1, 1, pick(0, 0, 1)], () => [2, 15, 1, ...arr(6), 1, 0, pick(0, 0, 0, 1), pick(4, 8, 8, 1), pick(0x25, 0x25, 5, 1)], () => [3, 11, pick(0, 0, 0, 4), 0x2a, 0, ...pick(PEER, PEER, PEER, arr(6)), 1, 0], () => [4, 10, ...arr(6), 4, 5, 0, 1], () => [5, 4, 0, 0x2a, 0], () => [6, 3, pick(0, 0, 1), 0x2a, 0],
  () => [7, 255, 0, ...PEER, ...Buffer.from(pick('PLAYSTA', 'Navigat', 'Nintend', 'Wireles', 'Nintenx', 'PLAYSTB', 'Wirelex', 'Navigax', 'Keyboar'))], () => [22, 6, ...PEER], () => [23, 6, ...PEER], () => [14, 4, 1, ...w(pick(0xc03, 0x1009, 0xc24, 0xc1a, 0xc1a, 0x1234)), 0, ...arr(6)], () => [15, 4, pick(0, 1), 1, 0, 0], () => [pick(0, 9, 24, 16), ...arr(5)]];
const NAMES = ['s Controller\0\0\0\0', 'o RVL-CNT-01-TR\0', 'o RVL-CNT-01-UC\0', 'o RVL-CNT-01\0\0\0\0', 'o RVL-CNT-01-TX\0', 's Cable'];
const reply = (st, n, data, actual = data.length) => { st.set(0x333, actual, 0, 64, n << 4, data.length, 8, 1, 0, ...data); st.set(0x210 + 10 * n, 2); };
const N = 12000;
for (let n = 0; n < N; n++) {
  { const st = state(), [c, d] = L2[rnd(L2.length)](); if (c === 0x61 && rnd(5)) { const id = d[1]; st.set(0x4fa, id === 0x11 ? 5 : id === 1 ? 1 : pick(2, 4)); } if ((c === 0x50 || c === 0x60) && rnd(3)) st.set(0x4fa, pick(1, 1, 5)); // one received packet, whole, split over USB transfers or fragmented
    let p = acl(0x20, [...w(d.length), ...w(c), ...d]); const mode = rnd(8);
    if (mode === 0 && p.length > 20) { const k = 8 + rnd(p.length - 8); st.set(0x49d, ...p.slice(0, Math.min(k, 88))); st.set(0x204, ...w(p.length - k)); p = p.slice(k); }
    else if (mode === 1 && d.length > 6) { const k = 1 + rnd(d.length - 1); st.set(0x49d, ...acl(0x20, [...w(d.length), ...w(c), ...d.slice(0, k)])); p = acl(0x10, d.slice(k, k + pick(64, 5))); }
    else if (mode === 2) { const l = rnd(2) ? d : arr(76 + rnd(10)); p = acl(0x20, [...w(l.length + 9), ...w(c), ...l]); if (rnd(2)) p[2] += 40; } else if (mode === 3 && !rnd(3)) p[0] ^= 1; else if (mode === 4 && !rnd(3)) st.set(0x204, 5, 0); else if (mode === 5 && !rnd(3)) p[1] = pick(0x10, 0x30);
    const actual = rnd(12) ? Math.min(p.length, mode === 6 ? 1 + rnd(p.length) : 255) : 0; reply(st, 2, p, actual); if (n & 1 && rnd(3)) st.set(0x203, 1);
    st.note = `cid ${c.toString(16)} mode ${mode} type ${st.get(0x4fa)} step ${st.get(0x203)} data ${Buffer.from(d).toString('hex').slice(0, 60)}`; compare('l2cap receive', 0xb4b6, s.l2cap_task, [[24, 0]], st, 255); }
  { const st = state(), l = pick(rnd(34), rnd(34), 255); st.set(0x122, l); st.note = `state ${l} type ${st.get(0x4fa)}`; compare('l2cap states', 0xb4b6, s.l2cap_task, [[24, rnd(15) ? 0 : 1]], st, 255); }
  for (let k = 0; k < 2; k++) { const st = state(), h = k ? 1 : pick(rnd(16), rnd(16), 99), name = k && rnd(4) === 0; st.set(0x124, h); if (k) st.set(0x599, pick(0, 5)); if (rnd(3)) st.set(0x596, 0, 0);
    if (name) { st.set(0x5a2, pick(241, 16, 10)); if (rnd(4)) st.set(0x4fa, 0); reply(st, 1, [...Buffer.from(pick(...NAMES))]); } else if (k || h === 99) { const e = EV[rnd(EV.length)](); while (e.length < 16) e.push(0); reply(st, 1, e, rnd(15) ? 16 : 0); if (rnd(5)) st.set(0x5a2, 0); }
    else if (rnd(2)) { st.set(0x503, 3); st.set(0x12b, 4); st.set(0x333, 0, rnd(6) ? 0 : 0x50); st.set(0x210, 2); st.set(0x20e, 0x33, 3); }
    st.note = `hci ${h} type ${st.get(0x4fa)} event ${Buffer.from(st.ram.slice(0x23b, 0x24b)).toString('hex')}`; compare(k ? 'hci events' : 'hci states', 0xc532, s.pad_task_bluetooth, [[24, rnd(20) ? 0 : 1]], st); }
  { const st = state(); for (const [f, a] of [['bt_ps4_output', 0xaf78], ['bt_ps3_output', 0xb0c8], ['bt_wii_output', 0xb2e0]]) compare(f, a, s[f], [], st, 255); compare('wii_store_calibration', 0xb384, s.wii_store_calibration, [[24, 0x433], [22, rnd(2)]], st); }
}
const cov = coverage(seen, [[0xadb8, 0xce58]]);
console.log(`OK ${[...hits].map(([k, v]) => `${k} ${v}`).join(', ')}; C size ${img.code.length} bytes; original instructions executed ${cov.percent}%, not executed: ${cov.gaps.join(' ')}`);
