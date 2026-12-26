/* Reconstruction of the GPC virtual machine of CronusMAX PLUS v1.24 (gpc_runtime_step, 0xd3ba).
 * Behaviour is checked opcode by opcode against the
 * original machine code by tests/verify_gpc_vm_c.mjs; objects declared extern keep the original addresses. */
#include "version.h"
#include <stdint.h>
#include <string.h>
#include <avr/io.h>
#include <avr/eeprom.h>

typedef struct { int8_t cur, prev; uint16_t t; } io_cell;

/* One contiguous block @0x05a7. Global variables are the first words of the stack:
 * a script allocates them with OP_ALLOC before OP_MAIN_BEGIN. */
typedef struct {
    int16_t stack[128];        /* @0x05a7 */
    io_cell io[36];            /* @0x06a7, 30 used */
    io_cell zero;              /* @0x0737, always 0: target of unmapped outputs */
    int16_t *main_sp;          /* @0x073b */
    uint8_t code[4096];        /* @0x073d, copied from flash */
    io_cell *remap[30];        /* @0x173d, output n is taken from remap[n]; the original table has 37 entries */
} gpc_memory;

typedef struct {               /* @0x01e2 */
    uint8_t turn_off, led_console[4], led_override, led[4], led_changed;
    uint8_t rumble_blocked, rumble[4], rumble_changed, rumble_scale;
} feedback;

extern gpc_memory vm;
extern const uint8_t *main_ip; /* @0x0143, NULL = no script */
extern feedback *gpc_fb;           /* @0x0145 */
extern uint8_t active_slot;    /* @0x0142 */
extern int16_t period_offset;  /* @0x0140, ticks added to the 10 ms script period */
extern uint8_t blink_led, blink_left, console_forced, battery_level, auth_countdown;
extern int16_t blink_timer;

void leds_to_porte(feedback *f);                       /* 0x1b24 */
void set_console_type(uint8_t type, void *battery);    /* 0x31b6 */
uint8_t get_console_type(void);                        /* 0x321a */
uint8_t console_rebind(uint8_t now);                    /* 0x4340 */
uint8_t get_controller_type(void);                     /* 0x559a */
int16_t ps4_touch_query(uint8_t field);                /* 0x9a84 */
#if FIRMWARE_VERSION >= 150
int16_t extra_button_query(uint8_t field);             /* dualsense.c */
#define ps4_touch_query extra_button_query
#endif
void load_gpc_slot(uint8_t slot);                      /* 0xd15e */
uint8_t load_ctrl_button(void);                        /* 0x105a0 */

/* Names of built-in functions are those of the GPC language of CronusMAX PLUS; the assignment follows from behaviour,
 * number of arguments and result (disassembly/gpc_opcode_map.md). */
enum opcode {
    OP_END, OP_MAIN_BEGIN, OP_REMAP, OP_ALLOC, OP_LOAD, OP_PUSH, OP_STORE, OP_STORE_IF_IDLE, OP_JMP, OP_JZ,
    OP_LAND, OP_LOR, OP_EQ, OP_NE, OP_LT, OP_LE, OP_GT, OP_GE, OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_NOT,
    OP_GET_RTIME, OP_SET_VAL, OP_GET_VAL, OP_GET_LVAL, OP_GET_PTIME, OP_EVENT_PRESS, OP_EVENT_RELEASE,
    OP_TURN_OFF, OP_SWAP, OP_BLOCK, OP_SENSITIVITY, OP_SET_LED, OP_GET_LED, OP_SET_RUMBLE, OP_GET_RUMBLE,
    OP_LOAD_SLOT, OP_ABS, OP_RESET_LEDS, OP_BLOCK_RUMBLE, OP_RESET_RUMBLE, OP_VM_TCTRL, OP_INV, OP_WIIR_OFFSCREEN,
    OP_POW, OP_ISQRT, OP_STICKIZE, OP_UNMAP, OP_DEADZONE, OP_MOD, OP_SET_PVAR, OP_GET_PVAR, OP_CALL, OP_RET,
    OP_LOAD_LOCAL, OP_STORE_LOCAL, OP_SET_LEDX, OP_GET_LEDX, OP_GET_CONSOLE, OP_GET_CONTROLLER, OP_LXOR,
    OP_LOAD_INDEX, OP_STORE_INDEX, OP_GET_SLOT, OP_SET_BIT, OP_CLEAR_BIT, OP_TEST_BIT, OP_SET_BITS, OP_GET_BITS,
    OP_DATA_I8, OP_DATA_U8, OP_DATA_I16, OP_SET_BIT_LOCAL, OP_CLEAR_BIT_LOCAL, OP_SET_BITS_LOCAL,
    OP_PS4_TOUCHPAD, OP_GET_BATTERY, OP_NOP, OP_PS4_AUTHTIMEOUT, OP_OUTPUT_RECONNECTION, OP_GET_CTRLBUTTON, OP_OUTPUT_PROTOCOL, OP_PS4_SET_TOUCHPAD, OP_RANDOM
};

#define TICKS_PER_MS 15.525f
#define PVAR_COUNT 176                     /* 9 slots x 16 + common, EEPROM 0x0100 */

static uint16_t ticks_since(uint16_t now, uint16_t then) {
    return now >= then ? now - then : now + (0xffff - then);
}

static uint16_t isqrt16(uint16_t v) {                                    /* 0xcf14 */
    uint16_t root = 0, bit = 0x4000;
    while (bit > v) bit >>= 2;
    for (; bit; bit >>= 2) {
        if (v >= root + bit) { v -= root + bit; root += bit << 1; }
        root >>= 1;
    }
    return root;
}

static int8_t clamp100(int16_t v) { return v > 100 ? 100 : v < -100 ? -100 : v; }
static int16_t iabs(int16_t v) { return v < 0 ? -v : v; }
static uint16_t shl(uint16_t v, int8_t n) { while (--n >= 0) v <<= 1; return v; }
static int16_t asr(int16_t v, int8_t n) { while (--n >= 0) v >>= 1; return v; }

/* The only entropy is the running timer; the result can exceed hi by one at the top of the range. */
static int16_t random_range(int16_t lo, int16_t hi) {                    /* 0xcf78 */
    uint16_t range = hi + 1 - lo, t;
    if (!range) return lo;
    t = TCNT1;
    t = (t >> ((t & 1) + 1)) | ((t ^ t >> 1 ^ t >> 2 ^ t >> 3) & 1) << 15;
    return t / (0xffff / range) + lo;
}

void rumble_reset(void) {                                         /* 0xcff6 */
    memset(gpc_fb->rumble, 0, 4);
    gpc_fb->rumble_changed = 1;
    gpc_fb->rumble_blocked = 0;
}

static void blink_start(int8_t led, uint8_t times) {                     /* 0xd00e, mode 0 */
    blink_timer = 0;
    blink_led = led;
    memset(gpc_fb->led, 0, 4);
    blink_left = 0;
    if (led >= 0) { gpc_fb->led[led] = 1; blink_left = times * 2; }
    gpc_fb->led_override = 1;
    gpc_fb->led_changed = 1;
    leds_to_porte(gpc_fb);
}

static void blink_tick(uint16_t elapsed) {                               /* 0xd00e, mode 1 */
    if (!blink_left) return;
    blink_timer -= elapsed;
    if (blink_timer > 0) return;
    blink_left--;
    if (blink_left & 1) { blink_timer = 4036; gpc_fb->led[(int8_t)blink_led] = 1; }     /* on, 260 ms */
    else { blink_timer = 3105; gpc_fb->led[(int8_t)blink_led] = 0; }                    /* off, 200 ms */
    gpc_fb->led_changed = 1;
    leds_to_porte(gpc_fb);
}

void leds_reset(void) {                                           /* 0xd0f2 */
    if (!gpc_fb->led_override) return;
    blink_start(-1, 0);
    memcpy(gpc_fb->led, gpc_fb->led_console, 4);
    gpc_fb->led_changed = 1;
    gpc_fb->led_override = 0;
    leds_to_porte(gpc_fb);
}

/* Moves the middle of the axis range to "mid", then scales by "percent"; 0 skips a step. */
static void sensitivity(io_cell *c, int16_t mid, int16_t percent) {      /* 0xdb62 */
    int16_t v = c->cur, a = iabs(v);
    if (!v) return;
    if (mid) {
        a = mid >= a ? a * 50 / mid : (a - mid) * 50 / (100 - mid) + 50;
        v = v > 0 ? a : -a;
    }
    if (percent) v = (int16_t)(v * percent) / 100;
    c->cur = clamp100(v);
}

/* Limits the stick vector to "percent" of its longer component. */
static void stickize(io_cell *x, io_cell *y, int16_t percent) {          /* 0xdf3c */
    int8_t ax = x->cur < 0 ? -x->cur : x->cur, ay = y->cur < 0 ? -y->cur : y->cur, m = ay >= ax ? ay : ax;
    int16_t radius = (int16_t)(m * percent) / 100;
    uint16_t len = isqrt16((uint16_t)(ax * ax) + (uint16_t)(ay * ay));
    if ((uint16_t)radius >= len) return;
    x->cur = (int16_t)(x->cur * radius) / (int16_t)len;
    y->cur = (int16_t)(y->cur * radius) / (int16_t)len;
}

static void push_out(io_cell *c, int8_t v, int16_t by) {
    if (v) c->cur = clamp100(v > 0 ? v + by : v - by);
}

static void deadzone(io_cell *x, io_cell *y, int16_t rx, int16_t ry) {   /* 0xe076 */
    int8_t vx = x->cur, vy = y->cur;
    if (rx == 101) {                                                     /* circular */
        int16_t len = isqrt16((uint16_t)(vx * vx) + (uint16_t)(vy * vy)), r = ry;
        if (!len) return;
        rx = iabs((int16_t)(vx * r) / len);
        ry = iabs((int16_t)(vy * r) / len);
    }
    push_out(x, vx, rx);
    push_out(y, vy, ry);
}

static uint8_t pvar_id(int16_t id) {                                     /* bit 15: slot private variable */
    return id < 0 ? (id & 0x7fff) + active_slot * 16 : id;
}

static void pvar_write(uint8_t id, uint16_t v) {                         /* 0x1099a */
    uint16_t addr = 0x100 + 2 * id;
    if (id < PVAR_COUNT && eeprom_read_word((const uint16_t *)addr) != v) eeprom_write_word((uint16_t *)addr, v);
}

static int16_t pvar_read(uint8_t id, int16_t min, int16_t max, int16_t def) {    /* 0x1094c */
    int16_t v;
    if (id >= PVAR_COUNT) return def;
    v = eeprom_read_word((const uint16_t *)(0x100 + 2 * id));
    return v < min || v > max ? def : v;
}

static void set_bits(int16_t *dst, uint16_t val, int8_t sh, uint16_t mask) {
    *dst = (*dst & ~shl(mask, sh)) | shl(val, sh);
}

/* Runs the script once. in: 30 fresh controller cells; now, elapsed: timer ticks (15.525 per ms). */
io_cell **gpc_runtime_step(const io_cell *in, uint16_t now, uint16_t elapsed) {
    const uint8_t *ip = main_ip;
    int16_t *sp, *bp;
    memcpy(vm.io, in, 30 * sizeof(io_cell));
    if (!ip) return vm.remap;
    bp = sp = vm.main_sp;

#define IMM16   (ip[1] | ip[2] << 8)
#define GLOBAL  vm.stack[(uint16_t)IMM16]
#define LOCAL   bp[(uint16_t)IMM16]
#define PUSH(v) (*sp++ = (v))
#define POP()   (*--sp)
#define TOP     sp[-1]
#define NEXT(n) ip += (n); break
#define BINARY(expr) { int16_t b = POP(), a = TOP; TOP = (expr); NEXT(1); }
#define CELL(n) (&vm.io[n])

    for (;;) switch (*ip) {
    case OP_END: blink_tick(elapsed); return vm.remap;
    case OP_MAIN_BEGIN: ip++; main_ip = ip; vm.main_sp = bp = sp; break;
    case OP_REMAP: vm.remap[ip[2]] = ip[1] == 0xff ? &vm.zero : CELL(ip[1]); NEXT(3);
    case OP_UNMAP:
        if (ip[1] == 0xff) { uint8_t i; for (i = 0; i < 30; i++) vm.remap[i] = &vm.zero; }
        else vm.remap[ip[1]] = &vm.zero;
        NEXT(2);
    case OP_NOP: NEXT(1);

    /* stack, variables, constant data */
    case OP_ALLOC: memset(sp, 0, ip[1] * 2); sp += ip[1]; NEXT(2);
    case OP_PUSH: PUSH(IMM16); NEXT(3);
    case OP_LOAD: PUSH(GLOBAL); NEXT(3);
    case OP_STORE: GLOBAL = POP(); NEXT(3);
    case OP_STORE_IF_IDLE: { int16_t v = POP(); if (GLOBAL <= 0) GLOBAL = v; NEXT(3); }
    case OP_LOAD_INDEX: TOP = vm.stack[(uint16_t)(IMM16 + TOP)]; NEXT(3);
    case OP_STORE_INDEX: { int16_t v = POP(), i = POP(); vm.stack[(uint16_t)(IMM16 + i)] = v; NEXT(3); }
    case OP_LOAD_LOCAL: PUSH(LOCAL); NEXT(3);
    case OP_STORE_LOCAL: LOCAL = POP(); NEXT(3);
    case OP_DATA_I8: TOP = (int8_t)vm.code[TOP + 3]; NEXT(1);
    case OP_DATA_U8: TOP = vm.code[TOP + 3]; NEXT(1);
    case OP_DATA_I16: TOP = vm.code[TOP + 3] | vm.code[TOP + 4] << 8; NEXT(1);

    /* control flow */
    case OP_JMP: ip = vm.code + IMM16; break;
    case OP_JZ: if (POP()) { NEXT(3); } ip = vm.code + IMM16; break;
    case OP_CALL: {                       /* target16, argc, returns_value; the caller has pushed the arguments */
        uint16_t frame = (uint16_t)((bp - vm.main_sp) & 0x7fff) | (uint16_t)(ip[4] & 1) << 15;
        bp = sp - ip[3];
        PUSH(frame);
        PUSH(ip + 5 - vm.code);
        ip = vm.code + IMM16;
        break; }
    case OP_RET: {                        /* operand: a value is on the stack */
        int16_t value = ip[1] ? POP() : 0;
        uint16_t ret = POP(), frame = POP();
        sp = bp;
        if (frame & 0x8000) PUSH(value);
        bp = (int16_t *)((uint8_t *)vm.main_sp + (uint16_t)(frame << 1));
        ip = vm.code + ret;
        break; }

    /* arithmetic, 16 bit */
    case OP_LAND: BINARY(a && b)
    case OP_LOR:  BINARY(a || b)
    case OP_LXOR: BINARY(!a != !b)
    case OP_EQ:   BINARY(a == b)
    case OP_NE:   BINARY(a != b)
    case OP_LT:   BINARY(a < b)
    case OP_LE:   BINARY(a <= b)
    case OP_GT:   BINARY(a > b)
    case OP_GE:   BINARY(a >= b)
    case OP_ADD:  BINARY(a + b)
    case OP_SUB:  BINARY(a - b)
    case OP_MUL:  BINARY(a * b)
    case OP_DIV:  BINARY(a / b)
    case OP_MOD:  BINARY(a % b)
    case OP_POW: { int16_t *n = --sp, a = TOP, r = *n > 0; for (; *n > 0; --*n) r *= a; TOP = r; NEXT(1); }   /* counts down in the stack */
    case OP_NOT:   TOP = !TOP; NEXT(1);
    case OP_INV:   TOP = -TOP; NEXT(1);
    case OP_ABS:   TOP = iabs(TOP); NEXT(1);
    case OP_ISQRT: TOP = isqrt16(iabs(TOP)); NEXT(1);
    case OP_RANDOM: BINARY(random_range(a, b))
    case OP_TEST_BIT: BINARY(a & shl(1, b))
    case OP_SET_BIT: { uint16_t m = shl(1, POP()); GLOBAL |= m; NEXT(3); }
    case OP_CLEAR_BIT: { uint16_t m = shl(1, POP()); GLOBAL &= ~m; NEXT(3); }
    case OP_SET_BIT_LOCAL: { uint16_t m = shl(1, POP()); LOCAL |= m; NEXT(3); }
    case OP_CLEAR_BIT_LOCAL: { uint16_t m = shl(1, POP()); LOCAL &= ~m; NEXT(3); }
    case OP_SET_BITS: sp -= 3; set_bits(&GLOBAL, sp[0], sp[1], sp[2]); NEXT(3);
    case OP_SET_BITS_LOCAL: sp -= 3; set_bits(&LOCAL, sp[0], sp[1], sp[2]); NEXT(3);
    case OP_GET_BITS: sp -= 2; TOP = asr(TOP & shl(sp[1], sp[0]), sp[0]); NEXT(1);

    /* inputs and outputs */
    case OP_GET_VAL: TOP = CELL(TOP)->cur; NEXT(1);
    case OP_GET_LVAL: TOP = CELL(TOP)->prev; NEXT(1);
    case OP_SET_VAL: { int16_t v = POP(); CELL(POP())->cur = v; NEXT(1); }
    case OP_GET_PTIME: TOP = (int16_t)(int32_t)(ticks_since(now, CELL(TOP)->t) / TICKS_PER_MS); NEXT(1);
    case OP_GET_RTIME: PUSH((int16_t)(int32_t)(elapsed / TICKS_PER_MS)); NEXT(1);
    case OP_EVENT_PRESS: TOP = CELL(TOP)->cur && !CELL(TOP)->prev; NEXT(1);
    case OP_EVENT_RELEASE: TOP = !CELL(TOP)->cur && CELL(TOP)->prev; NEXT(1);
    case OP_SWAP: { io_cell *b = CELL(POP()), *a = CELL(POP()), t = *a; *a = *b; *b = t; NEXT(1); }
    case OP_BLOCK: { int16_t ms = POP(); io_cell *c = CELL(POP());
        if (ticks_since(now, c->t) / TICKS_PER_MS < ms) c->cur = 0;
        NEXT(1); }
    case OP_SENSITIVITY: sp -= 3; sensitivity(CELL(sp[0]), sp[1], sp[2]); NEXT(1);
    case OP_STICKIZE: sp -= 3; stickize(CELL(sp[0]), CELL(sp[1]), sp[2]); NEXT(1);
    case OP_DEADZONE: sp -= 4; deadzone(CELL(sp[0]), CELL(sp[1]), sp[2], sp[3]); NEXT(1);
    case OP_PS4_SET_TOUCHPAD: vm.io[29].t = 0xffff; vm.io[29].cur = POP(); vm.io[28].cur = POP(); NEXT(1);
    case OP_WIIR_OFFSCREEN: PUSH(vm.io[28].t == 0xffff); NEXT(1);
    case OP_PS4_TOUCHPAD: PUSH(ps4_touch_query(ip[1])); NEXT(3);

    /* LEDs and rumble */
    case OP_SET_LED: { uint8_t v = POP(); gpc_fb->led[POP()] = v; gpc_fb->led_changed = 1; gpc_fb->led_override = 1; leds_to_porte(gpc_fb); NEXT(1); }
    case OP_GET_LED: TOP = gpc_fb->led[TOP]; NEXT(1);
    case OP_RESET_LEDS: leds_reset(); NEXT(1);
    case OP_SET_LEDX: { uint8_t times = POP(); blink_start(POP(), times); NEXT(1); }
    case OP_GET_LEDX: PUSH(blink_left); NEXT(1);
    case OP_SET_RUMBLE: { int16_t v = POP(); gpc_fb->rumble[POP()] = (uint8_t)(uint32_t)(v * 2.55f); gpc_fb->rumble_changed = 1; NEXT(1); }
    case OP_GET_RUMBLE: TOP = (int16_t)(int32_t)(gpc_fb->rumble[TOP] / 2.55f); NEXT(1);
    case OP_BLOCK_RUMBLE: rumble_reset(); gpc_fb->rumble_blocked = 1; NEXT(1);
    case OP_RESET_RUMBLE: rumble_reset(); NEXT(1);

    /* device */
    case OP_TURN_OFF: gpc_fb->turn_off = 1; NEXT(1);
    case OP_VM_TCTRL: period_offset = (int16_t)(int32_t)(POP() * TICKS_PER_MS); NEXT(1);
    case OP_SET_PVAR: { int16_t v = POP(); pvar_write(pvar_id(POP()), v); NEXT(1); }
    case OP_GET_PVAR: sp -= 3; TOP = pvar_read(pvar_id(TOP), sp[0], sp[1], sp[2]); NEXT(1);
    case OP_GET_SLOT: PUSH(active_slot); NEXT(1);
    case OP_LOAD_SLOT: load_gpc_slot(TOP); blink_tick(elapsed); return vm.remap;
    case OP_GET_CONSOLE: { uint8_t t = get_console_type(); PUSH(t > 4 ? 0 : t > 2 ? t + 1 : t); NEXT(1); }
    case OP_GET_CONTROLLER: { uint8_t t = get_controller_type() >> 4; PUSH(t > 5 ? 0 : t); NEXT(1); }
    case OP_OUTPUT_PROTOCOL: { uint8_t t = ip[1]; console_forced = 1; set_console_type(t >= 4 ? t - 1 : t, 0); NEXT(2); }
    case OP_GET_BATTERY: PUSH(battery_level); NEXT(1);
    case OP_PS4_AUTHTIMEOUT: PUSH(auth_countdown); NEXT(1);
    case OP_OUTPUT_RECONNECTION: console_rebind(1); NEXT(1);
    case OP_GET_CTRLBUTTON: PUSH(load_ctrl_button()); NEXT(1);

    default:                              /* corrupted script: switch to the empty slot */
        load_gpc_slot(0);
        blink_tick(elapsed);
        return vm.remap;
    }
}

uint8_t get_active_slot(void) { return active_slot; }                     /* 0xcf08 */
io_cell **gpc_outputs(void) { return vm.remap; }                         /* 0xcf0e */
