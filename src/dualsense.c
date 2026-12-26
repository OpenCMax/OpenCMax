/* DualSense and DualSense Edge support of OpenCMax: USB and Bluetooth input, rumble, light bar, motion for the PS3 and
 * use on a PS4. The pad takes the way of a DualShock 4; its reports are rearranged on arrival.
 * The same file is compiled into the full reconstruction and into the code added to the v1.24 image (tools/build.py),
 * so it must not own RAM. Report layouts: Linux hid-playstation, checked against tests/data/dualsense.json. */
#include "version.h"
#include <stdint.h>
#include <string.h>

#if FIRMWARE_VERSION >= 150
/* A touch point: 12 bits x, 12 bits y. The pad has 1080 lines, a DualShock 4 only 942 */
static void scale_touch(uint8_t *p) {
    uint16_t y = (uint16_t)p[3] << 4 | p[2] >> 4;
    y = (uint32_t)y * 223 >> 8;
    p[2] = (p[2] & 0x0f) | y << 4;
    p[3] = y >> 4;
}

void dualsense_to_ds4(uint8_t *d) {                                      /* d[0] = report number of the USB layout */
    uint8_t l2 = d[5], r2 = d[6];
    if (d[0] != 1) return;
    uint32_t time;
    uint8_t buttons = d[10], counter = d[7], touch_time = d[41];
    memcpy(&time, d + 28, 4);                                            /* of the motion sensors, 1/3 us */
    d[5] = d[8];                                                         /* direction and face buttons */
    d[6] = d[9];
    d[7] = d[10] & 3;                                                    /* PS, touch pad button; without the microphone button */
    d[8] = l2;
    d[9] = r2;
    d[30] = d[53];                                                       /* battery: 0-10, 0x10 = charging as on a DualShock 4 */
    if ((d[53] & 0xf0) == 0x20) d[30] = 0x1b;                            /* full, on the cable */
    else if (d[53] & 0xe0) d[30] = d[53] & 0x0f;                         /* not charging because of an error */
    memmove(d + 35, d + 33, 8);                                          /* two touches */
    memmove(d + 13, d + 16, 12);                                         /* motion sensors: 13 angular rates, 19 accelerations */
    d[7] |= counter << 2;
    time >>= 4;                                                          /* 16/3 us */
    d[10] = time;
    d[11] = time >> 8;
    d[31] = buttons;                                                     /* unused there: for extra_button_query() */
    d[32] = 0;
    d[33] = 1;                                                           /* one packet of touches, the second is empty */
    d[34] = touch_time;
    scale_touch(d + 35);
    scale_touch(d + 39);
    memset(d + 43, 0, 9);
    d[44] = d[48] = 0x80;
}

enum { PAD_PS4 = 7, BT_DS4 = 5, CONSOLE_PS3 = 1, CONSOLE_PS4 = 3, L_RUN = 1, BT_DUALSENSE = 0x31 };
enum { DS_USED = 54 };                                                   /* bytes of a report dualsense_to_ds4() reads */
enum { ACCX = 21, ACCY, ACCZ, GYROX, GYROY, GYROZ };

typedef struct { uint8_t actual, status, max_packet, endpoint, length, direction, address, zero, data[]; } ptd;
typedef struct { int8_t cur, prev; uint16_t t; } io_cell;
typedef struct {
    uint8_t turn_off, led_console[4], led_override, led[4], led_changed;
    uint8_t rumble_blocked, rumble[4], rumble_changed, rumble_scale;
} feedback;
extern struct { uint16_t handle, acl_length, length, cid; uint8_t payload[80]; } acl_buf;
extern struct {
    struct { uint16_t local, remote; } channel[3];
    uint8_t *packet, signal_id, step;
    int16_t missing;
    uint8_t wii_status;                   /* free with a DualShock 4 and cleared for every connection: BT_DUALSENSE */
} l2cap;
extern struct { uint8_t incoming, connected, ready, timeout; uint16_t handle; uint8_t peer[6], name_left; } bt;
extern uint8_t desc[], sdp_transaction /* only used with a DualShock 3 */, rumble_mode, last_rumble[2];
extern uint8_t pad_type_usb, pad_type_wireless, console_type, report[], report_ready, *report_cur;
extern uint16_t pad_vid, pad_pid;
extern feedback *fb;
extern uint8_t led_brightness;
extern io_cell *vm_remap[];                                              /* what gpc_runtime_step() returns */
void default_white(uint8_t *rgb);                                        /* fixes.c */
int16_t ps4_touch_query(uint8_t what);                                   /* 0x9a84 */
#define MARK(status) ((status) & 0x7f)

uint8_t usb_host_queue(uint8_t n, uint16_t flash, const void *ram, uint8_t len);               /* 0x77b4 */
uint8_t l2cap_send(uint16_t cid, uint16_t flash, const uint8_t *ram, uint8_t len);             /* 0xadb8 */
uint8_t ps4_send_output(void);                                           /* 0x9bf2 */
uint8_t bt_ps4_output(void);                                             /* 0xaf78 */
uint8_t rumble_scaled(uint8_t i);                                        /* 0x43be */
uint32_t crc32(const void *p, uint16_t len);                             /* 0x10cf0 */

static uint8_t on_usb(void) { return pad_type_usb == PAD_PS4 && pad_vid == 0x054c && IS_DUALSENSE_PID(pad_pid); }
static uint8_t on_bluetooth(void) { return pad_type_wireless == BT_DS4 && MARK(l2cap.wii_status) == BT_DUALSENSE; }

/* ---- rumble ----------------------------------------------------------------------------------------- */

uint8_t light_motor(void) {
    uint8_t v = rumble_scaled(1);
    if (console_type == CONSOLE_PS3 && fb->rumble[1] == 1)               /* the PS3 only switches it on and off */
        v = fb->rumble_scale >= 100 ? 255 : (uint16_t)(255 * fb->rumble_scale) / 100;
    return v;
}

/* The 47 bytes USB and Bluetooth have in common. Flags: only the motors are to be changed. */
static void output_common(uint8_t *p, uint8_t light, uint8_t heavy) {
    p[0] = 0x03;                                                         /* DualShock compatible rumble */
    p[2] = light;
    p[3] = heavy;
    p[38] = 0x04;                                                        /* the same for pad firmware 2.24 and later */
}

static void output_colour(uint8_t *p) {                                  /* light bar as on a DualShock 4 */
    p[1] = 0x04;
    if (fb->led[1] || fb->led[3]) p[44] = led_brightness;
    if (fb->led[2]) p[45] = led_brightness;
    if (fb->led[0] || fb->led[3]) p[46] = led_brightness;
    default_white(p + 44);
}

/* ps4_touchpad(n) of a script, instead of ps4_touch_query(): 4 left and 5 right back button, 6 left and 7 right Fn of a
 * DualSense Edge (in its default profile), 8 microphone button; 100 = pressed. 1-3 and 0x10-0x30 as in v1.24. */
int16_t extra_button_query(uint8_t what) {
    uint8_t bit = what == 4 ? 0x40 : what == 5 ? 0x80 : what == 6 ? 0x10 : what == 7 ? 0x20 : 0x04;
    if (what < 4 || what > 8) return ps4_touch_query(what);
    return report_cur && (on_usb() || on_bluetooth()) && report_cur[30] & bit ? 100 : 0;
}

/* Before a report from USB is handled. One that ends before the last byte used is dropped, as the rest of the buffer still
 * holds the report before it. */
void dualsense_usb_input(ptd *t) {
    if (!on_usb()) return;
    if (t->actual < DS_USED) t->actual = 0;
    else dualsense_to_ds4(t->data);
}

uint8_t dualsense_usb_output(void) {                                     /* instead of ps4_send_output() */
    if (!on_usb()) return ps4_send_output();
    memset(desc, 0, 48);
    desc[0] = 0x02;
    if (fb->turn_off) output_common(desc + 1, 0, 0);
    else {
        output_common(desc + 1, light_motor(), rumble_scaled(0));
        output_colour(desc + 1);
    }
    return usb_host_queue(2, 0, desc, 48);
}

uint8_t dualsense_bt_output(void) {                                      /* instead of bt_ps4_output() */
    uint8_t *p = acl_buf.payload, light, heavy;
    uint32_t crc;
    if (!on_bluetooth()) return bt_ps4_output();
    light = light_motor();
    heavy = rumble_scaled(0);
    if (rumble_mode == 3) light = heavy = 0;
    if (light == last_rumble[0] && heavy == last_rumble[1] && !fb->led_changed) return 1;
    memset(p, 0, 75);
    p[0] = 0xa2;
    p[1] = 0x31;
    p[2] = sdp_transaction++ << 4;                                       /* sequence number */
    p[3] = 0x10;
    output_common(p + 4, light, heavy);
    if (l2cap.wii_status & 0x80) output_colour(p + 4);
    else { p[4 + 38] |= 2; p[4 + 41] = 2; }                              /* first the pad has to end its own light show */
    crc = crc32(p, 75);
    memcpy(p + 75, &crc, 4);
    if (!l2cap_send(l2cap.channel[2].remote, 0, 0, 79)) return 0;
    last_rumble[0] = light;
    last_rumble[1] = heavy;
    if (!(l2cap.wii_status & 0x80)) { l2cap.wii_status |= 0x80; return 0; }                /* again, with the colour */
    return 1;
}

/* ---- Bluetooth input -------------------------------------------------------------------------------- */

/* Before an HCI event is handled. The pad is called "Wireless Controller" or "DualSense [Edge] Wireless Controller"; the
 * longer names are made to look like the first. It comes in 16-byte pieces, the name from byte 9 of the first one. */
void dualsense_bt_event(ptd *t) {
    uint8_t *e = t->data;
    if (!t->actual) return;
    if (bt.name_left) {
        if (!pad_type_wireless && e[0] == 's' && e[1] == 'e' && e[2] == ' ' && (e[3] == 'W' || e[3] == 'E')) { e[1] = ' '; e[2] = 'C'; }
    } else if (e[0] == 0x07) {
        if (e[9] == 'D' && e[10] == 'u' && e[11] == 'a' && e[12] == 'l' && e[13] == 'S') {
            e[9] = 'W'; e[10] = 'i'; e[11] = 'r'; e[12] = 'e'; e[13] = 'l'; e[14] = 'e'; e[15] = 's';
        }
    } else if (e[0] == 0x06 && e[2] && pad_type_wireless == BT_DS4 && bt.incoming) e[2] = 0;
    /* ^ a pad that connects by itself may refuse to pair again: go on without, it still opens its channels */
}

/* Before a packet of the interrupt channel is handled: a1, report number, data */
void dualsense_bt_input(void) {
    uint8_t *d = l2cap.packet;
    if (pad_type_wireless != BT_DS4 || d[8] != 0xa1) return;
    if (d[9] == 0x31) {
        if ((d[4] | (uint16_t)d[5] << 8) < 2 + DS_USED) return;          /* too short: 0x31 is ignored after this */
        if (MARK(l2cap.wii_status) != BT_DUALSENSE) {
            l2cap.wii_status = BT_DUALSENSE;
            last_rumble[0] = last_rumble[1] = 0;
            fb->rumble_changed = 1;
            fb->led_changed = 1;
        }
        memmove(d + 11, d + 10, 55);
        d[11] = 1;
        dualsense_to_ds4(d + 11);
        d[9] = 0x11;
    } else if (d[9] == 0x01 && l2cap.step == L_RUN && !(++sdp_transaction & 31)) {
        acl_buf.payload[0] = 0x43;                                       /* still short reports: reading feature 9 ends them */
        acl_buf.payload[1] = 0x09;
        l2cap_send(l2cap.channel[1].remote, 0, 0, 2);
    }
}

/* ---- motion sensors for the PS3 --------------------------------------------------------------------- */

/* The cells only have 100 steps: take the full value of the pad unless a script has changed the cell */
static int16_t sensor(const io_cell *c, const uint8_t *raw) {
    int16_t v = (int16_t)(raw[0] | (uint16_t)raw[1] << 8);
    return c->cur == (int8_t)(v / 327) ? v : c->cur * 327;
}
static void put(uint8_t *p, int16_t v) {
    v = v < -512 ? 0 : v > 511 ? 1023 : v + 512;
    p[0] = (uint16_t)v >> 8;
    p[1] = v;
}
static int16_t gravity(int16_t v) { return (int32_t)v * 113 >> 13; }     /* 8192 = 1 g to 113 = 1 g */

#define HAS_MOTION() (pad_type_usb == PAD_PS4 || pad_type_wireless == BT_DS4)          /* the same sensors in a DualShock 4 */

/* v1.24 converts the battery level twice and rounds down each time, so that the console shows less than the pad reports. */
static void battery(uint8_t status) {                                    /* of a DualShock 4: 0-8 or more, 0x10 = on the cable */
    uint8_t level = status & 0x0f;
    if (console_type == CONSOLE_PS4) report[30] = status & 0x1f;
    else if (!(status & 0x10)) report[30] = !level ? 1 : level >= 6 ? 5 : (level + 4) >> 1;
    /* ^ scale of a DualShock 3, 1 = empty, 5 = full. A PS TV shows 2 bars less than this; with 4 for level 4 it shows the same
     * as for a DualShock 4 connected directly */
}

/* The v1.24 code sends two of the three axes with the wrong sign for these pads and no angular rate. */
static void finish_report(void) {
    const uint8_t *r = report_cur;
    io_cell *const *out = vm_remap;
    if (!r || !HAS_MOTION()) return;
    if (r[9] | r[10]) battery(r[29]);                                    /* the time stamp is 0 before the first report */
    if (console_type != CONSOLE_PS3) return;
    put(report + 41, gravity(sensor(out[ACCX], r + 18)));
    put(report + 43, -gravity(sensor(out[ACCY], r + 22)));
    put(report + 45, -gravity(sensor(out[ACCZ], r + 20)));
    put(report + 47, -(sensor(out[GYROZ], r + 14) / 12));                /* about 16.4 per degree/s to 123 per 90 degrees/s */
}

/* Instead of report_ready = 1 at the end of build_console_report() for a PS3 or PS4. It has to happen before that: the
 * interrupt of the console sends the report as soon as it is marked as ready. */
void dualsense_report_ready(void) {
    finish_report();
    __asm__ volatile("" ::: "memory");
    report_ready = 1;
}

/* ---- PS4 -------------------------------------------------------------------------------------------- */

/* Only a pad licensed for the PS4 can sign the requests of the console. A DualShock 4 next to the DualSense in a hub
 * does it on the way of v1.24 (hub_forward); without one the DualSense counts as a pad that cannot sign, so that the
 * reconnection of v1.24 (EEPROM 0x78) works, instead of waiting for its answer. */
uint8_t ps4_relay_submit(const uint8_t *data);                           /* 0x996c */
uint8_t ps4_relay_poll(void);                                            /* 0x999a */

uint8_t dualsense_ps4_submit(const uint8_t *data) { return on_usb() || on_bluetooth() ? 0 : ps4_relay_submit(data); }
uint8_t dualsense_ps4_poll(void) { return on_usb() || on_bluetooth() ? 3 : ps4_relay_poll(); }
#endif
