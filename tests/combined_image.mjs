// Links reconstructed C at 0x18000 into a copy of the original v1.24 image, keeping the original RAM map, so original
// and C versions run on the same CPU model and all of RAM and EEPROM can be compared.
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { mkdtempSync, readFileSync, readdirSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { createRequire } from 'node:module';
import { join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
const { CPU, avrInstruction } = createRequire(import.meta.url)(resolve(process.argv[2]));
export function build(files, ram, funcs) {
  const bin = resolve(process.argv[3]), dir = mkdtempSync(join(tmpdir(), 'cmx-')), env = { ...process.env }; delete env.ELECTRON_RUN_AS_NODE;
  const run = (t, a) => execFileSync(join(bin, `avr-${t}${process.platform === "win32" ? ".exe" : ""}`), a, { env, encoding: 'utf8' });
  const elf = join(dir, 'v.elf'), out = join(dir, 'v.bin');
  const defs = [...Object.entries(ram).map(([k, a]) => [k, 0x800000 + a]), ...Object.entries(funcs)].map(([k, a]) => `-Wl,--defsym=${k}=${a}`);
  run('gcc', ['-mmcu=at90usb1286', '-Os', '-std=gnu99', '-Wall', '-Werror', '-fno-jump-tables', '-fno-tree-switch-conversion', '-nostartfiles', '-Wl,-e,0', '-Wl,-Ttext=0x18000', ...defs, '-o', elf,
    ...files.map((f) => fileURLToPath(new URL(`../src/${f}`, import.meta.url))), '-lm']);
  run('objcopy', ['-O', 'binary', '-j', '.text', elf, out]);
  assert.doesNotMatch(run('objdump', ['-h', elf]), /\.(data|bss|rodata)\s+0*[1-9a-f]/, 'C code must not own RAM');
  const fw = readFileSync(new URL('../build/v124.bin', import.meta.url)), code = readFileSync(out);
  assert.ok(fw.length <= 0x18000 || fw.subarray(0x18000).every((x) => x === 255 || !x));
  const sym = Object.fromEntries(run('nm', [elf]).split(/\r?\n/).map((l) => l.split(' ')).filter((p) => p.length === 3).map((p) => [p[2], parseInt(p[0], 16)]));
  return { fw, code, sym };
}
// Links the C model at address 0. The absent parameter supplies addresses for routines outside the model
// (chip and fuse checks, firmware CRC and session allocation).
export function link(absent, version = 124) {
  const bin = resolve(process.argv[3]), dir = mkdtempSync(join(tmpdir(), 'cmx-')), env = { ...process.env }; delete env.ELECTRON_RUN_AS_NODE;
  const run = (t, a) => execFileSync(join(bin, `avr-${t}${process.platform === "win32" ? ".exe" : ""}`), a, { env, encoding: 'utf8' }), root = fileURLToPath(new URL('../', import.meta.url)), src = join(root, 'src');
  const elf = join(dir, 'f.elf'), out = join(dir, 'f.bin'), image = join(root, `build/v${version}.bin`).replaceAll('\\', '/');
  run('gcc', ['-mmcu=at90usb1286', '-Os', '-std=gnu99', '-Wall', '-Werror', '-fno-jump-tables', '-fno-tree-switch-conversion', '-nostartfiles', `-DFIRMWARE="${image}"`, `-DFIRMWARE_VERSION=${version}`, '-Wl,-e,0', '-Wl,--section-start=.boot=0', '-Wl,-Ttext=0x1800',
    ...Object.entries(absent).map(([k, a]) => `-Wl,--defsym=${k}=${a}`), '-o', elf, ...readdirSync(src).filter((f) => /\.(c|S)$/.test(f) && f !== 'bootloader.c').map((f) => join(src, f)), join(src, 'third_party/usb_rawhid.c'), join(src, 'ram_map.ld'), '-lm']);
  assert.doesNotMatch(run('objdump', ['-h', elf]), /\.(data|bss|rodata)\s+0*[1-9a-f]/, 'RAM must come from ram_map.ld');
  run('objcopy', ['-O', 'binary', '-j', '.boot', '-j', '.text', elf, out]);
  const sym = Object.fromEntries(run('nm', [elf]).split(/\r?\n/).map((l) => l.split(' ')).filter((p) => p.length === 3).map((p) => [p[2], parseInt(p[0], 16)]));
  return { fw: readFileSync(out), code: Buffer.alloc(0), sym };
}
export function machine({ fw, code }) {
  const c = new CPU(new Uint16Array(0x10000), 0x2100), TR = 0xf800; c.progBytes.set(fw, 0); c.progBytes.set(code, 0x18000);
  const m = { c, ee: new Uint8Array(4096), log: [], w: (a, v) => c.dataView.setUint16(a, v & 0xffff, true) };
  c.writeHooks[0x3f] = (v) => { const a = (c.data[0x41] | c.data[0x42] << 8) & 0xfff; if (v & 1) c.data[0x40] = m.ee[a]; if (v & 2) { m.ee[a] = c.data[0x40]; m.log.push(a); } c.data[0x3f] = v & ~7; return true; };
  // hooks: address -> (cpu, machine) => return value in r24, or undefined
  m.call = (entry, regs, hooks = new Map(), watch) => {
    for (const [r, v] of regs) m.w(r, v);
    c.SP = 0x20ff; c.progMem[TR] = 0x940e; c.progMem[TR + 1] = entry / 2; c.pc = TR;
    for (let n = 0; c.pc !== TR + 2; n++) {
      assert.ok(n < 3e6, `no return, pc 0x${(c.pc * 2).toString(16)}`);
      const h = hooks.get(c.pc * 2);
      if (h) { const v = h(c, m), sp = c.SP; if (v !== undefined) c.data[24] = v; c.pc = c.data[sp + 1] << 8 | c.data[sp + 2]; c.SP = sp + 2; continue; }
      if (watch) watch(c); avrInstruction(c); c.tick();
    }
    return c.data[24] | c.data[25] << 8;
  };
  return m;
}
export function random(seed) { return (n) => ((seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0) >>> 9) % n; }
// Which instructions of the original were executed: seen = Set of word addresses, ranges = [[start, end), ...] in bytes
export function coverage(seen, ranges, version = 124) {
  const asm = readFileSync(new URL('../docs/reference/v124.asm', import.meta.url), 'utf8'), gaps = []; let all = 0, hit = 0;
  for (const [, a] of asm.matchAll(/^\s*([0-9a-f]+):\t/gm)) {
    const x = parseInt(a, 16); if (!ranges.some(([s, e]) => x >= s && x < e)) continue;
    all++; if (seen.has(x / 2)) { hit++; continue; }
    const g = gaps.at(-1); if (g && g[2] === all - 1) { g[1] = x; g[2] = all; } else gaps.push([x, x, all]);
  }
  return { percent: (100 * hit / all).toFixed(1), gaps: gaps.map(([s, e]) => `${s.toString(16)}-${e.toString(16)}`) };
}
// ISP1161 model: every bus access is logged, reads return the scripted queue
export function bus(m) {
  const { c } = m; let last = 3;
  c.writeHooks[0x2e] = (v) => { if (!(v & 1) && last & 1) m.log.push('w', c.data[0x2b] & 9, c.data[0x22] | c.data[0x28] << 8, c.data[0x21], c.data[0x27]);
    if (!(v & 2) && last & 2) { const x = m.rx.length ? m.rx.shift() : 0; m.pin = x; m.log.push('r', c.data[0x2b] & 9, c.data[0x21], c.data[0x27]); } last = v; c.data[0x2e] = v; return true; };
  c.readHooks[0x20] = () => m.pin & 255; c.readHooks[0x26] = () => m.pin >> 8;
}
