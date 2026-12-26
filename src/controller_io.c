/* Reconstruction of the functions around the report formats of CronusMAX PLUS v1.24: read_controller 0x55f8 with the
 * inactivity timer, build_console_report 0x3254 with the Xbox One guide packet, senders of LED and rumble packets
 * 0x9bf2, 0x9f04, 0xa43a, 0xa886, 0xa938, 0x99f0. The formats are in controller_pipeline.c and
 * controller_feedback.c. Checked by
 * tests/verify_controller_io.mjs against the original machine code. */
#include "version.h"
#include <stdint.h>
#include <string.h>
#include <avr/interrupt.h>
extern uint8_t active_slot;              /* @0x0142 */

typedef struct { int8_t cur, prev; uint16_t t; } io_cell;
typedef struct { uint8_t offset, mask; } hid_field;
typedef struct { int16_t zero, range; } calibration;
typedef struct {
    uint8_t turn_off, led_console[4], led_override, led[4], led_changed;
    uint8_t rumble_blocked, rumble[4], rumble_changed, rumble_scale;
} feedback;
typedef struct { uint8_t raw, level, charging, changed; } pad_battery;

enum { PAD_PS3 = 2, PAD_X360, PAD_X360W, PAD_HID = 6, PAD_PS4, PAD_XB1 };                      /* pad_type_usb */
enum { BT_DS3 = 1, BT_WII, BT_X360, BT_WIIU_PRO, BT_DS4 };               /* pad_type_wireless */
enum { FORMAT_WII = 0x12, FORMAT_WIIU_PRO = 0x14 };
enum { CON_PS3 = 1, CON_X360, CON_PS4, CON_XB1 };
enum { SECOND = 15525 };                                                 /* timer ticks */

extern uint8_t pad_type_usb, pad_type_wireless, wii_extension;
extern uint8_t pad_changed;                                              /* @0x04fe */
extern uint8_t pad_reports[2][51];
extern const uint8_t *report_cur, *report_next;                          /* @0x0499 */
extern hid_field hid_fields[21];                                            /* @0x0507 */
extern uint8_t accel_calibrated;
extern calibration accel_cal[6];
extern struct { uint16_t last, ticks; uint8_t seconds, minutes; } idle;  /* @0x0132 */
extern uint8_t idle_minutes;                                             /* @0x014f */
extern feedback feedback_state;                                          /* @0x01e2 */
extern feedback *fb;                                                     /* @0x0138 */
extern uint8_t led_brightness;
extern uint8_t last_rumble[4];                                           /* @0x04ff */
extern uint8_t desc[64];                                                 /* @0x049d, packet being built */

extern uint8_t console_type, link_state;
extern uint8_t crc_throttle;                                             /* @0x0107, 0 after the firmware CRC was right */
extern uint8_t report[64], report_len, report_ready;                     /* @0x015b */
extern pad_battery *shown_battery;                                       /* @0x011e */
extern uint8_t guide_sent;                                               /* @0x011d */
extern uint8_t xb1_sequence;                                             /* @0x1da1 */

uint8_t usb_host_queue(uint8_t n, uint16_t flash, const void *ram, uint8_t len);               /* 0x77b4 */

/* controller_pipeline.c, controller_feedback.c */
void decode_report(uint8_t type, const uint8_t *r, const hid_field *map, io_cell *c, uint16_t now, uint8_t ext, const calibration *cal);
uint8_t encode_report(uint8_t con, io_cell *const *remap, uint8_t *o, const uint8_t *raw, uint8_t pad_is_ds4, uint8_t battery, uint8_t charging);
uint8_t x360_led(const feedback *f, uint8_t wireless, uint8_t *p), x360_rumble(const feedback *f, uint8_t wireless, uint8_t *p);
uint8_t xb1_rumble(const feedback *f, uint8_t *p), ps4_output(const feedback *f, uint8_t brightness, uint8_t *p);
uint8_t ps3_output(const feedback *f, uint8_t *p);

static uint8_t is_ds4(void) { return pad_type_usb == PAD_PS4 || pad_type_wireless == BT_DS4; }

static uint8_t report_format(void) {
    if (is_ds4()) return PAD_PS4;
    if (pad_type_usb == PAD_PS3 || pad_type_wireless == BT_DS3) return PAD_PS3;
    if (pad_type_usb == PAD_XB1) return PAD_XB1;
    if (pad_type_usb == PAD_X360 || pad_type_wireless == BT_X360) return PAD_X360;
    if (pad_type_wireless == BT_WII) return FORMAT_WII;
    if (pad_type_wireless == BT_WIIU_PRO) return FORMAT_WIIU_PRO;
    return pad_type_usb == PAD_HID ? PAD_HID : 0;
}

/* Switches a wireless pad off when no button was pressed for idle_minutes */
static void idle_step(uint8_t pressed, uint16_t elapsed) {
    if (pressed) {
        if (idle.seconds) idle.ticks = idle.seconds = idle.minutes = 0;
        return;
    }
    idle.ticks += elapsed;
    if (idle.ticks < SECOND) return;
    idle.ticks -= SECOND;
    if (!idle_minutes || ++idle.seconds < 60) return;
    idle.seconds -= 60;
    if (++idle.minutes < idle_minutes) return;
    idle.ticks = idle.minutes = 0;
    if (pad_type_wireless >= BT_DS3 && pad_type_wireless <= BT_DS4) fb->turn_off = 1;
}

static uint16_t ticks_since(uint16_t now, uint16_t then) { return now >= then ? now - then : 0xffff - then + now; }

void read_controller(io_cell *io, uint16_t now) {                        /* 0x55f8 */
    uint8_t i, format = report_format(), pressed = !format;              /* no timeout without a pad */
    if (pad_changed) {
        memset(io, 0, 37 * sizeof *io);
        memset(&idle, 0, sizeof idle);
        idle.last = now;
        pad_changed = 0;
    }
    cli();
    if (report_next) { report_cur = report_next; report_next = 0; }
    else if (!report_cur) report_cur = pad_reports[0];
    sei();
    decode_report(format, report_cur, hid_fields, io, now, wii_extension, accel_calibrated ? accel_cal : 0);
    for (i = 0; i < 21; i++) if (io[i].cur && !io[i].prev) pressed = 1;
    idle_step(pressed, ticks_since(now, idle.last));
    idle.last = now;
}

#if FIRMWARE_VERSION >= 150
void dualsense_report_ready(void);                                       /* dualsense.c */
#endif
void build_console_report(io_cell *const *out) {                         /* 0x3254 */
    if (link_state < 4) { report_ready = 0; return; }                    /* console not ready: drop the report */
    if (report_ready) return;
    /* Until the background CRC of the firmware has come out right only some of the reports are sent */
    if (crc_throttle) {
        if (crc_throttle >= 2 && crc_throttle < 15) { crc_throttle--; return; }
        crc_throttle = 6;
    }
    if (console_type == CON_XB1 && out[0]->cur != (int8_t)guide_sent) {  /* the guide button has a packet of its own */
        guide_sent = out[0]->cur;
        report[0] = 0x07; report[1] = 0x20; report[2] = 0; report[3] = 2; report[4] = guide_sent != 0; report[5] = 0x5b;
        report_len = 6;
        report_ready = 1;
        return;
    }
    if (console_type < CON_PS3 || console_type > CON_XB1) return;
    report_len = encode_report(console_type, out, report, report_cur, is_ds4(), shown_battery->level, shown_battery->charging);
    if (console_type == CON_XB1) {
        if (!++xb1_sequence) xb1_sequence = 1;
        report[2] = xb1_sequence;
        report[22] = 0;                                                  /* outside of the packet, as in the original */
    }
#if FIRMWARE_VERSION >= 150
    else if (console_type != CON_X360) { dualsense_report_ready(); return; }
#endif
    report_ready = 1;
}

/* ---- packets to the pad ----------------------------------------------------------------------------- */

uint8_t rumble_scaled(uint8_t i) {                                       /* 0x43be, used by bluetooth.c */
    uint8_t v = feedback_state.rumble[i], scale = feedback_state.rumble_scale;
    uint16_t r;
    if (!v || scale == 100 || feedback_state.rumble_blocked) return v;
    r = (uint16_t)(v * scale) / 100;
    return r > 255 ? 255 : r;
}

#if FIRMWARE_VERSION >= 150
uint8_t white_usb_queue(uint8_t n, uint16_t flash, uint8_t *ram, uint8_t len);
#endif
uint8_t ps4_send_output(void) {
    uint8_t len = ps4_output(fb, led_brightness, desc);
#if FIRMWARE_VERSION >= 150
    return white_usb_queue(2, 0, desc, len);                             /* fixes.c */
#else
    return usb_host_queue(2, 0, desc, len);
#endif
}             /* 0x9bf2 */
void ps3_build_output(void) { ps3_output(fb, desc); }                    /* 0x9f04 */
void x360_build_led(void) { x360_led(fb, pad_type_usb != PAD_X360, desc); }                    /* 0xa886 */

uint8_t x360_send_rumble(void) {                                         /* 0xa938 */
    if (!memcmp(fb->rumble, last_rumble, 2)) return 1;
    desc[12] = x360_rumble(fb, pad_type_usb != PAD_X360, desc);
    if (!usb_host_queue(2, 0, desc, desc[12])) return 0;
    memcpy(last_rumble, fb->rumble, 2);
    return 1;
}

uint8_t xb1_send_rumble(void) {                                          /* 0xa43a */
    if (!memcmp(fb->rumble, last_rumble, 4)) return 1;
    if (!usb_host_queue(2, 0, desc, xb1_rumble(fb, desc))) return 0;
    memcpy(last_rumble, fb->rumble, 4);
    return 1;
}
