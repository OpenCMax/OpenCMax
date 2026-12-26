// Differential test of settings.c, user_interface.c, device_state.c, pc_link.c and main.c against the original image
// (see combined_image.mjs). args: <avr8js package> <avr-gcc bin dir>
import assert from 'node:assert/strict';
import { build, bus, coverage, machine, random } from './combined_image.mjs';
const RAM = { vm: 0x5a7, main_ip: 0x143, gpc_fb: 0x145, active_slot: 0x142, period_offset: 0x140, console_forced: 0x13f, upload_pos: 0x13d, pc_flags: 0x14e, session: 0x153, led_mode: 0x151, led_brightness: 0x150, idle_minutes: 0x14f,
  packet: 0x1789, options: 0x152, button_time: 0x147, button_state: 0x149, segments_off: 0x109, next_frame: 0x14a, animation: 0x14c, frame_left: 0x1787, ctrl_button: 0x155, ctrl_button_down: 0x156, xb1_sequence: 0x1da1,
  feedback_state: 0x1e2, battery: 0x5a3, console_type: 0x158, link_state: 0x159, remote_wakeup: 0x15a, report: 0x15b, report_len: 0x19b, report_ready: 0x19c, auth_countdown: 0x1de, pad_type_usb: 0x4f9, pad_type_wireless: 0x4fa, report_cur: 0x499, accel_calibrated: 0x531, accel_cal: 0x532 };
// functions defined in the tested files: C name -> original address
const OWN = { settings: { save_console: 0x104f0, load_console: 0x10514, save_discovery: 0x1053e, load_discovery: 0x10562, save_ctrl_button: 0x10582, load_ctrl_button: 0x105a0, slot_size: 0x105b6, erase_slots: 0x105d0, host_address_matches: 0x10604, update_host_address: 0x1066e, load_host_address: 0x10690,
    save_ps3_auto_pair: 0x106ca, load_ps3_auto_pair: 0x106e8, save_remember_slot: 0x106fe, load_remember_slot: 0x1071c, load_last_slot: 0x10732, save_last_slot: 0x10752, load_bt_rumble: 0x10780, save_bt_rumble: 0x10796, load_unknown_64: 0x107ba, is_locked: 0x107c4, save_locked: 0x107d8, save_options: 0x107fc,
    load_options: 0x10824, save_led_settings: 0x1083e, load_led_settings: 0x10878, save_ps4_reconnect: 0x108ba, load_ps4_reconnect: 0x108de, save_idle_minutes: 0x108fe, load_idle_minutes: 0x10934, read_slot_record: 0x109d2 },
  user_interface: { timer_init: 0xce58, ticks_since: 0xce64, delay_ticks: 0xce7e, button_init: 0xeb80, button_event: 0xeb8e, button_ticks: 0xebb0, button_set: 0xebc6, button_isr: 0xebea, display_init: 0xec2c, set_led: 0xec5e, find_animation: 0xec86, display: 0xece4, show: 0xee38, animate: 0xee58, animation_isr: 0xeed8 },
  device_state: { board_leds_init: 0x1b02, board_init: 0x2140, link_status: 0x31f0, get_console_type: 0x321a, feedback_resend: 0x4324, turn_off_pad: 0x4338, console_rebind: 0x4340, console_send_raw: 0x4352, select_rumble_scale: 0x439e, battery_resend: 0x770e, ps4_touch_query: 0x9a84, ps3_store_calibration: 0x9e76 },
  pc_link: { gpc_init: 0xceb6, pc_script_gone: 0xef6c, pc_status: 0xef66, gpc_unload: 0xd130, gpc_next_slot: 0xd252, pc_send_input: 0xef78, pc_send_output: 0xf0b4, process_pc_command: 0xf692 }, main: { firmware_main: 0x1bc0 } };
const CHECK = 0x1f200, BOOT = 0x1f800, FUSE = 0x1f210; // hook-only addresses
const EXT = { usb_configured: 0x23c0, usb_rawhid_recv: 0x23c6, usb_rawhid_send: 0x2558, set_console_type: 0x31b6, get_pad_status: 0x5568, get_controller_type: 0x559a, usb_host_task: 0x7c1a, ps3_pair: 0xa3b0, bt_load_rumble_mode: 0xaf6e, leds_to_porte: 0x1b24, rumble_reset: 0xcff6, leds_reset: 0xd0f2, load_gpc_slot: 0xd15e,
  isp_read_data16: 0x2080, isp_write_cmd_data16: 0x2102, console_connect: 0x2f24, device_identity_check: CHECK, enter_bootloader: BOOT, firmware_crc_step: 0x10c36, usb_init: 0xef60, alloc_session: 0x10aa0, fuse_check: FUSE, usb_host_init: 0x54a6, get_active_slot: 0xcf08, gpc_outputs: 0xcf0e, read_controller: 0x55f8, gpc_runtime_step: 0xd3ba, build_console_report: 0x3254 };
const all = { ...EXT, ...Object.assign({}, ...Object.values(OWN)) };
// Every file is linked alone: calls between files go to the original code, or to hooks
const IMG = Object.fromEntries(Object.entries(OWN).map(([f, own]) => [f, build([`${f}.c`], RAM, Object.fromEntries(Object.entries(all).filter(([k]) => !(k in own))))]));
const rnd = random(5), byte = () => rnd(256), pick = (...a) => a[rnd(a.length)], arr = (n, f = byte) => Array.from({ length: n }, f), seen = new Set(), hits = new Map();
const pairs = Object.fromEntries(Object.entries(IMG).map(([f, i]) => [f, [machine(i), machine(i)]]));
const P = (c, r) => c.dataView.getUint16(r, true), REC = 0x1789;
// Port registers are compared except the CPU's own, EEPROM, SPM and what the C compiler may touch differently
const SKIP = new Set([0x3f, 0x40, 0x41, 0x42, 0x57, 0x5b, 0x5d, 0x5e, 0x5f, 0x84, 0x85, 0xf1, 0xe8]);
let tcnt, sent;
function run(file, m, entry, regs, st, hooks, k, limit) {
  const { c } = m; c.reset(); c.data.fill(0, 0x20); c.data.set(st.ram, 0x100); m.ee.set(st.ee); m.log = []; m.rx = st.rx?.slice() ?? []; for (const [a, v] of Object.entries(st.io ?? {})) c.data[a] = v;
  let t = st.t ?? 0; c.readHooks[0x84] = () => { t = t + (st.dt ?? 0) & 0xffff; c.data[0x85] = t >> 8; return c.data[0x84] = t & 255; };
  let r; try { r = m.call(entry, regs, hooks, k ? undefined : (q) => { seen.add(q.pc); const j = JUMP.get(q.pc * 2); if (j) j(q, m); }); } catch (e) { if (!limit || e.message !== 'stop') throw new Error(`${k ? 'C' : 'original'} ${file}: ${st.note}: ${e.message}`); }
  return { r, log: m.log, data: c.data.slice(0x20, 0x1f00), ee: m.ee.slice() };
}
// The inlined chip and fuse checks of the original are passed over
const JUMP = new Map([[0xf7e6, (q, m) => { m.log.push('check'); q.pc = 0x10496 / 2; }], [0xfb7e, (q, m) => { m.log.push('check'); q.pc = 0x10496 / 2; }], [0xfee6, (q, m) => { m.log.push('check'); q.pc = 0x10496 / 2; }],
  [0x101f6, (q, m) => { m.log.push('check'); q.pc = 0x10486 / 2; }], [0x1c5a, (q, m) => { m.log.push('fuses'); q.pc = 0x1caa / 2; }]]);
function same(file, name, a, regs, st, hooks = new Map(), mask = 0, limit = 0) {
  const [x, y] = pairs[file].map((m, k) => run(file, m, k ? IMG[file].sym[name] : a, regs, st, hooks, k, limit)), id = `${name}: ${st.note ?? ''} ${JSON.stringify(regs)}`;
  assert.deepEqual(y.log, x.log, id); assert.deepEqual(y.ee, x.ee, id); if (mask) assert.equal(y.r & mask, x.r & mask, `result ${id}`);
  for (let i = 0; i < x.data.length; i++) if (x.data[i] !== y.data[i] && !SKIP.has(i + 32)) assert.fail(`RAM 0x${(i + 32).toString(16)}: original ${x.data[i]}, C ${y.data[i]}; ${id}`);
  hits.set(name, (hits.get(name) ?? 0) + 1);
}
const SETTING = [0, 1, 2, 3, 4, 5, 15, 16, 20, 21, 60, 61, 0x87, 0x88, 255];
function state(fill = 3) {
  const ram = Uint8Array.from({ length: 0x1e00 }, () => rnd(fill) ? 0 : byte()), set = (a, ...v) => v.forEach((x, i) => { ram[a - 0x100 + i] = x; });
  set(0x145, 0xe2, 1); set(0x153, 0, 0x1e); set(0x1e00, 0x40, 0x1e, 1, byte(), byte()); set(0x159, rnd(8)); set(0x158, rnd(6)); set(0x142, rnd(11)); set(0x14e, rnd(8)); set(0x149, rnd(5)); set(0x14b, 0x10); set(0x14a, pick(0x61, 0x27 + 4 * rnd(8))); set(0x14c, ...pick([0x27, 0x10], [0x59, 0x10])); set(0x109, pick(254, 255)); set(0x1787, rnd(60), pick(0, 0, 3));
  set(0x4f9, pick(0, 7, 2)); set(0x4fa, pick(0, 5)); set(0x499, ...pick([0, 0], [0x33, 4], [0x33, 4])); set(0x433, ...arr(102));
  const ee = Uint8Array.from({ length: 4096 }, byte); for (const a of [0x30, 0x38, 0x40, 0x48, 0x50, 0x51, 0x58, 0x60, 0x68, 0x70, 0x71, 0x78, 0x80]) ee[a] = pick(...SETTING); if (!rnd(4)) ee.fill(255, 0x49, 0x49 + pick(5, 6));
  for (let n = 0; n < 9; n++) { const v = pick(0, 0x1000, 0x1001, 0xffff, rnd(300), rnd(4096)), l = pick(0, 0, rnd(65536)), q = 0x260 + 60 * n; ee[0x18 + 2 * n] = v; ee[0x19 + 2 * n] = v >> 8; ee[q] = l ? pick(2, 2, 2, 3) : pick(1, 3, 4, 5, 2); ee[q + 1] = l; ee[q + 2] = l >> 8; ee[q + 3] = rnd(6) ? 0 : 1; }
  return { ram, set, get: (a) => ram[a - 0x100], ee, t: rnd(65536), dt: 0, note: '' };
}
const u8 = (v) => [[24, v]], u16 = (a, b) => [[24, a], [22, b]];
const conn = new Map([[0x2f24, (c, m) => { m.log.push('connect'); }]]);
const N = 1500;
for (let n = 0; n < N; n++) {
  for (const [name, a] of Object.entries(OWN.settings)) { const st = state(), v = pick(...SETTING, 10, 30), ptr = 0x1c00; if (rnd(2)) st.ee.copyWithin(0, 0); st.set(ptr, ...(rnd(2) ? st.ee.slice(0x49, 0x4f) : arr(6))); if (rnd(2)) st.set(0x150, st.ee[0x71]); if (rnd(2)) st.set(0x14f, pick(5, 10, 60, 0));
    const word = name === 'slot_size' || name === 'read_slot_record', none = /^(save_(ctrl|ps3|rem|last|locked|led|idle)|erase|update|load_(led|idle))/.test(name);
    const regs = /address/.test(name) ? u16(ptr) : name === 'read_slot_record' ? [[24, rnd(9)], [22, ptr]] : name === 'slot_size' ? u8(rnd(9)) : [[24, v], [22, pick(1, 0x55, 0)]]; if (/address/.test(name)) regs.length = 1; same('settings', name, a, regs, st, undefined, none ? 0 : word ? 0xffff : 255); }
  for (const [name, a] of Object.entries(OWN.user_interface)) { const st = state(), z = pick(rnd(20), rnd(128), 48 + rnd(10)); st.io = { 0x2c: byte(), 0x2e: byte(), 0x31: byte(), 0x3d: 0x40, 0x6a: byte() & 0xcf, 0x71: byte(), 0x81: 0, 0x91: 0 }; if (name === 'delay_ticks') st.dt = 7 + rnd(40);
    const regs = name === 'ticks_since' ? u16(rnd(65536), pick(rnd(65536), 0, 65535)) : name === 'set_led' ? [[24, 1 + rnd(2)], [22, rnd(2)]] : name === 'animate' ? [[24, pick(0, 0x1027, 0x1059, 0x10ad)]] : name === 'delay_ticks' ? [[24, rnd(1500)]] : u8(z);
    same('user_interface', name, a, regs, st, undefined, name === 'button_event' ? 255 : /ticks_since|button_ticks|find/.test(name) ? 0xffff : 0); }
  for (const [name, a] of Object.entries(OWN.device_state)) { const st = state(), h = new Map(conn), ids = [pick(0x6120, 0x6120, 0x5f00), pick(0x6123, 0x6123, 0)]; st.io = { 0x2b: byte(), 0x2e: byte(), 0x2d: byte(), 0x3d: byte(), 0x69: byte() }; st.note = `link ${st.get(0x159)} type ${st.get(0x158)}`;
    if (!rnd(2)) st.set(0x158, 4); if (!rnd(2)) st.set(0x4f8, 8); if (!rnd(2)) st.set(0x4f9, 3); let i = 0; h.set(0x2080, (c, m) => { const v = ids[c.data[24] === 0x27 ? 0 : 1]; m.log.push('id', P(c, 24)); c.data[25] = v >> 8; return v & 255; }); h.set(0x2102, (c, m) => { m.log.push('cfg', P(c, 24), P(c, 22)); });
    const regs = name === 'console_send_raw' ? [[24, 0x1c00], [22, 1 + rnd(64)]] : name === 'ps3_store_calibration' ? u8(0x1c00) : name === 'ps4_touch_query' ? u8(pick(1, 2, 3, 16, 32, 48, 0, 5)) : u8(rnd(2));
    same('device_state', name, a, regs, st, h, /leds_init|turn_off|select|calib/.test(name) ? 0 : /resend|touch/.test(name) ? 0xffff : 255); }
  { const st = state(), rec = REC, data = () => arr(60), cmd = pick(...[3, 3, 4, 4, 5, 6, 6, 7, 8, 9, 10, 11, 12, 13, 13, 13, 13, 0xe0, 0xe1, 0xe2, 0xf0, 0xf1, 0xfa, 0xfd, 0xfe, 0xff, 1, 2, 0, 0xe], byte()); let d = data(), len = byte(), first = rnd(2);
    if (cmd === 3) { const pos = 60 * rnd(68); st.set(0x13d, pos, pos >> 8); len = first ? pick(20, 60, 61, 4000) : pos + pick(1, 59, 60, 61, 500); } if (cmd === 4) { if (rnd(2)) d = [255, rnd(5) ? 1 : 0, ...arr(58, () => rnd(2) ? 1 : byte())]; }
    if (cmd === 6) d = [...arr(11, () => pick(...SETTING)), ...d.slice(11)]; if (cmd === 13) { d = [pick(1, 2, 9, rnd(12)), rnd(3), ...d.slice(2)]; if (rnd(3) && d[0] && d[0] < 10) { const q = 0x260 + 60 * (d[0] - 1), z = 0x18 + 2 * (d[0] - 1); st.ee[q] = 1; st.ee.fill(0, q + 1, q + 4); st.ee[z] = byte(); st.ee[z + 1] = rnd(3); } } if (rnd(2)) st.ee[0x60] = 1; if (cmd === 0xfd) { len = pick(5, 5, 5, 4); first = pick(1, 1, 1, 0); d = [byte(), byte(), rnd(2), 0, 1 + rnd(60), ...d.slice(5)]; }
    const req = [cmd, len & 255, len >> 8, first, ...d], got = pick(64, 64, 64, 64, 64, 64, 0, 255), cfg = rnd(12) ? 1 : 0, h = new Map(conn), note = (a, f) => h.set(a, f); st.note = `cmd ${cmd.toString(16)} ${Buffer.from(req.slice(1, 12)).toString('hex')} slot ${st.get(0x142)}`; st.rx = [0x23, 0x61];
    st.io = { 0x71: 0, 0x55: 0x80 }; for (let i = 0; i < 1; i++) st.set(0x14e, rnd(8)); const res = byte();
    note(0x23c0, () => cfg); note(0x23c6, (c, m) => { if (got === 64) c.data.set(req, P(c, 24)); return got; }); note(0x2558, (c, m) => { m.log.push('send', c.data[22], Buffer.from(c.data.subarray(P(c, 24), P(c, 24) + 64)).toString('hex')); return pick(64); });
    for (const [a, t] of [[0x31b6, 'console'], [0xd15e, 'slot'], [0x7c1a, 'host'], [0xaf6e, 'rumble mode'], [0x10c36, 'crc'], [BOOT, 'boot'], [CHECK, 'check']]) note(a, (c, m) => { m.log.push(t, ...(a === 0x31b6 || a === 0xd15e || a === 0x7c1a ? [c.data[24]] : [])); if (a === BOOT) throw new Error('stop'); });
    note(0xa3b0, () => res & 1); note(0x2080, (c, m) => { m.log.push('chip', P(c, 24)); return res & 2 ? 0x23 : 0x10; }); note(0x5568, () => res & 8);
    scripts(cmd); same('pc_link', 'process_pc_command', 0xf692, [], st, h, 255, 1); }
  { const st = state(), h = new Map([[0x2558, (c, m) => { m.log.push(Buffer.from(c.data.subarray(P(c, 24), P(c, 24) + 64)).toString('hex')); return st.sent; }], [0xd15e, (c, m) => { m.log.push('slot', c.data[24]); }], [0x31b6, (c, m) => { m.log.push('console', c.data[24], P(c, 22)); }]]); st.sent = pick(64, 0, 255);
    st.set(0x1a00, ...arr(148)); for (let i = 0; i < 37; i++) { const q = 0x5a7 + 0x100 + 4 * rnd(37); st.set(0x173d + 2 * i, q, q >> 8); } const q = rnd(2000) - 1000; st.set(0x140, q, q >> 8); st.set(0x14e, rnd(8)); if (rnd(2)) st.set(0x5a5, 0);
    same('pc_link', 'pc_send_input', 0xef78, [[24, rnd(65536)], [22, byte()], [20, 0x1a00]], st, h, 255); same('pc_link', 'pc_send_output', 0xf0b4, u8(0x173d), st, h);
    same('pc_link', 'gpc_init', 0xceb6, u8(pick(0, 0x1e2)), st, h); same('pc_link', 'gpc_unload', 0xd130, [], st, h); same('pc_link', 'gpc_next_slot', 0xd252, [], st, h); same('pc_link', 'pc_status', 0xef66, [], st, h, 255); same('pc_link', 'pc_script_gone', 0xef6c, [], st, h); }
  if (n % 5 === 0) { // start and 60 passes of the main loop; everything it calls is scripted
    const st = state(4), seed = 1 + rnd(1e6), h = new Map(), bad = !rnd(20); st.io = { 0x2e: byte(), 0x71: byte(), 0x3d: byte(), 0xe0: 0, 0x55: 0 }; st.t = 0; st.dt = pick(20, 90, 200, 7000); st.note = `seed ${seed} dt ${st.dt}`; const g = new Map();
    const R = (m) => { if (!g.has(m) || !m.log.length) g.set(m, random(seed)); return g.get(m); }, on = (a, name, f) => h.set(a, (c, m) => { const r = R(m); m.log.push(name); const v = f ? f(c, m, r) : 0; if (m.log.length > 1500) throw new Error('stop'); return v; });
    const io = (c, m, r) => m.log.push(Buffer.from(c.data.subarray(P(c, r), P(c, r) + 148)).toString('hex')), two = (c, v) => { c.data[25] = v >> 8; return v & 255; };
    on(0x2140, 'board', () => bad ? 0 : 1); for (const [k, v] of Object.entries({ timer: 0xce58, display: 0xec2c, leds: 0x1b02, button: 0xeb80, usb: 0xef60, rumble: 0x439e, next: 0xd252 })) on(v, k); on(FUSE, 'x', (c, m) => { m.log[m.log.length - 1] = 'fuses'; });
    on(0x10aa0, 'alloc', (c, m) => { m.log.push(P(c, 24)); }); on(0x4324, 'feedback', (c, m) => { m.log.push(c.data[24]); return two(c, 0x1e2); }); on(0x770e, 'battery', (c, m) => { m.log.push(c.data[24]); return two(c, 0x5a3); });
    for (const [k, v] of Object.entries({ host: 0x54a6, gpc: 0xceb6, porte: 0x1b24 })) on(v, k, (c, m) => { m.log.push(P(c, 24), c.data[0x1ec]); }); on(0x31b6, 'console', (c, m) => { m.log.push(c.data[24], P(c, 22)); });
    for (const v of [0x10514, 0x10732, 0x10824, 0x10878, 0x10934]) on(v, `load ${v.toString(16)}`, (c, m, r) => r(10)); on(0x105a0, 'ctrl', (c, m, r) => r(4) * 3); for (const [k, v] of Object.entries({ slot: 0xd15e, 'save slot': 0x10752, show: 0xee38, 'button set': 0xebc6 })) on(v, k, (c, m) => { m.log.push(c.data[24]); });
    on(0xf692, 'command', (c, m, r) => r(3) ? 0 : [1, 2, 4, 6][r(4)]); on(0x31f0, 'link', (c, m, r) => [0, 0x20, 0x20, 0x20, 0xa0, 0x40][r(6)]); on(0x5568, 'pad', (c, m, r) => [0, 8, 8, 8, 8, 0x10][r(6)]); on(0xef66, 'pc', (c, m, r) => [0, 0, 0, 1, 2, 4, 5][r(7)]);
    on(0xcf08, 'slot?', (c, m, r) => r(3)); on(0xec86, 'find', (c, m) => { m.log.push(c.data[24]); return two(c, 0x1000 + c.data[24]); }); on(0xee58, 'animate', (c, m) => { m.log.push(P(c, 24)); if (bad) throw new Error('stop'); }); on(0xec5e, 'led', (c, m) => { m.log.push(c.data[24], c.data[22]); });
    on(0xeb8e, 'event', (c, m, r) => r(5)); on(0xebb0, 'held', (c, m, r) => two(c, [0, 23287, 23288, 23289, 60000][r(5)])); on(0xcf0e, 'outputs', (c) => two(c, 0x173d)); on(0x3254, 'report', (c, m) => { m.log.push(P(c, 24)); });
    on(0x55f8, 'read', (c, m, r) => { const q = P(c, 24); m.log.push(P(c, 22)); for (let i = 0; i < 120; i++) c.data[q + i] = r(2) ? 0 : r(256); }); on(0xd3ba, 'step', (c, m, r) => { io(c, m, 24); m.log.push(P(c, 22), P(c, 20), c.data[0x140], c.data[0x141]); const v = [0, 0, 0, 100, -100, -200, 30000][r(7)]; m.w(0x140, v); return two(c, 0x1700 + r(40)); });
    on(0xef78, 'send input', (c, m, r) => { m.log.push(P(c, 24), c.data[22]); io(c, m, 20); return r(2); }); on(0xf0b4, 'send output', (c, m) => { m.log.push(P(c, 24)); });
    same('main', 'firmware_main', 0x1bc0, [], st, h, 0, 1); }
}
function scripts(cmd) { // slots 1 and 2, the C code lies in the others; plausible bytecode in the slots: declarations, sometimes a jump, the protection mark or the main part
  if (cmd !== 13) return; const code = new Uint8Array(0x2000).map((_, i) => i * 13 + (i >> 8)); let q;
  for (let s = 0; s < 2; s++) { q = s * 4096; if (!rnd(3)) { const t = pick(3, 40, 90, 200, 0); code.set([8, t, t >> 8], q); q += t || 3; } for (let i = 0; i < 1 + rnd(90); i++) { const o = pick(2, 5, 6, 3, 0x31); code[q] = o; q += o === 3 || o === 0x31 ? 2 : 3; } code[q] = pick(0x4f, 0x4f, 0x4f, 1, 7, 8); }
  for (const m of pairs.pc_link) { m.c.progBytes.set(code, 0x15f00); }
}
const cov = coverage(seen, [[0x1b02, 0x1b10], [0x1bc0, 0x1bf0], [0x1c3e, 0x1c5a], [0x1caa, 0x1ff6], [0x2140, 0x219c], [0x31f0, 0x3254], [0x4324, 0x43be], [0x770e, 0x771e], [0x9a84, 0x9bf2], [0x9e76, 0x9f04], [0xce58, 0xcf14], [0xd130, 0xd15e], [0xd252, 0xd3ba], [0xeb80, 0xf7e6], [0xfab8, 0xfb7e], [0xfe4c, 0xfee6], [0x101b8, 0x101f6], [0x10486, 0x104a2], [0x104f0, 0x1094c], [0x109d2, 0x10aa0]]);
console.log(`OK ${[...hits.values()].reduce((a, b) => a + b, 0)} calls of ${hits.size} functions; C size ${Object.values(IMG).reduce((a, i) => a + i.code.length, 0)} bytes; original instructions executed ${cov.percent}%, not executed: ${cov.gaps.join(' ')}`);
