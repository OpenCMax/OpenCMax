// Differential test of controller_io.c with controller_pipeline.c and controller_feedback.c: whole functions of the
// original image, all of RAM compared (see combined_image.mjs). args: <avr8js package> <avr-gcc bin dir>
import assert from 'node:assert/strict';
import { build, coverage, machine, random } from './combined_image.mjs';
const RAM = { pad_type_usb: 0x4f9, pad_type_wireless: 0x4fa, wii_extension: 0x4fb, pad_changed: 0x4fe, pad_reports: 0x433, report_cur: 0x499, report_next: 0x49b, hid_fields: 0x507, accel_calibrated: 0x531, accel_cal: 0x532, idle: 0x132, idle_minutes: 0x14f,
  fb: 0x138, feedback_state: 0x1e2, led_brightness: 0x150, last_rumble: 0x4ff, desc: 0x49d, console_type: 0x158, link_state: 0x159, crc_throttle: 0x107, report: 0x15b, report_len: 0x19b, report_ready: 0x19c, shown_battery: 0x11e, guide_sent: 0x11d, xb1_sequence: 0x1da1 };
const img = build(['controller_io.c', 'controller_pipeline.c', 'controller_feedback.c'], RAM, { usb_host_queue: 0x77b4 }), s = img.sym, A = machine(img), B = machine(img), rnd = random(9), seen = new Set(), hits = {};
const byte = () => rnd(256), pick = (...a) => a[rnd(a.length)], arr = (n, f = byte) => Array.from({ length: n }, f), w = (v) => [v & 255, v >> 8 & 255], IO = 0x1b00;
function same(name, a, regs, st, result) {
  const hooks = new Map([[0x77b4, (c, m) => { m.log.push(c.data[24], c.data[22], c.data[20], c.data[21], c.data[18]); return st.ret; }]]);
  const [x, y] = [A, B].map((m, k) => { const { c } = m; c.reset(); c.data.fill(0, 0x20); c.data.set(st.ram, 0x100); m.log = []; const r = m.call(k ? s[name] : a, regs, hooks, k ? undefined : (q) => { seen.add(q.pc); }); return { r: r & 255, log: m.log, ram: c.data.slice(0x100, 0x1f00) }; });
  const id = `${name} ${st.note}`; for (let i = 0; i < 0x1e00; i++) if (x.ram[i] !== y.ram[i]) assert.fail(`RAM 0x${(i + 256).toString(16)}: original ${x.ram[i]}, C ${y.ram[i]}; ${id}`);
  assert.deepEqual(y.log, x.log, id); if (result) assert.equal(y.r, x.r, id); hits[name] = (hits[name] ?? 0) + 1;
}
const PADS = [[7, 0], [0, 5], [2, 0], [0, 1], [8, 0], [3, 0], [4, 3], [5, 2], [5, 2], [5, 2], [5, 4], [5, 4], [6, 0], [0, 0], [1, 0]];
const HATS = [0, 0x0f, 0xf0]; // the parser gives a hat to all four directions
function state() {
  const ram = new Uint8Array(0x1e00), set = (a, ...v) => v.forEach((x, i) => { ram[a - 0x100 + i] = x; }), [u, b] = PADS[rnd(PADS.length)];
  set(0x433, ...arr(102)); if (b === 4) for (const o of [0x433, 0x466]) for (const i of [3, 5, 7, 9]) ram[o - 0x100 + i] &= 15; // 12-bit sticks
  set(0x499, ...pick([0, 0], [0x33, 4], [0x66, 4]), ...pick([0, 0], [0x33, 4], [0x66, 4])); set(0x49d, ...arr(64)); set(0x4f9, u, b, rnd(3)); set(0x4fe, rnd(8) ? 0 : 1); set(0x4ff, ...arr(4));
  for (let i = 0; i < 21; i++) set(0x507 + 2 * i, rnd(50), i > 8 && i < 13 ? pick(255, 255, 1 << rnd(8), 0) : pick(255, 1 << rnd(8), 1 << rnd(8), 0)); { const h = pick(...HATS), o = rnd(50); if (h) for (let i = 13; i < 17; i++) set(0x507 + 2 * i, o, h); }
  set(0x531, rnd(2)); for (let i = 0; i < 6; i++) set(0x532 + 4 * i, ...w(400 + rnd(224)), ...w((20 + rnd(200)) * (rnd(2) ? 1 : -1)));
  set(0x132, ...arr(2), ...w(pick(0, 15000, 15524, 15525, 60000)), pick(0, 1, 58, 59), pick(0, 4, 5, 9)); set(0x14f, pick(0, 5, 10)); set(0x138, 0xe2, 1); set(0x150, pick(1, 64, 255)); set(0x1e2, rnd(2), ...arr(5), ...arr(4, () => pick(0, 0, 1, 2, 3)), rnd(2), rnd(4) ? 0 : 1, ...arr(4, () => pick(0, byte())), rnd(2), pick(100, 135));
  if (rnd(2)) set(0x4ff, ...ram.slice(0xee, 0xf2)); set(0x158, pick(1, 2, 3, 4, 4, 0, 5), pick(4, 4, 4, 5, 3)); set(0x107, rnd(2) ? 0 : pick(1, 2, 14, 15, 5, 255)); set(0x15b, ...arr(64), byte(), rnd(8) ? 0 : 1); set(0x11d, pick(0, 100)); set(0x11e, 0xa3, 5); set(0x5a3, byte(), rnd(11), rnd(2)); set(0x1da1, pick(byte(), 255, 254));
  set(IO, ...arr(148)); const held = !rnd(3); for (let i = 0; i < 21; i++) if (held) set(IO + 4 * i, 1); else if (rnd(3)) set(IO + 4 * i, 0); if (rnd(2)) for (let i = 0; i < 102; i++) if (rnd(6)) ram[0x333 + i] = 0;
  return { ram, set, get: (a) => ram[a - 0x100], ret: rnd(2), note: `pads ${u} ${b} ext ${ram[0x3fb]}` };
}
const N = 9000;
for (let n = 0; n < N; n++) {
  { const st = state(); same('read_controller', 0x55f8, [[24, IO], [22, rnd(65536)]], st); }
  { const st = state(), v = arr(37, () => rnd(3) ? rnd(201) - 100 : 0); if (rnd(2)) v[0] = pick(0, 100); if (!st.get(0x499) && !st.get(0x49a)) st.set(0x499, 0x33, 4); v.forEach((x, i) => { st.set(0x6a7 + 4 * i, x); st.set(0x173d + 2 * i, ...w(0x6a7 + 4 * i)); }); if (rnd(2)) st.set(0x6a7 + 4 * 29 + 2, 255, 255); st.note += ` console ${st.get(0x158)} cells ${v}`;
    same('build_console_report', 0x3254, [[24, 0x173d]], st); }
  same('rumble_scaled', 0x43be, [[24, rnd(4)]], state(), 1);
  { const st = state(); for (const [f, a, r] of [['ps4_send_output', 0x9bf2, 1], ['ps3_build_output', 0x9f04], ['x360_build_led', 0xa886], ['x360_send_rumble', 0xa938, 1], ['xb1_send_rumble', 0xa43a, 1]]) same(f, a, [], st, r); }
}
const cov = coverage(seen, [[0x3254, 0x4324], [0x43be, 0x43fa], [0x55f8, 0x75a6], [0x99f0, 0x9a84], [0x9bf2, 0x9ca6], [0x9f04, 0xa052], [0xa43a, 0xa4dc], [0xa886, 0xa9ec]]);
console.log(`OK ${Object.entries(hits).map(([k, v]) => `${k} ${v}`).join(', ')}; C size ${img.code.length} bytes; original instructions executed ${cov.percent}%, not executed: ${cov.gaps.join(' ')}`);
