// The OpenCMax image: every press recorded from a real DualSense (data/dualsense.json) goes through the driver, the input
// conversion, the script interpreter (no script) and the console report, on USB and Bluetooth; motion sensors, rumble,
// touch, light colours, who signs for a PS4, and the corrected tilt and light motor of other pads. args: <avr8js package> <version>
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { machine } from './combined_image.mjs';
const DS = JSON.parse(readFileSync(new URL('./data/dualsense.json', import.meta.url))).reports, V = Number(process.argv[3]), fw = readFileSync(new URL(`../build/v${V}.bin`, import.meta.url));
const target = (a) => { const w = fw.readUInt16LE(a), h = fw.readUInt16LE(a + 2); assert.equal(w & 0xfffe, 0x940e); return ((w & 1) << 16 | h) * 2; }, BUILD = target(0x1fa0); // the call in the main loop
const BUF = 0x232, IO = 0x1b00, m = machine({ fw, code: Buffer.alloc(0) }), d = m.c.data;
const u16 = (a) => d[a] | d[a + 1] << 8, setup = () => {
  d.fill(0, 0x20); m.w(0x138, 0x1e2); m.w(0x145, 0x1e2); m.w(0x4fc, 0x54c); m.w(0x1d02, 0xce6); d[0x4f9] = 7; d[0x12a] = 1; d[0x158] = 1; d[0x159] = 5; d[0x1ec] = 1; d[0x1f3] = 100;
  m.w(0x11e, 0x5a3); d[0x5a4] = battery === undefined ? 10 : battery >> 4 === 2 ? 10 : battery & 15; d[0x5a5] = +(battery >> 4 === 1); // as interrupt_packet() leaves it
  for (let i = 0; i < 37; i++) m.w(0x173d + 2 * i, 0x6a7 + 4 * i); m.w(0x73b, 0x5a7); m.w(0x499, 0); d[0x149] = 0; };
let bt = false, pid = 0xce6, battery; const own = () => pid === 0xce6 || pid === 0xdf2;
function ps3(hex, change = () => {}) {
  setup(); m.w(0x1d02, pid); if (bt) return ps3bt(hex, change);
  const r = [...Buffer.from(hex, 'hex')]; d.set([r.length, 0, 64, 0x10, 64, 8, 1, 0, ...r], BUF); m.w(0x218, BUF); d[0x21a] = 2;
  const out = []; m.call(0x9ca6, [[24, 0]], new Map([[0x77b4, (c) => { out.push(c.data[24]); return 1; }], [0x9bf2, () => { assert.equal(pid, 0x9cc, 'DualShock 4 output sent to the DualSense'); return 1; }]]));
  assert.deepEqual(out, own() ? [2, 1] : [1], 'transfers'); assert.equal(d[0x1ec], 0);
  return finish(change);
}
function finish(change) {
  m.call(0x55f8, [[24, IO], [22, 1000]]); change(); const remap = m.call(0xd3ba, [[24, IO], [22, 1000], [20, 160]]); assert.equal(remap, 0x173d);
  let ready; m.c.writeHooks[0x19c] = (v) => { if (v) ready = Buffer.from(d.subarray(0x15b, 0x19b)); d[0x19c] = v; return true; }; m.call(BUILD, [[24, remap]]); m.c.writeHooks[0x19c] = undefined;
  assert.deepEqual(ready, Buffer.from(d.subarray(0x15b, 0x19b)), 'changed after it was marked as ready: the console may already have got it');
  return [...d.subarray(0x15b, 0x15b + 49)];
}
// PS3 report: byte, bit, and the byte with the pressure
const KEYS = { create: [2, 0], L3: [2, 1], R3: [2, 2], options: [2, 3], up: [2, 4, 14], right: [2, 5, 15], down: [2, 6, 16], left: [2, 7, 17], L2: [3, 0, 18], R2: [3, 1, 19], L1: [3, 2, 20], R1: [3, 3, 21], triangle: [3, 4, 22], circle: [3, 5, 23], cross: [3, 6, 24], square: [3, 7, 25], PS: [4, 0] };
const AXES = { 'LX-': [6, 0], 'LX+': [6, 255], 'LY-': [7, 0], 'LY+': [7, 255], 'RX-': [8, 0], 'RX+': [8, 255], 'RY-': [9, 0], 'RY+': [9, 255] };
// The same report over Bluetooth: a1 31, sequence, data; through the input hook and the copy the original makes
function ps3bt(hex, change) {
  const r = [...Buffer.from(hex, 'hex')], P = 0x1800; d[0x4f9] = 0; d[0x4fa] = 5; d[0x203] = 1; m.w(0x200, P);
  d.set([0x0b, 0x20, 83, 0, 79, 0, 0x61, 0, 0xa1, 0x31, 0x50, ...r.slice(1), ...Array(13).fill(0)], P);
  m.call(target(0xbf04), []); assert.equal(d[24], 5); assert.equal(d[P + 9], 0x11); assert.equal(d[0x206], 0x31); assert.equal(d[0x1f2], 1);
  { const s = d[P + 41], l = Math.floor((s & 15) * 10 / 9); d[0x5a4] = Math.min(l, 10); d[0x5a5] = +(l < 10 && s >> 4 === 1); } // battery, as interrupt_packet()
  d.copyWithin(0x433, P + 12, P + 12 + 51); m.w(0x499, 0); m.w(0x49b, 0x433); return finish(change);
}
for (bt of [false, true]) for (const [name, hex] of Object.entries(DS)) {
  const p = ps3(hex), want = [0, 0, 0], k = KEYS[name], pressed = p.slice(14, 26).map((v, i) => [i + 14, v]).filter(([, v]) => v > 5); if (k) want[k[0] - 2] = 1 << k[1];
  if (name === 'L2' || name === 'R2') assert.ok(pressed.length === 1 && pressed[0][1] > 245, `${name}: ${pressed}`);
  assert.deepEqual(p.slice(2, 5), want, `${name}: buttons`); assert.deepEqual(pressed.map(([i]) => i), k?.[2] ? [k[2]] : [], `${name}: pressure`);
  for (let i = 6; i < 10; i++) { const a = AXES[name]; if (a && a[0] === i) assert.ok(Math.abs(p[i] - a[1]) < 14, `${name}: ${p[i]}`); else if (!a) assert.ok(Math.abs(p[i] - 127) < 14, `${name}: axis ${i} ${p[i]}`); }
}
{ // A report that is cut off is dropped, whatever is left in the buffer from the one before; the last byte used is 53
  const r = [...Buffer.from(DS.cross, 'hex')], usb = (n) => { setup(); m.w(0x1d02, pid); d.set([n, 0, 64, 0x10, 64, 8, 1, 0, ...r], BUF); m.w(0x218, BUF); d[0x21a] = 2; m.w(0x49b, 0); m.call(0x9ca6, [[24, 0]], new Map([[0x77b4, () => 1]])); return u16(0x49b) !== 0; };
  const wireless = (n) => { const P = 0x1800; setup(); d[0x4f9] = 0; d[0x4fa] = 5; m.w(0x200, P); const p = [0x0b, 0x20, n + 4, 0, n, 0, 0x61, 0, 0xa1, 0x31, 0x50, ...r.slice(1), ...Array(13).fill(0)]; d.set(p, P); m.call(target(0xbf04), []); const same = p.every((v, i) => d[P + i] === v); assert.equal(same, d[0x206] === 0); return d[P + 9] === 0x11; };
  for (pid of [0xce6, 0xdf2]) for (let n = 0; n <= 64; n++) assert.equal(usb(n), n >= 54, `USB report of ${n} bytes`);
  for (let n = 2; n <= 79; n++) assert.equal(wireless(n), n >= 56, `Bluetooth report of ${n} bytes`);
  pid = 0x9cc; assert.equal(usb(40), true, 'other pads as in v1.24'); pid = 0xce6;
}
// Battery: a PS4 gets the level as the pad reports it, a PS3 1 (empty) to 5 (full) or ee (charging); full on the cable is 5
{ const three = [1, 2, 3, 3, 4, 4, 5, 5, 5, 5, 5];
  const level = (r, con) => ps3(r.toString('hex'), () => { d[0x158] = con; }), states = [...three.map((v, n) => [n, n, v]), [0x10, 0x10, 0xee], [0x13, 0x13, 0xee], [0x18, 0x18, 0xee], [0x20, 0x1b, 5], [0x2a, 0x1b, 5], [0xa3, 3, 3], [0xb0, 0, 1]];
  for (bt of [false, true]) for (const id of [0xce6, 0xdf2, 0x9cc]) for (const [status, four, one] of states) { if (id === 0x9cc && status > 0x1f) continue;
    const r = Buffer.from(DS.idle, 'hex'); r[id === 0x9cc ? 30 : 53] = status; if (id === 0x9cc) { r[10] = 1; r[41] = 0; } pid = id;
    const run = (con) => { if (id !== 0x9cc || !bt) { level(r, con); } else { setup(); d[0x4f9] = 0; d[0x4fa] = 5; d.set(r.subarray(1, 52), 0x433); m.w(0x499, 0); m.w(0x49b, 0x433); finish(() => { d[0x158] = con; }); } return d[0x15b + 30]; };
    if (bt) m.w(0x11e, 0x5a3);
    const got = [3, 1].map((con) => { battery = status; return run(con); }); assert.deepEqual(got, [four, one], `battery ${status.toString(16)}, pad ${id.toString(16)}, Bluetooth ${bt}`); }
  bt = false; pid = 0xce6; battery = undefined;
  setup(); d[0x4f9] = 7; d[0x158] = 3; m.w(0x49b, 0x433); d.fill(0, 0x433, 0x466); d[0x5a4] = 10; finish(() => {}); assert.equal(d[0x15b + 30], 9, 'before the first report as in v1.24'); }
// L2 is analogue: half way gives half the pressure
const half = Buffer.from(DS.L2, 'hex'); half[5] = 128; assert.ok(Math.abs(ps3(half.toString('hex'))[18] - 128) < 5);
{
  const be = (p, i) => p[i] << 8 | p[i + 1], sensors = (p) => [41, 43, 45, 47].map((i) => be(p, i)), near = (a, b, t) => a.forEach((x, i) => assert.ok(Math.abs(x - b[i]) <= 3, `${t}: ${a}, expected ${b}`));
  const pose = (gyro, x, y, z) => { const r = Buffer.from(DS.idle, 'hex'); r.writeInt16LE(gyro, 18); r.writeInt16LE(x, 22); r.writeInt16LE(y, 24); r.writeInt16LE(z, 26); return r.toString('hex'); }, G = 8192;
  for (bt of [false, true]) { // a real DualShock 3 lying flat reports about 512, 512, 400, 512
    const idle = Buffer.from(DS.idle, 'hex'); near(sensors(ps3(DS.idle)), [512 + idle.readInt16LE(22) * 113 / G, 512 - idle.readInt16LE(26) * 113 / G, 512 - idle.readInt16LE(24) * 113 / G, 512 - idle.readInt16LE(18) / 12], 'recorded');
    near(sensors(ps3(pose(0, 0, G, 0))), [512, 512, 399, 512], 'flat'); near(sensors(ps3(pose(0, G, 0, 0))), [625, 512, 512, 512], 'on its side'); near(sensors(ps3(pose(0, 0, 0, G))), [512, 399, 512, 512], 'upright');
    near(sensors(ps3(pose(1476, 0, G, 0))), [512, 512, 399, 389], 'turning 90 degrees/s'); near(sensors(ps3(pose(-32768, -32768, 32767, 0))), [60, 512, 60, 1023], 'limits');
    const steps = new Set(Array.from({ length: 41 }, (_, i) => sensors(ps3(pose(0, i * 72, G, 0)))[0])); assert.ok(steps.size > 38, 'full resolution');
    near(sensors(ps3(pose(0, 0, G, 0), () => { d[IO + 21 * 4] = 25; })), [512 + 113, 512, 399, 512], 'a script sets the cell');
  }
  { // a DualShock 4 still gets its own output, on USB and Bluetooth
    const own = []; setup(); m.w(0x1d02, 0x9cc); m.call(target(0x9d6c), [], new Map([[0x9bf2, () => { own.push('usb'); return 1; }]]));
    d[0x4fa] = 5; d[0x206] = 0; m.call(target(0xc3ce), [], new Map([[0xaf78, () => { own.push('bt'); return 1; }]])); assert.deepEqual(own, ['usb', 'bt']);
  }
  // Rumble: PS3 values light 0/1, heavy 0-255, in percent of the script's scale
  for (const [light, heavy, scale, l, h] of [[0, 0, 100, 0, 0], [1, 0, 100, 255, 0], [0, 200, 100, 0, 200], [1, 200, 50, 127, 100], [120, 60, 100, 120, 60]]) {
    setup(); d[0x1ee] = heavy; d[0x1ef] = light; d[0x1f3] = scale; let sent; const queue = new Map([[0x77b4, (c) => { const a = c.data[20] | c.data[21] << 8; sent = [c.data[24], ...c.data.subarray(a, a + c.data[18])]; return 1; }]]);
    m.call(target(0x9d6c), [], queue); assert.equal(sent.length, 49); assert.deepEqual([sent[0], sent[1], sent[2], sent[3], sent[4], sent[5], sent[40]], [2, 2, 3, 4, l, h, 4]);
    d[0x4fa] = 5; d[0x206] = 0xb1; d[0x1ec] = 0; m.w(0x1f4 + 10, 0x83); m.w(0x4ff, 0); sent = null; m.call(target(0xc3ce), [], queue);
    if (!l && !h) assert.equal(sent, null); else { assert.deepEqual([sent[0], sent[7], ...sent.slice(9, 17), sent[51]], [3, 0x83, 0xa2, 0x31, sent[11], 0x10, 3, 4, l, h, 4]); }
  }
}
for (const [pad, usb, pid, wireless, mark, asked] of [['DualSense on USB', 7, 0xce6, 0, 0, false], ['DualSense on Bluetooth', 0, 0, 5, 0x31, false], ['DualShock 4 on USB', 7, 0x9cc, 0, 0, true], ['DualShock 4 on Bluetooth', 0, 0, 5, 0, true]]) {
  for (const [at, original, own] of [[0x4cae, 0x996c, 0], [0x4cf2, 0x996c, 0], [0x4d8c, 0x996c, 0], [0x50b0, 0x996c, 0], [0x5286, 0x999a, 3]]) {
    setup(); d[0x4f9] = usb; m.w(0x1d02, pid); d[0x4fa] = wireless; d[0x206] = mark; let n = 0;
    const r = m.call(target(at), [[24, 0x555]], new Map([[original, (c) => { n++; assert.equal(original === 0x996c ? c.data[24] | c.data[25] << 8 : 0x555, 0x555); return 1; }]])) & 255; assert.deepEqual([n, r], asked ? [1, 1] : [0, own], `${pad}, ${at.toString(16)}`);
  }
}
{ // other pads: v1.24 has the wrong sign on two axes and hands the "1" of the PS3 for the light motor on as it is
  const ds4 = (x, y, z, turn) => { const r = Buffer.alloc(64); r.set([1, 128, 128, 128, 128, 8]); [0, turn, 0, x, y, z].forEach((v, i) => r.writeInt16LE(v, 13 + 2 * i)); return r.toString('hex'); }, be = (p) => [41, 43, 45, 47].map((i) => p[i] << 8 | p[i + 1]);
  bt = false; pid = 0x9cc; const flat = be(ps3(ds4(0, 8192, 0, 0))), side = be(ps3(ds4(8192, 0, 0, 1476))); pid = 0xce6;
  assert.deepEqual([flat, side], [[512, 512, 399, 512], [625, 512, 512, 389]], 'DualShock 4 tilt');
  // [name, function, pad type, wireless, place of the light and the heavy motor in the packet]
  for (const [name, f, usb, wireless, light, heavy] of [['DualShock 4', 0x9bf2, 7, 0, 4, 5], ['DualShock 4 Bluetooth', 0xaf78, 0, 5, 16 - 1, 17 - 1], ['Xbox 360', 0xa938, 3, 0, 4, 3], ['Xbox 360 wireless', 0xa938, 4, 0, 6, 5], ['Xbox One', 0xa43a, 8, 0, 9, 8]])
    for (const [con, value, scale, want] of [[1, 1, 100, 255], [1, 1, 50, 127], [1, 0, 100, 0], [1, 77, 100, 77], [3, 1, 100, 1], [2, 200, 100, 200]]) {
      setup(); d[0x158] = con; d[0x4f9] = usb; d[0x4fa] = wireless; m.w(0x1d02, 0); d[0x1ee] = 90; d[0x1ef] = value; d[0x1f3] = scale; d[0x4ff] = d[0x500] = 0xaa; d[0x130] = 0; let sent;
      m.call(f, [], new Map([[0x77b4, (c) => { const a = c.data[20] | c.data[21] << 8; sent = [...d.subarray(a, a + c.data[18])]; return 1; }]])); assert.deepEqual([sent[light], sent[heavy]], [want, 90 * scale / 100], `${name}, console ${con}, ${value} at ${scale}%`);
    }
}
{
  // DualSense Edge: the same reports; its extra buttons do not come through as others, a script reads them with ps4_touchpad(4..8)
  bt = false; pid = 0xdf2; const edge = Object.values(DS).map((h) => ps3(h)); pid = 0xce6; assert.deepEqual(edge, Object.values(DS).map((h) => ps3(h)), 'DualSense Edge');
  const ask = (what) => m.call(target(0xe9d4), [[24, what]]) & 0xffff, plain = ps3(DS.idle);
  for (pid of [0xce6, 0xdf2]) for (bt of [false, true]) for (const [what, bit] of [[4, 0x40], [5, 0x80], [6, 0x10], [7, 0x20], [8, 4]]) {
    const r = Buffer.from(DS.idle, 'hex'); r[10] |= bit; assert.deepEqual(ps3(r.toString('hex')), plain); for (let w = 4; w < 9; w++) assert.equal(ask(w), w === what ? 100 : 0, `extra button ${w}`);
  }
  pid = 0x9cc; bt = false; const other = Buffer.from(DS.idle, 'hex'); other[31] = 0xff; ps3(other.toString('hex')); assert.equal(ask(4), 0, 'not of a DualShock 4');
  // The report for a PS4: touches, time stamps, battery; the last line of the touch pad stays inside that of a DualShock 4
  for (pid of [0xce6, 0xdf2]) for (bt of [false, true]) for (const [x, y] of [[0, 0], [1919, 1079], [960, 540], [1650, 800]]) {
    const r = Buffer.from(DS.idle, 'hex'); r[7] = 0x25; r.writeUInt32LE(0x12345670, 28); r.set([5, x & 255, x >> 8 | (y & 15) << 4, y >> 4, 0x86, 0, 0, 0, 0x77], 33);
    ps3(r.toString('hex'), () => { d[0x158] = 3; }); const o = d.subarray(0x15b, 0x15b + 64), Y = o[38] << 4 | o[37] >> 4;
    assert.deepEqual([...o.subarray(33, 37), o[37] & 15, ...o.subarray(39, 52)], [1, 0x77, 5, x & 255, x >> 8, 0x86, 0, 0, 0, 0, 0x80, 0, 0, 0, 0x80, 0, 0, 0], 'touch'); assert.ok(Y <= 941 && Math.abs(Y - y * 942 / 1080) < 3, `${y} to ${Y}`);
    assert.deepEqual([o[7], o[10], o[11]], [0x94, 0x67, 0x45], 'counters'); assert.equal(ask(1), 100); assert.ok(Math.abs((ask(3) << 16 >> 16) - (y / 5.4 - 100)) < 3); assert.equal(ask(0x10), 0);
  }
  // White instead of blue on the light bars and the device, unless a script has set the colour; other colours stay
  const W = [64, 64, 64], leds = [[[1, 0, 0, 0], 0, W], [[2, 0, 0, 0], 0, W], [[1, 0, 0, 0], 1, [0, 0, 64]], [[0, 1, 0, 0], 0, [64, 0, 0]], [[0, 0, 1, 0], 0, [0, 64, 0]], [[0, 0, 0, 1], 0, [64, 0, 64]], [[1, 1, 0, 0], 0, [64, 0, 64]], [[0, 0, 0, 0], 0, [0, 0, 0]]];
  for (const [led, script, want] of leds) for (const [usb, id, wireless, mark, at, rgb] of [[7, 0xce6, 0, 0, 0x9d6c, 45], [7, 0xdf2, 0, 0, 0x9d6c, 45], [7, 0x9cc, 0, 0, 0x9d6c, 6], [0, 0, 5, 0xb1, 0xc3ce, 56], [0, 0, 5, 0, 0xc3ce, 17]]) {
    setup(); d[0x4f9] = usb; m.w(0x1d02, id); d[0x4fa] = wireless; d[0x206] = mark; d[0x150] = 64; d[0x151] = 0x80; d[0x1e7] = script; d.set(led, 0x1e8); d.set(led, 0x1e3); m.w(0x1f4 + 10, 0x83); m.w(0x4ff, 0); let sent;
    m.call(target(at), [], new Map([[0x77b4, (c) => { const a = c.data[20] | c.data[21] << 8; sent = [...d.subarray(a, a + c.data[18])]; return 1; }]]));
    assert.deepEqual(sent.slice(rgb, rgb + 3), want, `colour ${led}, script ${script}, pad ${id.toString(16)} ${wireless}`);
    m.call(0x1b24, [[24, 0x1e2]]); const board = () => [3, 4, 5].map((b) => d[0x2e] >> b & 1); assert.deepEqual(board(), want.map((v) => +!!v), 'LED of the device');
    d[0x151] = 0x40; m.call(0x1b24, [[24, 0x1e2]]); assert.deepEqual(board(), led[0] && !led[1] ? [1, 1, 1] : want.map((v) => +!!v)); d[0x151] = 1; m.call(0x1b24, [[24, 0x1e2]]); assert.deepEqual(board(), [0, 0, 1], 'fixed colour of the settings');
  }
  // On Bluetooth the pad first has to end its own light show, then it gets the colour
  setup(); d[0x4f9] = 0; d[0x4fa] = 5; d[0x206] = 0x31; d[0x150] = 64; d[0x1e8] = 1; m.w(0x1f4 + 10, 0x83); m.w(0x4ff, 0); const two = [1, 2].map(() => { let s; const r = m.call(target(0xc3ce), [], new Map([[0x77b4, (c) => { const a = c.data[20] | c.data[21] << 8; s = [...d.subarray(a, a + c.data[18])]; return 1; }]])) & 255; return [r, s[13], s[50], s[53], ...s.slice(56, 59)]; });
  assert.deepEqual(two, [[0, 0, 6, 2, 0, 0, 0], [1, 4, 4, 0, ...W]]);
  pid = 0xce6; bt = false;
}
console.log(`OK DualSense on PS3 and PS4: ${Object.keys(DS).length} recorded states, ${Object.keys(KEYS).length} buttons, 8 stick directions, analogue L2/R2`);
