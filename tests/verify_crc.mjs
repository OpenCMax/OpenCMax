// Verify that sub_10cf0 in the decoded full image is a standard CRC-32.
// Runs the ORIGINAL machine code in avr8js over random buffers and compares the
// result with (a) a reference built from the in-flash table and (b) the textbook
// reflected CRC-32 (poly 0xEDB88320, init/xorout 0xFFFFFFFF).
//
//   node tests/verify_crc.mjs [path-to-avr8js]
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { createRequire } from 'node:module';
import { resolve } from 'node:path';

const require = createRequire(import.meta.url);
const { CPU, avrInstruction } = require(process.argv[2] ? resolve(process.argv[2]) : 'avr8js');

const ENTRY = 0x10cf0;         // sub_10cf0 byte address
const TABLE = 0x10cb;          // CRC table byte address in flash
const trampoline = 0x80;       // word address for the synthetic CALL
const bufAddr = 0x600;         // SRAM buffer

const image = readFileSync(new URL('../build/v124.bin', import.meta.url));
const program = new Uint16Array(0x10000);
const cpu = new CPU(program, 0x2100);
cpu.progBytes.set(image, 0);

// Reference 1: CRC-32 driven by the table embedded in the firmware image.
const table = new Uint32Array(256);
for (let i = 0; i < 256; i++) {
  const o = TABLE + 4 * i;
  table[i] = (image[o] | image[o + 1] << 8 | image[o + 2] << 16 | image[o + 3] << 24) >>> 0;
}
const crcTable = (buf) => {
  let c = 0xffffffff;
  for (const b of buf) c = (c >>> 8) ^ table[(c ^ b) & 0xff];
  return (~c) >>> 0;
};
// Reference 2: textbook reflected CRC-32, no table from the image.
const std = new Uint32Array(256);
for (let i = 0; i < 256; i++) {
  let c = i;
  for (let k = 0; k < 8; k++) c = (c & 1) ? (0xedb88320 ^ (c >>> 1)) : (c >>> 1);
  std[i] = c >>> 0;
}
const crcStd = (buf) => {
  let c = 0xffffffff;
  for (const b of buf) c = (c >>> 8) ^ std[(c ^ b) & 0xff];
  return (~c) >>> 0;
};

function runDevice(buf) {
  cpu.reset();
  cpu.SP = 0x20ff;
  cpu.data.set(buf, bufAddr);
  cpu.dataView.setUint16(24, bufAddr, true); // a24 = buffer
  cpu.dataView.setUint16(22, buf.length, true); // a22 = length
  cpu.progMem[trampoline] = 0x940e;
  cpu.progMem[trampoline + 1] = ENTRY / 2;
  cpu.pc = trampoline;
  const ret = trampoline + 2;
  for (let s = 0; cpu.pc !== ret && s < 200000; s++) { avrInstruction(cpu); cpu.tick(); }
  assert.equal(cpu.pc, ret, 'function did not return');
  return (cpu.data[22] | cpu.data[23] << 8 | cpu.data[24] << 16 | cpu.data[25] << 24) >>> 0;
}

// The two reference implementations must agree -> the flash table IS the standard CRC-32 table.
assert.equal(table[1] >>> 0, std[1] >>> 0, 'flash table is not the CRC-32 table');

let rng = 0x12345678;
const rand = () => ((rng = (rng * 1103515245 + 12345) & 0x7fffffff) >> 8) & 0xff;
let n = 0;
for (const len of [0, 1, 2, 3, 4, 7, 8, 16, 19, 32, 63, 64, 100]) {
  for (let t = 0; t < 40; t++) {
    const buf = Uint8Array.from({ length: len }, rand);
    const dev = runDevice(buf);
    assert.equal(dev, crcTable(buf), `table mismatch len=${len}`);
    assert.equal(dev, crcStd(buf), `std CRC-32 mismatch len=${len}`);
    n++;
  }
}
console.log(`OK: sub_10cf0 == standard CRC-32 (poly 0xEDB88320), verified on ${n} random buffers`);
