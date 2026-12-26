#!/usr/bin/env python3
"""GPC VM opcode table (v1.24): resolves handlers and writes the decoded map.

Dispatch: gpc_runtime_step 0xd3ba -> __tablejump2__; 85 words at flash byte 0x3de,
index = opcode 0..0x54. Opcode 0x55 is inline at 0xead6, larger values reach 0xeb08.
Semantics were read from the handler bodies. Names are GPC-style labels, not source.
status: code = behaviour read from handler; lang = behaviour read, name from the GPC keyword list of CronusMAX PLUS (random: from its later list);
open = purpose not established. tests/verify_gpc_vm.mjs executes the originals.
"""
import io, os, re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TABLE = 0x3DE
# opcode: (length incl. opcode byte or 'flow', name, behaviour, status)
OPS = {
0x00:("flow","end","end of pass: LED blink tick 0xd00e(1, elapsed), return remap table 0x173d","code"),
0x01:(1,"main_begin","save IP to @0x143 and SP to @0x73b: later passes start here","code"),
0x02:(3,"remap","remap[b2] = &io[b1]; b1=0xff selects cell 36","lang"),
0x03:(2,"alloc","push b1 zero words","code"),
0x04:(3,"load","push var[imm16]","code"),
0x05:(3,"push","push imm16","code"),
0x06:(3,"store","var[imm16] = pop","code"),
0x07:(3,"store_if_idle","v = pop; if var[imm16] <= 0 then var[imm16] = v","code"),
0x08:("flow","jmp","IP = code + imm16","code"),
0x09:("flow","jz","pop; if zero IP = code + imm16, else IP += 3","code"),
0x0a:(1,"land","a && b","code"), 0x0b:(1,"lor","a || b","code"),
0x0c:(1,"eq","a == b","code"), 0x0d:(1,"ne","a != b","code"),
0x0e:(1,"lt","a < b","code"), 0x0f:(1,"le","a <= b","code"),
0x10:(1,"gt","a > b","code"), 0x11:(1,"ge","a >= b","code"),
0x12:(1,"add","a + b","code"), 0x13:(1,"sub","a - b","code"),
0x14:(1,"mul","a * b (16 bit)","code"), 0x15:(1,"div","a / b","code"),
0x16:(1,"lnot","!a","code"),
0x17:(1,"get_rtime","push int(elapsed_ticks / 15.525)","lang"),
0x18:(1,"set_val","io[id].cur = int8(v)","lang"),
0x19:(1,"get_val","io[id].cur","lang"), 0x1a:(1,"get_lval","io[id].prev","lang"),
0x1b:(1,"get_ptime","int(ticks_since(io[id].time) / 15.525)","lang"),
0x1c:(1,"event_press","prev == 0 && cur != 0","lang"),
0x1d:(1,"event_release","prev != 0 && cur == 0","lang"),
0x1e:(1,"turn_off","feedback[0] = 1 (same flag as Xbox One power packet)","lang"),
0x1f:(1,"swap","exchange io[a] and io[b], 4 bytes","lang"),
0x20:(1,"block","if ticks_since(io[id].time)/15.525 < ms then io[id].cur = 0","lang"),
0x21:(1,"sensitivity","io[id]: piecewise curve through midpoint, then scale percent","lang"),
0x22:(1,"set_led","led[n] = v, override = 1, drive PORTE","lang"),
0x23:(1,"get_led","led[n]","lang"),
0x24:(1,"set_rumble","rumble[n] = percent * 2.55, pending = 1","lang"),
0x25:(1,"get_rumble","rumble[n] / 2.55","lang"),
0x26:("flow","load_slot","load_gpc_slot_from_flash(top), end pass","lang"),
0x27:(1,"abs","|a|","code"),
0x28:(1,"reset_leds","restore led[] from the console values, override = 0","lang"),
0x29:(1,"block_rumble","clear rumble[], ignore console rumble","lang"),
0x2a:(1,"reset_rumble","clear rumble[], accept console rumble","lang"),
0x2b:(1,"vm_tctrl","word @0x140 = pop * 15.525","lang"),
0x2c:(1,"inv","-a","code"),
0x2d:(1,"wiir_offscreen","push io[28].time == 0xffff","lang"),
0x2e:(1,"pow","a ** b, 16 bit; b <= 0 gives 0","code"),
0x2f:(1,"isqrt","isqrt(|a|)","code"),
0x30:(1,"stickize","limit vector (io[x], io[y]) by radius","lang"),
0x31:(2,"unmap","remap[b1] = 0x737 (dummy); 0xff = all 30","lang"),
0x32:(1,"deadzone","x,y,rx,ry: push nonzero axes outwards by rx/ry, clamp to 100; rx = 101 means circular with radius ry","lang"),
0x33:(1,"mod","a % b","code"),
0x34:(1,"set_pvar","update_persistent_word; bit 15 of id selects slot*16+id","lang"),
0x35:(1,"get_pvar","read_persistent_word_in_range(id, min, max, default)","lang"),
0x36:("flow","call","5 bytes: target16, argc, returns_value; pushes BP and return offset","code"),
0x37:("flow","ret","2 bytes: b1 = value on stack; restores BP and IP","code"),
0x38:(3,"load_local","push local[imm16]","code"),
0x39:(3,"store_local","local[imm16] = pop","code"),
0x3a:(1,"set_ledx","blink led[n] given number of times","lang"),
0x3b:(1,"get_ledx","push remaining blink phases @0x13c","code"),
0x3c:(1,"get_console","console type @0x158 1/2/3/4 -> 1/2/4/5 (PS3/X360/PS4/XB1), else 0","code"),
0x3d:(1,"get_controller","0x559a high nibble -> 1..5 (PS3/X360/Wii/PS4/XB1), else 0","code"),
0x3e:(1,"lxor","!!a ^ !!b","code"),
0x3f:(3,"load_index","var[imm16 + top]","code"),
0x40:(3,"store_index","var[imm16 + i] = v","code"),
0x41:(1,"get_slot","push active slot @0x142","lang"),
0x42:(3,"set_bit","var[imm16] |= 1 << pop","code"),
0x43:(3,"clear_bit","var[imm16] &= ~(1 << pop)","code"),
0x44:(1,"test_bit","a & (1 << b)","code"),
0x45:(3,"set_bits","var[imm16] = (var & ~(mask<<sh)) | (val<<sh)","code"),
0x46:(1,"get_bits","(a & (mask << sh)) >> sh, arithmetic shift","code"),
0x47:(1,"load_i8","int8 at code + 3 + a","code"),
0x48:(1,"load_u8","uint8 at code + 3 + a","code"),
0x49:(1,"load_i16","int16 at code + 3 + a","code"),
0x4a:(3,"set_bit_local","as 0x42 on local","code"),
0x4b:(3,"clear_bit_local","as 0x43 on local","code"),
0x4c:(3,"set_bits_local","as 0x45 on local","code"),
0x4d:(3,"ps4_touchpad","DualShock 4 touch: b1 = 1/2/3 active,x,y of point 1; 0x10/0x20/0x30 of point 2; 0 without DS4","lang"),
0x4e:(1,"get_battery","push controller battery level @0x5a4, 0..10","lang"),
0x4f:(1,"nop","no operation","code"),
0x50:(1,"ps4_authtimeout","push @0x1de: PS4 authentication requests left before reconnect (starts at 22)","lang"),
0x51:(1,"output_reconnection","@0x159 = 0 and rebind console side via 0x2f24","lang"),
0x52:(1,"get_ctrlbutton","push EEPROM setting 0x40: cell that acts with Guide as the device button","lang"),
0x53:(2,"output_protocol","force console type (b1 >= 4: b1-1)","lang"),
0x54:(1,"ps4_set_touchpad","io[28].cur = a, io[29].cur = b, io[29].time = 0xffff","lang"),
0x55:(1,"random","0xcf78(a, b), seeded by TCNT1 (0x84)","lang"),
}


def main():
    img = open(os.path.join(ROOT, "build", "v124.bin"), "rb").read()
    asm = {}
    with io.open(os.path.join(ROOT, "docs", "reference", "v124.asm"), encoding="utf-8", errors="replace") as fh:
        for ln in fh:
            m = re.match(r"\s*([0-9a-f]+):\t[0-9a-f ]+\t(.*)", ln)
            if m:
                asm[int(m[1], 16)] = m[2].strip()
    at = [2 * int.from_bytes(img[TABLE + 2 * i:TABLE + 2 * i + 2], "little") for i in range(85)] + [0xEAD6]
    ends = sorted(at + [0xEB08, 0xEB82])
    out = os.path.join(ROOT, "docs", "reference")
    with io.open(os.path.join(out, "gpc_opcode_map.md"), "w", encoding="utf-8", newline="\n") as f, \
         io.open(os.path.join(out, "gpc_opcode_bodies.txt"), "w", encoding="utf-8", newline="\n") as b:
        f.write("# GPC VM opcode map, v1.24\n\nGenerated by tools/map_gpc_opcodes.py. `a`, `b` = operands in push order; "
                "len includes the opcode byte.\nStatus: code = read from handler, lang = name of the GPC language of CronusMAX PLUS, assigned by behaviour, number of arguments and result, open = purpose unknown.\n\n"
                "| op | handler | len | name | behaviour | status |\n|---|---|---|---|---|---|\n")
        for i, a in enumerate(at):
            n, name, what, st = OPS[i]
            f.write("| 0x%02x | 0x%05x | %s | %s | %s | %s |\n" % (i, a, n, name, what.replace("|", "\\|"), st))
            end = min(e for e in ends if e > a)
            b.write("; opcode 0x%02x  %s  handler 0x%05x\n" % (i, name, a))
            b.write("\n".join("    %05x: %s" % (x, asm[x]) for x in sorted(asm) if a <= x < end) + "\n\n")
    st = [v[3] for v in OPS.values()]
    print({s: st.count(s) for s in ("code", "lang", "open")})


if __name__ == "__main__":
    main()
