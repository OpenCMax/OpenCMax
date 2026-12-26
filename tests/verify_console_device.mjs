// Differential test of isp1161_bus.c and console_device.c against the original image (see combined_image.mjs).
// args: <avr8js package> <avr-gcc bin dir>
import assert from 'node:assert/strict';
import { build, bus, coverage, machine, random } from './combined_image.mjs';
const RAM = { feedback_state: 0x1e2, console_type: 0x158, detected_type: 0x157, link_state: 0x159, remote_wakeup: 0x15a, report: 0x15b, report_len: 0x19b, report_ready: 0x19c,
  out: 0x19d, out_len: 0x1dd, ps4_auth_countdown: 0x1de, ps3_short_config: 0x1df, out_parser: 0x1e0, setup: 0x115, ps3_ef_selector: 0x114, ep0: 0x10e, greeting_step: 0x10d,
  suspend_count: 0x106, shown_battery: 0x11e, led_mode: 0x151, options: 0x152, xb1_sequence: 0x1da1, x360_rounds: 0x1d00, x360_round_step: 0x1d01, hub_present: 0x1d38,
  host_state: 0x12e, hub_request: 0x1d40, hub_reply_valid: 0x1d92, relay: 0x54c, relay_retry: 0x21d, pad_type_usb: 0x4f9, pad_type_wireless: 0x4fa, pad_vid: 0x4fc,
  gpc_code: 0x73d, gpc_sp: 0x73b, gpc_stack: 0x5a7, gpc_ip: 0x143, active_slot: 0x142 };
const FN = { load_ps4_reconnect: 0x108de, crc32: 0x10cf0, usb_host_task: 0x7c1a, usb_host_queue: 0x77b4, slot_size: 0x105b6, gpc_unload: 0xd130, show: 0xee38 };
const img = build(['isp1161_bus.c', 'console_device.c'], RAM, FN), s = img.sym, A = machine(img), B = machine(img), rnd = random(5);
const byte = () => rnd(256), pick = (...a) => a[rnd(a.length)], PARSERS = { parse_ps4: 0x2a84, parse_ps3: 0x2b0a, parse_x360: 0x2c0c, parse_xb1: 0x2d8c }, names = Object.keys(PARSERS);
for (const m of [A, B]) for (let i = 0x15f00; i < 0x18000; i += 2) m.c.progMem[i >> 1] = i * 40503 >> 3 & 0xffff;
bus(A); bus(B);
const HOOK = new Map([[0x7c1a, (c, m) => { m.log.push('host', c.data[24]); }], [0x77b4, (c, m) => { m.log.push('queue', c.data[24], c.data[22], c.data[20] | c.data[21] << 8, c.data[18]); return m.ret; }],
  [0xd130, (c, m) => { m.log.push('unload'); }], [0xee38, (c, m) => { m.log.push('digit', c.data[24]); }]]);
const hits = new Map(), seen = new Set();
function compare(name, a, b, regs, st, retMask = 0) {
  const out = [A, B].map((m, k) => {
    const { c } = m; c.reset(); c.data.fill(0, 0x100); c.data.set(st.ram, 0x100); m.ee.set(st.ee); m.log = []; m.rx = [...st.rx]; m.ret = st.ret; m.pin = 0;
    c.data[0x2b] = 0xf0; c.data[0x2e] = 0xc3 | st.porte; m.w(0x84, st.tcnt);
    if (st.parser) m.w(0x1e0, (k ? s[st.parser] : PARSERS[st.parser]) / 2);
    const r = m.call(k ? b : a, regs, HOOK, k ? undefined : (q) => seen.add(q.pc)) & retMask, p = c.dataView.getUint16(0x1e0, true) * 2; m.w(0x1e0, 0);
    return { r, log: m.log, parser: p && names.find((n) => (k ? s[n] : PARSERS[n]) === p), porte: c.data[0x2e], ram: c.data.slice(0x100, 0x1f00), ee: m.ee.slice() };
  });
  const [x, y] = out, info = `${name}: ${st.note ?? ''}`;
  const d = x.log.findIndex((v, i) => v !== y.log[i]); assert.ok(d < 0 && x.log.length === y.log.length, `bus/calls ${info}\n original ${x.log.slice(Math.max(0, d - 5), d + 15)}\n C        ${y.log.slice(Math.max(0, d - 5), d + 15)} (${x.log.length}/${y.log.length})`); assert.equal(y.r, x.r, `result ${info}`); assert.equal(y.porte, x.porte, `PORTE ${info}`); assert.equal(y.parser, x.parser, `parser ${info}`);
  const i = x.ram.findIndex((v, n) => v !== y.ram[n]); assert.ok(i < 0, `RAM 0x${(i + 256).toString(16)}: original ${x.ram[i]}, C ${y.ram[i]}; ${info}`); assert.deepEqual(y.ee, x.ee);
  hits.set(name, (hits.get(name) ?? 0) + 1); return x;
}
function state() {
  const ram = Uint8Array.from({ length: 0x1e00 }, () => rnd(3) ? byte() : 0), set = (a, ...v) => v.forEach((x, i) => { ram[a - 0x100 + i] = x; });
  set(0x158, rnd(20) ? 1 + rnd(4) : rnd(7)); set(0x157, pick(0, 0x80, 1, 2, 3, 4)); set(0x159, rnd(9)); set(0x15a, rnd(3) ? 0 : 1); set(0x19b, rnd(65)); set(0x19c, rnd(2)); set(0x1dd, rnd(65)); set(0x1de, pick(0, 1, 2, 3, 22));
  set(0x1ed, rnd(4) ? 0 : 1); set(0x1e7, rnd(4) ? 0 : 1); set(0x11e, 0xa0, 0x05); set(0x5a0, rnd(12), pick(0, 10, 11), 0, rnd(2)); set(0x10d, rnd(5)); set(0x106, pick(1, 2, 3, 255)); set(0x4f9, pick(0, 3, 7, 8, 9)); set(0x4fa, pick(0, 5, 6));
  set(0x4fc, ...pick([0x6b, 0x14], [0x0d, 0x0f], [0x5e, 0x04], [0x4c, 0x05])); set(0x1d38, rnd(2)); set(0x1d92, pick(0x55, 0)); set(0x54c, pick(1, 1, 2, 4)); set(0x54d, byte()); set(0x553, pick(0, 1, 8, 36, 64), 0); set(0x1d00, rnd(2), rnd(5)); set(0x190, rnd(4)); set(0x114, pick(0xa0, 0));
  if (rnd(3) === 0) set(0x10e, rnd(200), 0); else set(0x10e, 0, 0); set(0x110, ...pick([0, 0], [0x55, 0x05])); set(0x112, ...pick([0, 0], [0x95, 0x08]));
  return { ram, set, ee: Uint8Array.from({ length: 4096 }, (_, i) => i === 0x78 ? rnd(2) : byte()), rx: [], ret: rnd(2), porte: rnd(64) << 2, tcnt: rnd(65536), parser: names[rnd(4)] };
}
const words = (b) => { const w = [b.length]; for (let i = 0; i < b.length; i += 2) w.push(b[i] | (b[i + 1] ?? 0) << 8); return w; };
const LEN = () => pick(0, 1, 4, 5, 8, 9, 10, 0x12, 0x20, 0x29, 0x2a, 0x30, 0x32, 0x3f, 0x40, 0x41, 0x50, 0x60, 0x99, 0xff, 0x150, 0x150, 0x250, rnd(65536));
function setup() {
  const l = LEN(), v = pick(
    () => [0x80, 6, pick(0, 1, 2, 3, 4, 5, 0xee), rnd(6), 0, 0], () => [0x80, 6, 0, 2, 0, 0], () => [0x81, 6, 0, pick(0x22, 0x21), 0, 0], () => [pick(0x80, 0), rnd(12), rnd(3), 0, 0, 0], () => [1, pick(11, 10), rnd(3), rnd(2) * rnd(2), rnd(3), rnd(2) * rnd(2)],
    () => [0xa1, 1, pick(1, 3, 0xef, 0xf1, 0xf2, 0xf3, 0xf5, 0xf7, 0xf8, 0xf4, byte()), pick(3, 3, 3, 2, 1), 0, 0], () => [0xa1, 1, 1, 2, 0, 0], () => [0x21, rnd(13), rnd(3), 2, 0, 0],
    () => [pick(0xc0, 0xc1), pick(0x90, 0x81, 0x83, 0x86, 1, 0x91), 0, 0, 3, 1], () => [pick(0x40, 0x41), pick(0x87, 0x82, 0x87, 1), 0, 0, 3, 1], () => Array.from({ length: 6 }, byte))();
  return [...v, l & 255, l >> 8];
}
const PACKETS = [() => [5, byte(), 0, 0, ...Array.from({ length: 28 }, byte)], () => [1, 3, rnd(20)], () => [0, 8, 0, byte(), byte(), 0, 0, 0], () => [9, ...Array.from({ length: 12 }, byte)], () => [5, 0x20, byte(), pick(1, 9), pick(4, 6), ...Array.from({ length: rnd(20) }, byte)],
  () => [6, 0x20, byte(), 2, pick(1, 2), pick(0, 1)], () => Array.from({ length: pick(0x30, 0x31, 0x1e) }, byte), () => [0x42, 0x0b, 0, 0], () => Array.from({ length: rnd(65) }, byte)];
// rare branches that need several fields to agree
const focus = (st, su) => { const p = rnd(6), f = (a, ...v) => st.set(a, ...v);
  if (p === 0) { f(0x158, 2); f(0x159, 1); if (rnd(3) === 0) su[6] = su[7] = 0; } if (p === 1) { f(0x158, 3); f(0x1d38, 0); f(0x4f9, 7); su.splice(0, 6, 0xa1, 1, pick(0xf3, 0xf3, 0xf1, 0xf2), 3, 0, 0); } return su; };
const N = 6000;
for (let n = 0; n < N; n++) {
  for (const [p, a] of Object.entries(PARSERS)) { const st = state(), k = PACKETS[rnd(PACKETS.length)](); st.set(0x19d, ...k); st.set(0x1dd, rnd(6) ? k.length : byte()); st.note = k; compare(p, a, s[p], [], st); }
  { const st = state(), su = focus(st, setup()), irq = 4, i = rnd(2); st.rx = [irq, ...words(su)]; st.note = `setup ${Buffer.from(su).toString('hex')} type ${st.ram[0x58]} det ${st.ram[0x57]} link ${st.ram[0x59]}`; compare('control_endpoint', 0x45b8, s.control_endpoint, [[24, i]], st); hits.set(`setup type ${su[0] & 0x60}`, 1); }
  { const st = state(), k = PACKETS[rnd(PACKETS.length)](), i = rnd(4) ? 0 : 1; st.rx = [rnd(4), ...words(k)]; st.set(0x115, ...pick([0x21, 9, 0xef, 3], [0x21, 9, 1, 2], [0x21, 9, 0xf4, 3], [0x21, 9, 0xf0, 3], [0x41, 0x82, 0, 0], [0x21, 9, 0, 0]), 0, 0, k.length, 0); st.note = `data ${k} type ${st.ram[0x58]}`; compare('control_data', 0x45b8, s.control_endpoint, [[24, i]], st); }
  { const st = state(), irq = pick(0x10, 0x10, 0x20, 1, 0x400, 0x11, 0x410); if (irq === 16 && rnd(3) === 0) { st.set(0x158, 2); st.set(0x159, 4); st.set(0x19c, 0); st.set(0x5a3, 1); } st.rx = [irq, 0, ...Array.from({ length: 6 }, () => rnd(64))]; st.note = `irq ${irq} type ${st.ram[0x58]} link ${st.ram[0x59]}`; compare('console_isr', 0x517e, s.console_isr, [], st); }
  { const st = state(), k = PACKETS[rnd(PACKETS.length)](); st.rx = [0x800, 0, 0, ...words(k)]; st.note = `out ${k}`; compare('console_isr OUT', 0x517e, s.console_isr, [], st); }
  { const st = state(), i = rnd(2); st.rx = [i ? 0x200 : 0x100, 0, 4, ...words(setup())]; compare('console_isr EP0', 0x517e, s.console_isr, [], st); }
  if (n % 10 === 0) {
    const st = state(); compare('set_console_type', 0x31b6, s.set_console_type, [[24, rnd(6)], [22, pick(0, 0x5a0)]], st);
    const l = state(), idx = rnd(3); l.ee[24 + 2 * idx] = byte(); l.ee[25 + 2 * idx] = pick(0, 0, 1, 15, 16, 17); if (rnd(8) === 0) l.ee[24 + 2 * idx] = l.ee[25 + 2 * idx] = 0;
    compare('load_gpc_slot', 0xd15e, s.load_gpc_slot, [[24, rnd(5) ? idx + 1 : pick(0, 10, 255)]], l);
    for (const [nm, a, regs, mask] of [['isp_read_data32', 0x20c2, [[24, 0x8c0]], 0xffff], ['isp_write_cmd_data32', 0x219c, [[24, rnd(4096)], [22, rnd(65536)], [20, rnd(65536)]], 0], ['isp_ep_read', 0x21d4, [[24, rnd(16)], [22, 0x73d]], 255],
      ['isp_ep_write', 0x2266, [[24, rnd(16)], [22, 0x73d], [20, pick(0, byte(), 256, 300)]], 0], ['isp_read_block', 0x22f0, [[24, 0x73d], [22, byte()]], 0], ['isp_write_block', 0x2344, [[24, 0x73d], [22, byte()]], 0], ['relay_poll', 0x991a, [], 255]]) {
      const t = state(); t.rx = Array.from({ length: 140 }, () => rnd(65536)); compare(nm, a, s[nm], regs, t, mask);
    }
  }
}
const cov = coverage(seen, [[0x1b10, 0x1bc0], [0x2048, 0x2140], [0x219c, 0x2394], [0x2a84, 0x31f0], [0x43fa, 0x54a6], [0x9806, 0x99f0], [0xa3f2, 0xa43a], [0xd15e, 0xd250]]);
console.log(`OK ${[...hits].filter(([k]) => !k.startsWith('setup ')).map(([k, v]) => `${k} ${v}`).join(', ')}; C size ${img.code.length} bytes; original instructions executed ${cov.percent}%, not executed: ${cov.gaps.join(' ')}`);
