/* Reconstruction of the PC PROG link of CronusMAX PLUS v1.24: command handler and replies 0xef60-0x104f0, script
 * upload and unload 0xceb6, 0xd130, 0xd252-0xd3ba.
 * The USB driver below it (0x2394-0x2a84) is not repeated here: it is the public RawHID example of PJRC
 * (usb_rawhid.c, Copyright (c) 2009 PJRC.COM, MIT licence) with one addition, see usb_device_stack.md.
 * device_identity_check() marks the location of the inline chip check in v1.24 after commands
 * 0x03 (first packet), 0x07, 0xfa and 0xff. The C model does not implement this check.
 * Checked by tests/verify_system.mjs against the original machine code. */
#include "version.h"
#include <stdint.h>
#include <string.h>
#include <avr/io.h>
#include <avr/boot.h>
#include <avr/eeprom.h>
#include <avr/interrupt.h>
#include <avr/pgmspace.h>
#include <avr/wdt.h>

typedef struct { int8_t cur, prev; uint16_t t; } io_cell;
typedef struct {
    int16_t stack[128]; io_cell io[36], zero; int16_t *main_sp; uint8_t code[4096]; io_cell *remap[37];
} gpc_memory;                                                            /* @0x05a7 */
typedef struct {
    uint8_t turn_off, led_console[4], led_override, led[4], led_changed;
    uint8_t rumble_blocked, rumble[4], rumble_changed, rumble_scale;
} feedback;
typedef struct { uint8_t raw, level, charging, changed; } pad_battery;
typedef struct { uint8_t *id; uint8_t crc_done; uint8_t crc[4]; uint32_t start, left; } session_info;

extern gpc_memory vm;
extern const uint8_t *main_ip;        /* @0x0143 */
extern feedback *gpc_fb;                  /* @0x0145 */
extern uint8_t active_slot;           /* @0x0142, 10 = uploaded from the PC */
extern int16_t period_offset;         /* @0x0140 */
extern uint8_t console_forced;        /* @0x013f */
extern uint16_t upload_pos;           /* @0x013d */
extern uint8_t pc_flags;              /* @0x014e */
extern session_info *session;         /* @0x0153, allocated at start */
extern uint8_t led_mode, led_brightness, idle_minutes;
extern uint8_t packet[64];            /* @0x1789, request and reply: command, length (2), first, data */

static uint16_t word(const uint8_t *p) { return p[0] | p[1] << 8; }

enum { PC_MONITOR = 1, PC_SCRIPT = 2, PC_HOLD = 4 };                     /* HOLD: slot writing, scripts do not run */
enum { UPLOADED = 10 };

uint8_t usb_configured(void);                                            /* 0x23c0 */
int8_t usb_rawhid_recv(uint8_t *p, uint8_t timeout);                     /* 0x23c6 */
int8_t usb_rawhid_send(const uint8_t *p, uint8_t timeout);               /* 0x2558 */
void set_console_type(uint8_t type, pad_battery *b);                     /* 0x31b6 */
uint8_t get_console_type(void);                                          /* 0x321a */
feedback *feedback_resend(uint8_t now);                                  /* 0x4324 */
void turn_off_pad(void);                                                 /* 0x4338 */
uint8_t get_pad_status(void);                                            /* 0x5568 */
uint8_t get_controller_type(void);                                       /* 0x559a */
pad_battery *battery_resend(uint8_t now);                                /* 0x770e */
void usb_host_task(uint8_t restart);                                     /* 0x7c1a */
uint8_t ps3_pair(void);                                                  /* 0xa3b0 */
void bt_load_rumble_mode(void);                                          /* 0xaf6e */
void leds_to_porte(feedback *f);                                         /* 0x1b24 */
void rumble_reset(void);                                                 /* 0xcff6 */
void leds_reset(void);                                                   /* 0xd0f2 */
void load_gpc_slot(uint8_t slot);                                        /* 0xd15e */
void button_set(uint8_t state);                                          /* 0xebc6 */
const void *find_animation(uint8_t n);                                   /* 0xec86 */
void animate(const void *a);                                             /* 0xee58 */
uint16_t isp_read_data16(uint16_t cmd);                                  /* 0x2080 */
void device_identity_check(void);                                        /* not reconstructed */
void enter_bootloader(void);                                             /* 0x1f800 */
void firmware_crc_step(void);                                            /* 0x10c36, one flash byte per pass, not reconstructed */
uint8_t load_console(void), load_discovery(void), load_ctrl_button(void), load_remember_slot(void), load_ps3_auto_pair(void),
    load_bt_rumble(void), load_options(void), load_ps4_reconnect(void), load_last_slot(void), load_unknown_64(void), is_locked(void);
uint8_t save_console(uint8_t), save_discovery(uint8_t), save_bt_rumble(uint8_t), save_options(uint8_t), save_ps4_reconnect(uint8_t);
void save_ctrl_button(uint8_t), save_remember_slot(uint8_t), save_ps3_auto_pair(uint8_t), save_idle_minutes(uint8_t),
    save_led_settings(uint8_t mode, uint8_t brightness), save_locked(uint8_t), erase_slots(void);
uint8_t load_host_address(uint8_t *p);
uint16_t slot_size(uint8_t index), read_slot_record(uint8_t index, uint8_t *p);

/* ---- script control --------------------------------------------------------------------------------- */

void gpc_init(feedback *f) {                                             /* 0xceb6 */
    uint8_t i;
    if (f) gpc_fb = f;
    main_ip = 0;
    vm.main_sp = vm.stack;
    active_slot = 0;
    period_offset = 0;
    memset(vm.io, 0, sizeof vm.io + sizeof vm.zero);
    for (i = 0; i < 37; i++) vm.remap[i] = &vm.io[i];
}

void pc_script_gone(void) { pc_flags &= ~PC_SCRIPT; }                    /* 0xef6c */
uint8_t pc_status(void) { return pc_flags; }                             /* 0xef66 */

void gpc_unload(void) {                                                  /* 0xd130 */
    pc_script_gone();
    gpc_init(0);
    leds_reset();
    rumble_reset();
    if (console_forced) { set_console_type(load_console(), 0); console_forced = 0; }
}

void gpc_next_slot(void) {                                               /* 0xd252, past the last one = no script */
    uint8_t slot = active_slot;
    do if (++slot > 9) { slot = 0; break; } while (!slot_size(slot - 1));
    load_gpc_slot(slot);
}

/* The total size comes with every packet and is not checked against the 4096-byte code buffer. */
static uint8_t gpc_upload(uint16_t total, const uint8_t *data, uint8_t first) {                /* 0xd278 */
    uint16_t n = 60;
    if (first) { upload_pos = 0; gpc_unload(); }
    if (upload_pos + 60 >= total) { n = total - upload_pos; main_ip = vm.code; vm.main_sp = vm.stack; }
    memcpy(vm.code + upload_pos, data, n);
    upload_pos += n;
    active_slot = UPLOADED;
    return 1;
}

/* The PC plays a pad: optional block of LED and rumble commands, then 36 controls */
static void pc_controls(const uint8_t *p) {                              /* 0xd2fc */
    uint8_t i;
    if (p[0] == 0xff) {
        if (p[1] != 1) return;
        if (p[2] == 1) { memcpy(gpc_fb->led, p + 3, 4); gpc_fb->led_changed = gpc_fb->led_override = 1; leds_to_porte(gpc_fb); }
        if (p[7] == 1) leds_reset();
        if (p[8] == 1) { memcpy(gpc_fb->rumble, p + 9, 4); gpc_fb->rumble_changed = 1; }
        if (p[13] == 1) rumble_reset();
        if (p[14] == 1) { rumble_reset(); gpc_fb->rumble_blocked = 1; }
        if (p[15] == 1) gpc_fb->turn_off = 1;
        p += 16;
    }
    for (i = 0; i < 36; i++) vm.io[i].cur = p[i];
}

/* ---- replies ---------------------------------------------------------------------------------------- */

static uint8_t reply(uint8_t cmd, uint16_t len) {
    packet[0] = cmd; packet[1] = len; packet[2] = len >> 8; packet[3] = 1;
    return usb_rawhid_send(packet, 100) > 0;
}

uint8_t pc_send_input(uint16_t loop_ticks, uint8_t status_unused, const io_cell *io) {         /* 0xef78 */
    feedback *f = feedback_resend(0);
    pad_battery *b = battery_resend(0);
    uint8_t *p = packet + 4, i;
    uint16_t period = 155.25f + period_offset;
    memcpy(p, &loop_ticks, 2);                                           /* time the last pass has taken */
    p[2] = active_slot;
    p[3] = get_controller_type();
    p[4] = get_console_type();
    memcpy(p + 5, f->led, 4);
    memcpy(p + 9, f->rumble, 4);
    p[13] = b->charging ? 127 : b->level;
    for (i = 0; i < 30; i++) p[14 + i] = io[i].cur;
    memcpy(p + 44, &period, 2);
    return reply(1, 46);
}

void pc_send_output(io_cell *const *out) {                               /* 0xf0b4, what the console gets */
    uint8_t i;
    for (i = 0; i < 36; i++) packet[4 + i] = out[i]->cur;
    reply(2, 36);
}

static void send_settings(void) {                                        /* 0xf100, same order as command 6 */
    uint8_t *p = packet + 4;
    p[0] = load_console();
    p[1] = load_discovery();
    p[2] = load_ctrl_button();
    p[3] = load_remember_slot();
    p[4] = load_ps3_auto_pair();
    p[5] = load_bt_rumble();
    p[6] = load_options();
    p[7] = led_mode;
    p[8] = led_brightness;
    p[9] = load_ps4_reconnect();
    p[10] = idle_minutes;
    reply(5, 11);
}

static void send_host_address(void) { packet[4] = load_host_address(packet + 5); reply(0xe0, 7); }                    /* 0xf184 */
static void send_ps3_pair(void) { packet[4] = ps3_pair(); reply(0xe1, 1); }                    /* 0xf1bc */

static void send_version(void) {                                         /* 0xf1ee */
    packet[5] = packet[7] = 0;
    packet[6] = !is_locked();
    packet[4] = packet[6] ? VERSION_BCD : 1; /* version, BCD */
    reply(0xf0, 4);
}

/* Fuses, lock bits and the serial number of the AVR, masked, and a checksum */
static void send_device_info(void) {                                     /* 0xf242 */
    uint8_t *id = session->id, i, n = 4, sreg = SREG;
    cli();
    id[0] = boot_lock_fuse_bits_get(GET_LOW_FUSE_BITS);
    id[1] = 0xdb;                                                        /* constant in place of the high fuses */
    id[2] = boot_lock_fuse_bits_get(GET_EXTENDED_FUSE_BITS);
    id[3] = boot_lock_fuse_bits_get(GET_LOCK_BITS);
    for (i = 0; i < 25; i = i == 2 ? 4 : i == 4 ? 14 : i + 1) id[n++] = boot_signature_byte_get(i);
    SREG = sreg;
    for (id[19] = 0, i = 0; i < 19; i++) id[19] += id[i];
    for (i = 0; i < 20; i += 2) { uint8_t t = id[i] ^ 0xaa; id[i] = id[i + 1] ^ 0x55; id[i + 1] = t; }
    memcpy(packet + 4, id, 20);
    packet[24] = 0;
    packet[25] = load_unknown_64();
    packet[26] = 2;
    memcpy(packet + 27, session->crc, 2);                                /* expected firmware CRC */
    packet[29] = (uint8_t)isp_read_data16(0x08b5) == 0x23 ? VERSION_BCD : VERSION_BCD - 0x10; /* chip revision of the ISP1161 */
    reply(0xf1, 20);
}

enum { OP_REMAP = 2, OP_ALLOC = 3, OP_PUSH = 5, OP_STORE = 6, OP_JMP = 8, OP_UNMAP = 0x31, OP_NOP = 0x4f };

static const char uploaded_name[] PROGMEM = "Build and Run";

/* Record of a slot and, if `body`, its script. Opcode 0x4f before the main part protects a script from reading. */
static void send_slot(uint8_t slot, uint8_t body) {                      /* 0xf3d2 */
    uint8_t *p = packet + 4, i;
    uint16_t size, pos;
    int16_t skip = 0;                                                    /* operand bytes to skip, -1 = main part reached */
    if (!slot && !(slot = active_slot)) { reply(0x0d, 0); return; }
    if (slot > 9) {                                                      /* the uploaded script */
        memset(p, 0, 4);
        memcpy_PF(p + 4, pgm_get_far_address(uploaded_name), sizeof uploaded_name);
        reply(0x0d, 60);
        return;
    }
    size = read_slot_record(slot - 1, p);
    if (size == 0xffff) { reply(0x0d, 0); return; }
    if (!body) { reply(0x0d, 60); return; }
    reply(0x0d, size + 60);
    packet[3] = 0;
    if ((p[0] & 15) == 2) {                                              /* the script variables of the slot */
        wdt_reset();
        eeprom_read_block(p, (const void *)(0x100 + 32 * slot), 32);
        usb_rawhid_send(packet, 100);
        return;
    }
    for (pos = 0; pos < size; pos += 60) {
        /* Original mistake: the offset is a signed 16-bit number, so slot 9 is read from 0x0df00 instead of 0x1df00 */
        uint32_t flash = 0x15f00 + (int32_t)(int16_t)((slot - 1) << 12) + pos;
        wdt_reset();
        memcpy_PF(p, flash, 60);
        if (skip != -1) for (i = 0; i < 60; i++) {
            if (skip) { skip--; continue; }
            if (p[i] == OP_REMAP || p[i] == OP_PUSH || p[i] == OP_STORE) skip = 2;
            else if (p[i] == OP_ALLOC || p[i] == OP_UNMAP) skip = 1;
            else if (p[i] == OP_JMP && pos + i == 0) skip = word(p + i + 1) - 1;               /* over the functions */
            else if (p[i] == OP_NOP) { memset(p, 0, 60); packet[1] = packet[2] = 0; usb_rawhid_send(packet, 100); return; }
            else { skip = -1; break; }
        }
        usb_rawhid_send(packet, 100);
    }
}

/* Any flash address; more than 60 bytes would run over the packet buffer */
static void send_flash(uint32_t address, uint8_t size) {                 /* 0xf65a */
    memcpy_PF(packet + 4, address, size);
    reply(0xfd, size);
}

/* ---- commands --------------------------------------------------------------------------------------- */

static void save_settings(void) {
    const uint8_t *p = packet + 4;
    uint8_t reconnect = save_console(p[0]);
    if (save_discovery(p[1] != 0)) usb_host_task(1);
    save_ctrl_button(p[2]);
    save_remember_slot(p[3] != 0);
    save_ps3_auto_pair(p[4] != 0);
    if (save_bt_rumble(p[5])) bt_load_rumble_mode();
    reconnect |= save_options(p[6]);
    save_led_settings(p[7], p[8]);
    reconnect |= save_ps4_reconnect(p[9] != 0);
    save_idle_minutes(p[10]);
    if (reconnect) set_console_type(load_console(), 0);
}

/* Result 1, 2, 4 or 6 = work left for the main loop */
uint8_t process_pc_command(void) {                                       /* 0xf692 */
    const uint8_t *p = packet + 4;
    if (!usb_configured()) pc_flags &= ~(PC_MONITOR | PC_HOLD);
    else if (usb_rawhid_recv(packet, 0) > 0) switch (packet[0]) {
    case 0x01: case 0x02: return packet[0];                              /* send the input; input and output */
    case 0x03:                                                           /* script to run without storing it */
        if (gpc_upload(word(packet + 1), p, packet[3] != 0)) pc_flags |= PC_SCRIPT; else load_gpc_slot(0);
        if (packet[3]) device_identity_check();
        break;
    case 0x04: pc_controls(p); return 4;
    case 0x05: send_settings(); break;
    case 0x06: save_settings(); return 6;
    case 0x07: load_gpc_slot(0); pc_flags |= PC_HOLD; device_identity_check(); break;
    case 0x08: if (pc_flags & PC_HOLD) { load_gpc_slot(load_last_slot()); pc_flags &= ~PC_HOLD; } break;
    case 0x09: load_gpc_slot(0); break;
    case 0x0a: button_set(1); break;
    case 0x0b: button_set(3); break;
    case 0x0c: turn_off_pad(); break;
    case 0x0d: send_slot(p[0], p[1] != 0); break;
    case 0xe0: send_host_address(); break;
    case 0xe1: send_ps3_pair(); break;
    case 0xe2:                                                           /* erase all slots */
        load_gpc_slot(0);
        erase_slots();
        if (!(get_pad_status() & 8)) animate(find_animation(9));
        break;
    case 0xf0: pc_flags |= PC_MONITOR; send_version(); break;
    case 0xf1: send_device_info(); break;
    case 0xfa: save_locked(1); device_identity_check(); break;           /* locks the device: E3 and halt */
    case 0xfd: if (word(packet + 1) == 5 && packet[3] == 1) send_flash(word(p) | (uint32_t)word(p + 2) << 16, p[4]); break;
    case 0xfe: pc_flags &= ~(PC_MONITOR | PC_HOLD); break;
    case 0xff: device_identity_check(); enter_bootloader();              /* firmware and slot writing is done there */
    }
    firmware_crc_step();
    return 0;
}
