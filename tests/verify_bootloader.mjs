// Runs the part of the boot loader that was found in unused flash of a device (0x1fa00-0x20000, see docs/architecture.md) on
// a real FW2 file and compares the flash it writes with the decoded image. The missing start of the record loop
// (0x1f990-0x1fa00: wait for a packet, read the header) is done by this test. bootloader.c is run on the same file.
// args: <avr8js package> <avr-gcc bin dir> <device flash dump> [FW2 file] [image]
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { createRequire } from 'node:module';
import { join, resolve } from 'node:path';
import { execFileSync } from 'node:child_process';
import { mkdtempSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { fileURLToPath } from 'node:url';
const { CPU, avrInstruction } = createRequire(import.meta.url)(resolve(process.argv[2]));
const here = (p) => new URL(p, import.meta.url), code = readFileSync(resolve(process.argv[4])).subarray(0x11600, 0x11c00);
const fw2 = readFileSync(process.argv[5] ? resolve(process.argv[5]) : here('../original/CronusMAX_PLUS_1.24_FW2.download')), image = readFileSync(process.argv[6] ? resolve(process.argv[6]) : here('../build/v124.bin'));
const BASE = 0x1fa00, Y = 0x1f00, OUTER = 0x1f9c2, INNER = 0x1f9dc, END = 0x1fdb8, STOP = 0x1f000;
function update(name, load, step) { // load prepares the CPU for a record, step returns true when it has done something itself, 'end' at the end
  const c = new CPU(new Uint16Array(0x10000), 0x2100), d = c.data, m = { c, d, fifo: [], packets: [], flash: new Uint8Array(0x20000).fill(0x55), ops: {} }, page = new Uint8Array(256);
  c.readHooks[0xf1] = () => { assert.ok(m.fifo.length, 'reads past the packet'); return m.fifo.shift(); };
  c.readHooks[0xe8] = () => { if (!m.fifo.length && m.packets.length) m.fifo = [...m.packets.shift()]; return 5; };
  for (let o = 0; o < fw2.length; o += 258) {
    const rec = fw2.subarray(o, o + 258); m.packets = [0, 64, 128, 192, 256].map((i) => rec.subarray(i, Math.min(i + 64, 258))); load(m, o);
    for (let n = 0; ; n++) {
      assert.ok(n < 3e6, `${name}: no end, pc 0x${(c.pc * 2).toString(16)}`); const s = step(m, c.pc * 2); if (s === 'end') break; if (s) continue;
      if (c.progMem[c.pc] === 0x95e8) { const a = d[0x5b] << 16 | d[30] | d[31] << 8, op = d[0x57]; m.ops[op] = (m.ops[op] ?? 0) + 1; assert.ok(a < 0x1f700, 'writes above the application');
        if (op === 1) { page[a & 254] = d[0]; page[a & 254 | 1] = d[1]; } else if (op === 3) m.flash.fill(255, a & ~255, (a & ~255) + 256); else if (op === 5) { m.flash.set(page, a & ~255); page.fill(255); } else assert.fail(`SPM ${op}`); d[0x57] = 0; c.pc++; continue; }
      avrInstruction(c); c.tick();
    }
    assert.equal(m.fifo.length + m.packets.length, 0, `${name}: data left`);
  }
  const wanted = Buffer.from(image); for (let p = 0x11600; p < image.length; p += 256) if (image.subarray(p, p + 256).every((x) => x === 255)) wanted.fill(0x55, p, p + 256); // pages the file leaves alone
  assert.deepEqual(Buffer.from(m.flash.subarray(0, image.length)), wanted, `${name}: flash after the update`);
  return m;
}
const u16 = (d, r) => d[r] | d[r + 1] << 8;
const A = update('original', (m, o) => { const { c, d } = m; if (!o) { c.progBytes.set(code, BASE); d.set(code.subarray(0x564, 0x5ae), 0x100); } // its .data: the USB descriptors
  d.fill(0, 0, 32); d[28] = Y & 255; d[29] = Y >> 8; d[16] = 258 & 255; d[17] = 258 >> 8; c.SP = 0x1e00; c.pc = OUTER / 2; }, ({ c, d }, pc) => {
  if (pc === END) return 'end';
  if (pc === OUTER) { d[2] = d[10] = Math.min(64, u16(d, 16)); c.readHooks[0xe8](); c.pc = INNER / 2; return true; }
  if (pc === INNER) { if (d[23]) c.pc = 0x1faa0 / 2; else { d[18] = c.readHooks[0xf1](); d[19] = c.readHooks[0xf1](); c.pc = 0x1fa02 / 2; } return true; }
  assert.ok(pc >= BASE && pc < 0x20000, `leaves the known part: 0x${pc.toString(16)}`); return false; });
const bin = resolve(process.argv[3]), dir = mkdtempSync(join(tmpdir(), 'cmx-')), elf = join(dir, 'b.elf'), env = { ...process.env }; delete env.ELECTRON_RUN_AS_NODE;
const run = (t, a) => execFileSync(join(bin, `avr-${t}${process.platform === "win32" ? ".exe" : ""}`), a, { env, encoding: 'utf8' });
run('gcc', ['-mmcu=at90usb1286', '-Os', '-std=gnu99', '-Wall', '-Werror', '-nostartfiles', '-Wl,-e,0', '-Wl,-Ttext=0x18000', '-Wl,-Tdata=0x800100', ...['provision_identity', 'isp_read_data16', 'isp_write_cmd_data16'].map((n) => `-Wl,--defsym=${n}=${STOP}`), '-o', elf, fileURLToPath(here('../src/bootloader.c'))]);
const part = (n) => { const f = join(dir, n); run('objcopy', ['-O', 'binary', '-j', `.${n}`, elf, f]); return readFileSync(f); }, text = part('text'), data = part('data');
assert.deepEqual(data.subarray(0, 74), code.subarray(0x564, 0x5ae), 'descriptors');
const entry = parseInt(run('nm', [elf]).match(/([0-9a-f]+) T receive_record/)[1], 16);
const B = update('C', ({ c, d }, o) => { if (!o) { c.progBytes.set(text, 0x18000); d.set(data, 0x100); } d[1] = 0; c.SP = 0x20fd; d[0x20fe] = STOP / 2 >> 8; d[0x20ff] = STOP / 2 & 255; c.pc = entry / 2; }, (m, pc) => pc === STOP ? 'end' : false);
assert.deepEqual(B.flash, A.flash); assert.deepEqual(B.ops, A.ops);
console.log(`OK boot loader, original code and C: ${fw2.length / 258} records, flash equals the decoded image (${image.length} bytes); page erases ${A.ops[3]}, word loads ${A.ops[1]}, page writes ${A.ops[5]}`);
