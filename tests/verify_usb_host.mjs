// Differential test of usb_host.c and hid_descriptor.c against the original image (see combined_image.mjs).
// args: <avr8js package> <avr-gcc bin dir>
import assert from 'node:assert/strict';
import { build, bus, coverage, machine, random } from './combined_image.mjs';
const RAM = { host_memory: 0x207, max_packet_unused: 0x206, ep: 0x207, tx: 0x22f, tx_len: 0x32e, tx_ptr: 0x32f, tx_last: 0x331, rx: 0x333, sent_len: 0x432, pad_reports: 0x433, xb1_guide: 0x498, report_cur: 0x499, report_next: 0x49b, desc: 0x49d,
  hub_address_unused: 0x4f4, low_speed: 0x4f5, address: 0x4f6, host_delay: 0x4f7, ep_count: 0x4f8, pad_type_usb: 0x4f9, pad_type_wireless: 0x4fa, wii_extension: 0x4fb, pad_vid: 0x4fc, pad_changed: 0x4fe,
  last_rumble: 0x4ff, ctl_state: 0x503, hid_map: 0x504, pad_task: 0x54a, relay: 0x54c, battery: 0x5a3, x360w_state: 0x125, x360_state: 0x126, xb1_state: 0x127, hid_state: 0x128, ps3_state: 0x129, ps4_state: 0x12a,
  ctl_next: 0x12b, ctl_stage: 0x12c, transfer_busy: 0x12d, host_state: 0x12e, ps3_pairing: 0x131, fb: 0x138, options: 0x152, console_type: 0x158, config_interfaces: 0x1da2, pad_pid: 0x1d02, req: 0x1d30, hub: 0x1d38 };
const FN = { isp_write_cmd_data16: 0x2102, isp_write_cmd_data32: 0x219c, isp_read_data16: 0x2080, isp_read_data32: 0x20c2, isp_read_block: 0x22f0, isp_write_block: 0x2344, console_connect: 0x2f24, link_status: 0x31f0,
  get_console_type: 0x321a, feedback_resend: 0x4324, console_send_raw: 0x4352, ep0_send: 0x4426, ps4_send_output: 0x9bf2, ps3_store_calibration: 0x9e76, ps3_build_output: 0x9f04, xb1_send_rumble: 0xa43a,
  x360_build_led: 0xa886, x360_send_rumble: 0xa938, pad_task_bluetooth: 0xc532, host_address_matches: 0x10604, load_host_address: 0x10690, load_ps3_auto_pair: 0x106e8, delay_ticks: 0xce7e, device_identity_check: 0x1f100 };
const img = build(['usb_host.c', 'hid_descriptor.c'], RAM, FN), s = img.sym, A = machine(img), B = machine(img), rnd = random(7); bus(A); bus(B);
const byte = () => rnd(256), pick = (...a) => a[rnd(a.length)], arr = (n, f = byte) => Array.from({ length: n }, f), seen = new Set(), hits = new Map();
const TASKS = { pad_task_ps4: 0x9ca6, pad_task_ps3: 0xa052, pad_task_hid: 0x95ca, pad_task_xb1: 0xa4dc, pad_task_x360: 0xa9ec, pad_task_x360_wireless: 0xab90, pad_task_bluetooth: 0xc532 }, tn = Object.keys(TASKS);
const addr = (n, k) => (k ? s[n] ?? FN[n] : TASKS[n]);
const HOOK = new Map([[0x2f24, (c, m) => { m.log.push('connect'); }], [0xc532, (c, m) => { m.log.push('bluetooth', c.data[24]); }], [0xce7e, (c, m) => { m.log.push('delay', c.data[24]); if (m.log.length > m.pairAfter) c.data[0x131] = m.pairResult; }],
  [0x4426, (c, m) => { m.log.push('ep0', ...c.data.slice(18, 25)); }], [0x1f100, () => {}]]);
function compare(name, a, b, regs, st, retMask = 0) {
  const [x, y] = [A, B].map((m, k) => {
    const { c } = m; c.reset(); c.data.fill(0, 0x100); c.data.set(st.ram, 0x100); m.ee.set(st.ee); m.log = []; m.rx = [...st.rx]; m.pin = 0; m.pairAfter = st.pairAfter; m.pairResult = st.pairResult;
    c.data[0x2b] = 0xf0; c.data[0x2e] = 0xc3; c.data[0x31] = 0xff; if (st.task) m.w(0x54a, addr(st.task, k) / 2);
    // the original inlines its chip identity check at 0x802c..0x8300; it is skipped, not executed
    let r; try { r = m.call(k ? b : a, regs, HOOK, k ? undefined : (q) => { if (q.pc === 0x802c / 2) q.pc = 0x8300 / 2; seen.add(q.pc); }) & retMask; } catch (e) { throw new Error(`${k ? 'C' : 'original'} ${name}: ${st.note ?? ''}: ${e.message}`); }
    const p = c.dataView.getUint16(0x54a, true) * 2; m.w(0x54a, 0);
    return { r, log: m.log, task: p && tn.find((n) => addr(n, k) === p), portf: c.data[0x31], ram: c.data.slice(0x100, 0x1f00), ee: m.ee.slice() };
  });
  const info = `${name}: ${st.note ?? ''}`, d = x.log.findIndex((v, i) => v !== y.log[i]);
  assert.ok(d < 0 && x.log.length === y.log.length, `bus/calls ${info}\n original ${x.log.slice(Math.max(0, d - 5), d + 15)}\n C        ${y.log.slice(Math.max(0, d - 5), d + 15)} (${x.log.length}/${y.log.length})`);
  const i = x.ram.findIndex((v, n) => v !== y.ram[n]); assert.ok(i < 0, `RAM 0x${(i + 256).toString(16)}: original ${x.ram[i]}, C ${y.ram[i]}; ${info}`);
  assert.equal(y.r, x.r, `result ${info}`); assert.equal(y.task, x.task, `driver ${info}`); assert.equal(y.portf, x.portf); assert.deepEqual(y.ee, x.ee); hits.set(name, (hits.get(name) ?? 0) + 1); return x;
}
const VID = [[0x4c, 5, 0xc4, 5], [0x4c, 5, 0x68, 2], [0x4c, 5, 0xcc, 9], [0x0d, 0x0f, 0x55, 0], [0x6b, 0x14, 1, 0x0d], [0x5e, 4, 0x8e, 2], [0x5e, 4, 0xea, 2]];
const CLS = [[0xff, 0x5d, 1], [0xff, 0x5d, 0x81], [3, 0, 0], [0xff, 0x47, 0xd0], [0xff, 1, 1], [0, 0, 0], [0xe0, 1, 1]];
function state() {
  const ram = new Uint8Array(0x1e00), set = (a, ...v) => v.forEach((x, i) => { ram[a - 0x100 + i] = x; });
  if (rnd(2)) set(0x207, ...arr(0x3a5)); if (rnd(2)) set(0x1d30, ...arr(0x70)); set(0x1e2, ...arr(18, () => (rnd(3) ? 0 : byte())));
  for (let n = 0; n < 4; n++) set(0x207 + 10 * n, n << 4, pick(8, 16, 64), 1, pick(0, 4, 8), pick(0, 4), rnd(3) ? 0 : 1, rnd(5), 0x33, 3, pick(0, 0, 1, 2, 2));
  set(0x32e, pick(0, 0, 0, 16, 200)); set(0x32f, 0x2f + ram[0x22e], 2); set(0x331, 0x32, 2); set(0x432, 0); set(0x499, ...pick([0, 0], [0x33, 4], [0x66, 4])); set(0x49b, ...pick([0, 0], [0x33, 4], [0x66, 4])); set(0x498, rnd(2));
  set(0x4f4, 0, pick(0, 4), pick(0, 1, 0x10), pick(0, 0, 1, 5), rnd(5), rnd(10), rnd(7), rnd(3), ...pick(...VID).slice(0, 2), rnd(2)); set(0x503, rnd(5)); set(0x504, byte(), rnd(3) ? 0 : 1, pick(0, 1, 2));
  set(0x54c, pick(0, 1, 2, 4), byte(), rnd(65)); set(0x553, rnd(65), 0); set(0x5a3, byte(), rnd(11), 0, 0); set(0x125, rnd(4), rnd(4), rnd(22), pick(0, 1, 1, 3), rnd(13), pick(0, 1, 1, 2, 3, 99, 7), rnd(5), 1 + rnd(3), rnd(3), 0); set(0x131, rnd(3)); set(0x138, 0xe2, 1);
  set(0x152, rnd(4)); set(0x157, 0, 1 + rnd(4), rnd(8), rnd(2)); set(0x19c, rnd(2)); set(0x1d38, rnd(2), 4, 1, rnd(5), rnd(5), rnd(5), rnd(9), pick(0, rnd(9))); set(0x1d8f, 64, 8, 64, pick(0, 0x55), pick(0, 5, 100)); set(0x1da2, pick(1, 2)); set(0x1d02, pick(0xea, 0x8e), 2);
  return { ram, set, get: (a) => ram[a - 0x100], ee: Uint8Array.from({ length: 4096 }, byte), rx: [], pairAfter: rnd(20), pairResult: pick(0, 2, 1), task: tn[rnd(7)] };
}
// a reply block as the ISP1161A1 returns it
const PKT = [() => [1, ...arr(63)], () => [1, 0, ...arr(47)], () => [0, 20, ...arr(18)], () => [0, 1 | byte() & 0xf0, 0, byte(), byte(), ...arr(24)], () => [8, pick(0, 0x80)], () => [7, pick(0x20, 0x30, 0), byte(), 2, byte(), 0x5b], () => [0x20, pick(0, 0, 1), byte(), pick(0x0e, 0x1d, 0x2c), ...arr(48)], () => [2, 0x20, byte(), 28, ...arr(28)], () => arr(rnd(65))];
const ptd = (n, dir, cc, data, last, actual = data.length) => { const p = [actual, cc | pick(0, 4), 64, n << 4 | (last ? 8 : 0), data.length, dir, 1, 0, ...data]; while (p.length & 3) p.push(0); return p; };
const CC = () => pick(0, 0, 0, 0x90, 0x40, 0x50, 8, 8), w16 = (b) => { const w = []; for (let i = 0; i < b.length; i += 2) w.push(b[i] | (b[i + 1] ?? 0) << 8); return w; };
const iface = (n, c) => [9, 4, 0, 0, n, ...c, 0], endp = (a, size = 64) => [7, 5, a, 3, size, 0, pick(1, 4, 8)], HIDD = () => [9, 0x21, 0x11, 1, 0, pick(1, 1, 1, 0), pick(0x22, 0x22, 0x22, 0x21), byte(), rnd(2)];
function config(type) { // configuration descriptor that fits the chosen driver
  const c = pick(...CLS), hid = [2, 6, 7].includes(type) || c[0] === 3, n = type === 5 ? pick(3, 3, 3, 2) : pick(1, 2, 2, 3, 0, 4), dirs = pick([0x81, 2, 0x83], [1, 0x82, 3]);
  const eps = [0, 1, 2, 3].flatMap((i) => endp(dirs[i] ?? 0x84, type === 5 && i && rnd(8) === 0 ? 32 : 64)), d = [9, 2, pick(41, 41, 0xe1, 0xe7), 0, pick(1, 1, 2, 0), 1, 0, 0xc0, 50, ...iface(n, hid ? [3, rnd(8) ? 0 : 1, 0] : c), ...(hid ? HIDD() : pick([], [5, 0x24, 0, 1, 1])), ...eps];
  while (d.length < 64) d.push(0); return d.slice(0, 64);
}
function hidDescriptor() {
  const it = (t, v) => (v === undefined ? [t] : v < 256 && rnd(5) ? [t | 1, v] : rnd(4) ? [t | 2, v & 255, v >> 8 & 255] : [t | 3, v & 255, v >> 8 & 255, 0, 0]), o = [];
  if (rnd(8)) o.push(...it(4, 1), ...it(8, pick(5, 4, 5, 2)), ...(rnd(4) ? [] : [...it(8, 1), ...it(8, 0x30)]), ...it(0xa0, 1)); if (rnd(3) === 0) o.push(...it(0x84, 1 + rnd(3)));
  for (let k = 0; k < 2 + rnd(6); k++) { const t = rnd(8);
    if (t < 3) { const n = pick(8, 13, 16, 4, 3); o.push(...it(4, 9), ...it(0x18, 1), ...it(0x28, n), ...it(0x74, 1), ...it(0x94, n), ...it(0x80, 2)); if (n & 7 && rnd(3)) o.push(...it(0x74, 8 - (n & 7)), ...it(0x94, 1), ...it(0x80, 1)); }
    else if (t < 5) { o.push(...it(4, 1)); const n = 1 + rnd(5); for (let i = 0; i < n; i++) o.push(...it(8, pick(0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x90 + rnd(4)))); o.push(...it(0x74, pick(8, 8, 16)), ...it(0x94, n + rnd(2)), ...it(pick(0x80, 0x80, 0x90, 0xb0), 2)); }
    else if (t === 5) o.push(...it(4, 1), ...it(8, 0x39), ...it(0x74, 4), ...it(0x94, 1), ...it(0x80, 0x42), ...it(4, 9), ...it(0x18, 1), ...it(0x28, 4), ...it(0x94, 4), ...it(0x74, 1), ...it(0x80, 2));
    else if (t === 6) o.push(...it(4, 0xff00), ...it(0x18, 0x20), ...it(0x28, 0x2b), ...it(0x74, 8), ...it(0x94, 12), ...it(0x80, 2)); else o.push(...it(pick(0xa4, 0xb4, 0x84, 0xc0, 0x14, 0xa0), pick(undefined, 1, 0))); }
  o.push(0xc0); return o.slice(0, 250);
}
const complete = (d) => { let i = 0; while (i < d.length) i += 1 + [0, 1, 2, 4][d[i] & 3]; return i === d.length; };
const N = 5000;
for (let n = 0; n < N; n++) {
  { const st = state(); compare('usb_host_queue', 0x77b4, s.usb_host_queue, [[24, rnd(4)], [22, pick(0, 0xf21)], [20, pick(0, 0x49d)], [18, rnd(70)]], st, 255); }
  { const st = state(); st.set(0x334, pick(0, 0x90, 0x50)); st.set(0x210, pick(0, 2, 2)); compare('usb_host_control', 0x79fa, s.usb_host_control, [[24, ...[pick(0, 0x1007, 0xf39)]], [22, rnd(2) ? 0x1d30 : 0], [20, pick(0, 0xf35)], [18, pick(0, 0x49d)], [16, rnd(65)]], st, 255); }
  { const st = state(); compare('usb_host_transfer', 0x7976, s.usb_host_transfer, [[24, 1 + rnd(2)], [22, 0xeeb], [20, 0], [18, 5]], st, 255); }
  { const st = state(), d = pick(...VID); st.set(0x4fc, d[0], d[1]); compare('pad_type_by_vid_pid', 0x771e, s.pad_type_by_vid_pid, [[24, d[2] | d[3] << 8]], st, 255); }
  { const st = state(), c = pick(...CLS); compare('pad_type_by_class', 0x7762, s.pad_type_by_class, [[24, c[0]], [22, c[1]], [20, c[2]], [18, pick(0xf99, 0xfad)], [16, pick(20, 40)]], st, 255); }
  for (const [f, a] of [['pad_report_reset', 0x75a6], ['get_controller_type', 0x559a], ['get_pad_status', 0x5568], ['ps3_pair', 0xa3b0]]) if (n % 5 === 0 || f !== 'ps3_pair') compare(f, a, s[f], [], state(), f[4] === 'r' ? 0 : 255);
  { const st = state(); compare('auth_relay_pump', 0x97ac, s.auth_relay_pump, [[24, rnd(4) ? 0 : 1]], st); }
  { const st = state(), d = hidDescriptor(); while (!complete(d)) d.pop(); if (!d.length) d.push(0xc0); const v = pick(0x0f0d, 0x054c); st.set(0x600, ...arr(300)); st.set(0x600, ...d); compare('hid_descriptor_parse', 0x1594, s.hid_descriptor_parse, [[24, v], [22, 0x600], [20, d.length], [18, 0x504]], Object.assign(st, { note: Buffer.from(d).toString('hex') }), 255); }
  for (const t of tn.slice(0, 6)) { // drivers with a finished control transfer or a received report
    // a truncated descriptor makes the original read past its buffer, so state 2 always gets a complete one
    const st = state(), report = t === 'pad_task_hid' && rnd(2), p = report ? hidDescriptor().slice(0, 243) : PKT[rnd(PKT.length)](); st.set(0x333, rnd(9) ? p.length : 0, CC() & 0xf0, 64, 0x18, p.length, 8, 1, 0, ...p); if (rnd(3)) st.set({ pad_task_hid: 0x128, pad_task_ps3: 0x129, pad_task_ps4: 0x12a, pad_task_xb1: 0x127, pad_task_x360: 0x126, pad_task_x360_wireless: 0x125 }[t], 1);
    if (rnd(2)) st.set(0x503, 3), st.set(0x12b, 4), st.set(0x210, 2); if (rnd(2)) st.set(0x12d, 1); if (report) { while (!complete(p)) p.pop(); if (!p.length) p.push(0xc0); st.set(0x333, p.length, rnd(9) ? 0 : 0x50); st.set(0x128, 2); st.set(0x504, p.length, 0); } st.note = `states ${[...st.ram.slice(0x25, 0x2e)]} packet ${p.slice(0, 8)}`;
    if (t === 'pad_task_ps3' && rnd(3) === 0) { st.set(0x129, pick(10, 11, 11)); st.set(0x503, 4); st.ee.set(rnd(3) ? st.ram.slice(0x39f, 0x3a5) : arr(6, () => pick(0, 255)), 0x49); if (rnd(3) === 0) st.ee.fill(255, 0x49, 0x4f); }
    if (t === 'pad_task_x360_wireless' && rnd(2)) { st.set(0x333, 29, 0); st.set(0x21a, 2); st.set(0x33b, 0, 1, 0, 0x10, pick(8, 9, 10, 11, 12, 13, 14) << 4 | pick(0, 15)); }
    compare(t, TASKS[t], s[t], [[24, rnd(8) ? 0 : 1]], st);
  }
  for (let k = 0; k < 8; k++) { // whole state machine; most often a control transfer has just finished
    const st = state(), h = pick(rnd(48), rnd(48), 9, 9, 11, 0x42), type = rnd(9); st.set(0x12e, h); if (rnd(6) === 0) st.set(0x1d3b, 1); st.set(0x32e, 0); st.set(0x32f, 0x2f, 2);
    let block = []; const conf = config(type), first = rnd(3) ? 0 : 1 + rnd(3), body = h === 9 ? conf : h === 8 ? [18, 1, 0, 2, ...pick(...CLS), 64, ...pick(...VID), 0, 1, 1, 2, 0, 1, 0, 0] : h === 5 ? [18, 1, 0, 2, pick(9, 0, 255), 0, 0, 64] : h === 0x20 ? [...arr(14), ...pick(...CLS), ...arr(47)] : h === 0x1c ? [pick(0, 1, 3), 1, 0, 0] : arr(64);
    if (h === 9) { st.set(0x4f9, rnd(2) ? type : 0); st.set(0x49d, ...conf); } if (h === 0x20) st.set(0x1d88, ...pick(...VID));
    if (rnd(6)) { st.set(0x503, 3); st.set(0x12b, 4); st.set(0x20a, rnd(5) ? 8 : 4); st.set(0x210, 1); block = ptd(0, 8, rnd(8) ? 0 : CC(), body, false); }
    for (let i = rnd(3); i--;) { const q = ptd(1 + rnd(2), pick(4, 8), CC(), pick(...PKT)().slice(0, 40), false); if (block.length + q.length < 200) block.push(...q); }
    st.set(0x432, block.length); if (block.length && first && rnd(2)) block[3] |= 8; st.rx = [block.length && rnd(12) ? 0x20 : rnd(2) * 0x20, ...w16(block), pick(0, 1, 0x201), rnd(2), pick(0, 1, 0x201), rnd(2)]; if (!block.length) st.rx[0] = 0; st.note = `state ${h} type ${st.get(0x4f9)} block ${Buffer.from(block).toString('hex').slice(0, 120)}`;
    if (rnd(3) === 0) { st.rx.unshift(pick(1, 1, 2, 3, 0x10, 0x11, 0)); compare('usb_host_isr', 0x94e2, s.usb_host_isr, [], st); } else compare('usb_host_task', 0x7c1a, s.usb_host_task, [[24, rnd(12) ? 0 : 1]], st);
    hits.set(`state ${h}`, 1);
  }
  if (n % 50 === 0) compare('usb_host_init', 0x54a6, s.usb_host_init, [[24, pick(0, 0x1e2)]], state());
}
const cov = coverage(seen, [[0x157a, 0x1b02], [0x54a6, 0x55f2], [0x75a6, 0x802c], [0x8300, 0x9806], [0x9ca6, 0x9e76], [0xa052, 0xa3f2], [0xa4dc, 0xa886], [0xa9ec, 0xadb8]]);
console.log(`OK ${[...hits].filter(([k]) => !k.startsWith('state ')).map(([k, v]) => `${k} ${v}`).join(', ')}; C size ${img.code.length} bytes; original instructions executed ${cov.percent}%, not executed: ${cov.gaps.join(' ')}`);
