/* Reconstruction of the USB host side of CronusMAX PLUS v1.24: ISP1161A1 host controller, enumeration, hub support and
 * the wired controller drivers, 0x54a6-0x55f2, 0x75a6-0x9806, 0x9ca6-0xae00.
 * Checked by tests/verify_usb_host.mjs against the original machine code. */
#include "version.h"
#include <stdint.h>
#include <string.h>
#include <avr/io.h>
#include <avr/pgmspace.h>

enum { PAD_NONE, PAD_UNKNOWN, PAD_PS3, PAD_X360, PAD_X360_RECEIVER, PAD_BT_DONGLE, PAD_HID, PAD_PS4, PAD_XB1 };
enum { BT_NONE, BT_DS3, BT_WII, BT_X360, BT_WIIU_PRO, BT_DS4, BT_DS3_CLONE };
enum { DIR_SETUP = 0, DIR_OUT = 4, DIR_IN = 8 };
enum { EP_IDLE, EP_QUEUED, EP_DONE };

typedef struct { uint8_t bmRequestType, bRequest; uint16_t wValue, wIndex, wLength; } usb_setup;

/* Philips transfer descriptor of the ISP1161A1, followed by the data padded to 4 bytes. */
typedef struct {
    uint8_t actual;            /* bytes really transferred */
    uint8_t status;            /* completion code << 4 | active << 3 | toggle << 2 */
    uint8_t max_packet;
    uint8_t endpoint;          /* number << 4 | last << 3 | low speed << 2 */
    uint8_t length, direction, address, zero;
    uint8_t data[];
} ptd;

typedef struct {
    uint8_t number;            /* << 4 */
    uint8_t max_packet, interval, direction, toggle, wait, errors;
    ptd *reply;
    uint8_t state;
} endpoint;

typedef struct {
    uint8_t turn_off, led_console[4], led_override, led[4], led_changed;
    uint8_t rumble_blocked, rumble[4], rumble_changed, rumble_scale;
} feedback;

extern uint8_t host_memory[0x345];    /* @0x0207, everything from ep to pad_task, cleared at once */
extern uint8_t max_packet_unused;     /* @0x0206 */
extern endpoint ep[4];                /* @0x0207: control, IN, OUT, Bluetooth OUT */
extern uint8_t tx[255];               /* @0x022f */
extern uint8_t tx_len;                /* @0x032e */
extern uint8_t *tx_ptr;               /* @0x032f */
extern uint8_t *tx_last;              /* @0x0331, endpoint byte of the last descriptor */
extern uint8_t rx[255];               /* @0x0333 */
extern uint8_t sent_len;              /* @0x0432 */
extern uint8_t pad_reports[2][51];    /* @0x0433 */
extern uint8_t xb1_guide;             /* @0x0498, shares the last byte of pad_reports */
extern uint8_t *report_cur, *report_next;                                /* @0x0499 */
extern uint8_t desc[];                /* @0x049d */
extern uint8_t hub_address_unused;    /* @0x04f4 */
extern uint8_t low_speed;             /* @0x04f5, 0 or 4 */
extern uint8_t address;               /* @0x04f6 */
extern uint8_t host_delay;            /* @0x04f7, USB frames */
extern uint8_t ep_count;              /* @0x04f8 */
extern uint8_t pad_type_usb, pad_type_wireless, wii_extension;           /* @0x04f9 */
extern uint16_t pad_vid;              /* @0x04fc */
extern uint8_t pad_changed;           /* @0x04fe */
extern uint8_t last_rumble[4];        /* @0x04ff */
extern uint8_t ctl_state;             /* @0x0503 */
extern struct { uint16_t length; uint8_t report_id, field[21][2]; } hid_map;                   /* @0x0504 */
extern void (*pad_task)(uint8_t restart);                                /* @0x054a */
extern struct { uint8_t state; usb_setup setup; uint8_t data[65]; } relay;                     /* @0x054c */
extern struct { uint8_t raw, level, charging, changed; } battery;        /* @0x05a3 */
extern uint8_t x360w_state, x360_state, xb1_state, hid_state, ps3_state, ps4_state;            /* @0x0125 */
extern uint8_t ctl_next, ctl_stage, transfer_busy;                       /* @0x012b */
extern uint8_t host_state;            /* @0x012e */
extern uint8_t ps3_pairing;           /* @0x0131: 1 requested, 0 done, 2 failed */
extern feedback *fb;                  /* @0x0138 */
extern uint8_t options;          /* @0x0152 */
extern uint8_t console_type;          /* @0x0158 */
extern uint8_t config_interfaces;     /* @0x1da2 */
extern uint16_t pad_pid;              /* @0x1d02 */
extern usb_setup req;                 /* @0x1d30 */
extern struct {                       /* @0x1d38 */
    uint8_t present, ports, individual_power, port;
    uint8_t dev_port[2], dev_type[2];
    usb_setup fwd;                    /* @0x1d40, request forwarded from the console */
    uint8_t buf[64];                  /* @0x1d48 */
    uint16_t dev_vid, dev_pid;        /* @0x1d88 */
    uint8_t dev_class[3];
    uint8_t max_packet, dev_max_packet[2];                               /* @0x1d8f */
    uint8_t auth_device;              /* @0x1d92, 0x55 = a device able to answer PS4 requests */
    uint8_t retries, unused;
} hub;

void isp_write_cmd_data16(uint16_t cmd, uint16_t v);
void isp_write_cmd_data32(uint16_t cmd, uint16_t hi, uint16_t lo);
uint16_t isp_read_data16(uint16_t cmd);
uint32_t isp_read_data32(uint16_t cmd);
void isp_read_block(uint8_t *dst, uint8_t len);
void isp_write_block(const uint8_t *src, uint8_t len);
void console_connect(void);                                              /* 0x2f24 */
uint8_t link_status(void);                                               /* 0x31f0 */
uint8_t get_console_type(void);                                          /* 0x321a */
void feedback_resend(uint8_t now);                                       /* 0x4324 */
uint8_t console_send_raw(const uint8_t *p, uint8_t len);                 /* 0x4352 */
void ep0_send(uint8_t fresh, uint16_t flash, const uint8_t *ram, uint16_t len);                /* 0x4426 */
uint8_t ps4_send_output(void);                                           /* 0x9bf2 */
void ps3_store_calibration(const uint8_t *p);                            /* 0x9e76 */
void ps3_build_output(void);                                             /* 0x9f04, into desc */
uint8_t xb1_send_rumble(void);                                           /* 0xa43a */
void x360_build_led(void);                                               /* 0xa886, into desc */
uint8_t x360_send_rumble(void);                                          /* 0xa938 */
void pad_task_bluetooth(uint8_t restart);                                /* 0xc532 */
uint8_t hid_descriptor_parse(uint16_t vid, const uint8_t *d, uint16_t len, void *map);         /* 0x1594 */
uint8_t host_address_matches(const uint8_t *p);                      /* 0x10604, EEPROM 0x49 */
uint8_t load_host_address(uint8_t *p);                               /* 0x10690 */
uint8_t load_ps3_auto_pair(void);                                        /* 0x106e8, EEPROM 0x48 */
void delay_ticks(uint16_t n);                                              /* 0xce7e */
/* The original verifies here that the image runs on the chip it was issued for and halts the device otherwise.
 * The C model does not implement this inline check. */
void device_identity_check(void);

/* Constant tables of the image */
enum {
    F_PS3_SET_ADDRESS = 0x0f21, F_PS3_GET_ADDRESS = 0x0f29, F_PS3_STOP = 0x0f31, F_PS3_START = 0x0f35,
    F_PS3_SET_F4 = 0x0f39, F_PS3_GET_EF = 0x0f41, F_PS3_SET_EF = 0x0f49, F_PS3_GET_01 = 0x0f51,
    F_XB1_START = 0x0eeb, F_XB1_LED = 0x0edf, F_XB1_OFF = 0x0ee6, F_CLASSES_INTERFACE = 0x0f99, F_CLASSES_DEVICE = 0x0fad,
    F_SPARE_STATE_PS4 = 0x0f59, F_SPARE_STATE = 0x0fdf, F_GET_CONFIG = 0x0fff, F_GET_DEVICE = 0x1007,
    F_SET_CONFIG = 0x100f, F_SET_ADDRESS = 0x1017, F_GET_DEVICE_8 = 0x101f, F_VID_PID = 0x14cc,
    VID_PID_PAIRS = 9, F_DS4_CONFIG = F_VID_PID + 5 * VID_PID_PAIRS + 1
};

void usb_host_task(uint8_t restart);

/* ---- transfers -------------------------------------------------------------------------------------- */

/* Adds one transfer to the block written to the ISP1161A1 at the end of usb_host_task. */
uint8_t usb_host_queue(uint8_t n, uint16_t flash, const uint8_t *ram, uint8_t len) {           /* 0x77b4 */
    endpoint *e = ep + n;
    uint8_t *p;
    if (e->state == EP_QUEUED || e->wait || (int16_t)(len + 12) > 255 - tx_len) return 0;
    e->wait = e->interval;
    e->state = EP_QUEUED;
    p = tx_ptr;
    p[0] = 0;
    p[1] = e->toggle | 8;
    p[2] = e->max_packet;
    p[3] = e->number | low_speed;
    tx_last = p + 3;
    p[4] = len;
    p[5] = e->direction;
    p[6] = address;
    p[7] = 0;
    if (flash) memcpy_P(p + 8, (const void *)flash, len);
    else if (ram) memcpy(p + 8, ram, len);
    if (len & 3) len += 4 - (len & 3);
    tx_ptr = p + 8 + len;
    tx_len += len + 8;
    return 1;
}

static uint8_t failed(const endpoint *e) { return e->reply->status & 0xf0; }

/* One interrupt transfer, call until it returns 1 (done) or -1 (error). */
int8_t usb_host_transfer(uint8_t n, uint16_t flash, const uint8_t *ram, uint8_t len) {         /* 0x7976 */
    if (!transfer_busy) { transfer_busy = usb_host_queue(n, flash, ram, len); return 0; }
    if (transfer_busy == 1) {
        if (ep[n].state != EP_DONE) return 0;
        ep[n].state = EP_IDLE;
        transfer_busy = 0;
        return failed(ep + n) ? -1 : 1;
    }
    transfer_busy = 0;
    return 1;
}

enum { CTL_SETUP, CTL_IN, CTL_OUT, CTL_WAIT, CTL_DONE };
enum { STAGE_SETUP = 1, STAGE_DATA, STAGE_STATUS };

/* A control transfer; the setup packet and outgoing data may be in flash or RAM. Same return values. */
int8_t usb_host_control(uint16_t setup_flash, const uint8_t *setup, uint16_t data_flash, uint8_t *data, uint8_t len) {   /* 0x79fa */
    for (;;) switch (ctl_state) {
    case CTL_SETUP:
        ctl_stage = STAGE_SETUP;
        ep[0].toggle = 0;
        ep[0].direction = DIR_SETUP;
        if (!usb_host_queue(0, setup_flash, setup, 8)) return 0;
        ctl_state = CTL_WAIT;
        if ((setup_flash && pgm_read_byte(setup_flash) & 0x80) || (setup && *setup & 0x80)) { ctl_next = CTL_IN; ctl_stage = STAGE_DATA; }
        else if (len) { ctl_next = CTL_OUT; ctl_stage = STAGE_DATA; }
        else { ctl_next = CTL_IN; ctl_stage = STAGE_STATUS; }
        return 0;
    case CTL_IN:
        ep[0].toggle = 4;
        ep[0].direction = DIR_IN;
        if (ctl_stage == STAGE_DATA) {
            if (usb_host_queue(0, 0, 0, len)) { ctl_state = CTL_WAIT; ctl_next = CTL_OUT; ctl_stage = STAGE_STATUS; }
        } else if (usb_host_queue(0, 0, 0, 0)) { ctl_state = CTL_WAIT; ctl_next = CTL_DONE; }
        return 0;
    case CTL_OUT:
        ep[0].toggle = 4;
        ep[0].direction = DIR_OUT;
        if (ctl_stage == STAGE_DATA) {
            if (usb_host_queue(0, data_flash, data, len)) { ctl_state = CTL_WAIT; ctl_next = CTL_IN; ctl_stage = STAGE_STATUS; }
        } else if (usb_host_queue(0, 0, 0, 0)) { ctl_state = CTL_WAIT; ctl_next = CTL_DONE; }
        return 0;
    case CTL_WAIT:
        if (ep[0].state != EP_DONE) return 0;
        ep[0].state = EP_IDLE;
        if (failed(ep)) { ctl_state = CTL_SETUP; return -1; }
        if (ep[0].direction == DIR_IN && len && data) memcpy(data, ep[0].reply->data, len);
        ctl_state = ctl_next;
        break;
    default:
        ctl_state = CTL_SETUP;
        return 1;
    }
}

static void finish(endpoint *e, ptd *t) { e->errors = 0; e->reply = t; e->state = EP_DONE; }

/* Results of the block sent in the previous frame. Transfers that got NAK are sent again. */
static void collect_results(void) {
    ptd *t = (ptd *)rx;
    for (;;) {
        uint8_t n = t->endpoint >> 4, cc;
        uint16_t size;
        endpoint *e;
        if (n) {
            if (pad_type_usb == PAD_BT_DONGLE) n = t->direction == DIR_OUT ? 3 : n;
            else n = t->direction == DIR_IN ? 1 : 2;
        }
        e = ep + n;
        e->toggle = t->status & 4;
        cc = t->status & 0xf0;
        if (t->status & 8) {                                             /* still active */
            if (n && ++e->errors >= 4) { t->status |= 0xf0; finish(e, t); }
            else {
                uint8_t len = t->length + 8;
                memcpy(tx_ptr, t, len);
                tx_last = tx_ptr + 3;
                *tx_last &= ~8;
                e->toggle ^= 4;
                if (len & 3) len += 4 - (len & 3);
                tx_ptr += len;
                tx_len += len;
            }
        } else if (!cc) finish(e, t);
        else if (cc == 0x90) { t->status &= 0x0f; finish(e, t); }        /* short packet is fine */
        else {
            if (cc == 0x40) e->errors = 3;                               /* STALL: do not retry */
            e->toggle ^= 4;
            if (++e->errors < 4) { e->state = EP_IDLE; e->wait = 0; usb_host_queue(n, 0, t->data, t->length); }
            else finish(e, t);
        }
        if (t->endpoint & 8) break;
        size = t->length + 8;
        if (size & 3) size += 4 - (size & 3);
        t = (ptd *)((uint8_t *)t + size);
        if ((int16_t)((uint8_t *)t - rx) >= sent_len) break;
    }
    sent_len = 0;
}

/* ---- which controller is it ------------------------------------------------------------------------- */

#if FIRMWARE_VERSION >= 150
/* DualSense: driven as a DualShock 4 with its own reports, see dualsense.c */
static uint8_t is_dualsense(uint16_t pid) { return pad_vid == 0x054c && IS_DUALSENSE_PID(pid); }

void dualsense_usb_input(ptd *t);                                        /* dualsense.c */
uint8_t dualsense_usb_output(void);
#endif

uint8_t pad_type_by_vid_pid(uint16_t pid) {                              /* 0x771e */
    uint8_t i;
#if FIRMWARE_VERSION >= 150
    if (is_dualsense(pid)) return PAD_PS4;
#endif
    for (i = 0; i < VID_PID_PAIRS; i++) {
        uint16_t p = F_VID_PID + 5 * i;
        if (pgm_read_word(p) == pad_vid && pgm_read_word(p + 2) == pid) return pgm_read_byte(p + 4);
    }
    return PAD_UNKNOWN;
}

uint8_t pad_type_by_class(uint8_t cls, uint8_t sub, uint8_t proto, uint16_t table, uint8_t size) {   /* 0x7762 */
    uint8_t i;
    for (i = 0; i < size; i += 4)
        if (pgm_read_byte(table + i) == cls && pgm_read_byte(table + i + 1) == sub && pgm_read_byte(table + i + 2) == proto)
            return pgm_read_byte(table + i + 3);
    return PAD_UNKNOWN;
}

uint8_t get_controller_type(void) {                                      /* 0x559a */
    if (pad_type_usb == PAD_PS4 || pad_type_wireless == BT_DS4) return 0x40;
    if (pad_type_usb == PAD_PS3 || pad_type_usb == PAD_HID || pad_type_wireless == BT_DS3) return 0x10;
    if (pad_type_usb == PAD_XB1) return 0x50;
    if (pad_type_usb == PAD_X360 || pad_type_wireless == BT_X360) return 0x20;
    if (pad_type_wireless == BT_WII || pad_type_wireless == BT_WIIU_PRO) return 0x30 | wii_extension;
    return 0;
}

uint8_t get_pad_status(void) {                                           /* 0x5568: 8 connected, 0x10 unsupported */
    switch (pad_type_usb) {
    case PAD_NONE: return 0;
    case PAD_X360_RECEIVER: case PAD_BT_DONGLE: return pad_type_wireless ? 8 : 0;
    case PAD_PS3: case PAD_X360: case PAD_HID: case PAD_PS4: case PAD_XB1: return 8;
    }
    return 0x10;
}

/* ---- controller reports ----------------------------------------------------------------------------- */

/* The main loop swaps the buffers: it takes report_next as current and clears the pointer. */
static uint8_t *next_report(void) {
    if (!report_next) report_next = report_cur == pad_reports[0] ? pad_reports[1] : pad_reports[0];
    return report_next;
}

/* Puts a neutral report of the connected controller in the buffer. */
void pad_report_reset(void) {                                            /* 0x75a6 */
    uint8_t *r = pad_reports[0], i;
    report_cur = 0;
    memset(pad_reports, 0, sizeof pad_reports);
    report_next = r;
    if (pad_type_usb == PAD_PS4 || pad_type_wireless == BT_DS4) {
        memset(r, 0x7f, 4);
        r[4] = 8;
        r[21] = 0x20;
    } else if (pad_type_usb == PAD_PS3 || pad_type_wireless == BT_DS3) {
        memset(r + 4, 0x7f, 4);
        for (i = 39; i < 47; i += 2) r[i] = 2;
    } else if (pad_type_usb == PAD_XB1 || pad_type_usb == PAD_X360 || pad_type_wireless == BT_X360) {
    } else if (pad_type_wireless == BT_WII) {
        memset(r + 2, 0x80, 3);
        memset(r + 5, 0xff, 10);
        if (wii_extension == 1) { r[15] = r[16] = 0x7e; r[17] = r[18] = r[19] = 0x80; r[20] = 3; }
        else if (wii_extension == 2) { r[15] = 0x5f; r[16] = 0xdf; r[17] = 0xaf; r[18] = 0xef; r[19] = r[20] = 0xff; }
    } else if (pad_type_wireless == BT_WIIU_PRO) {
        for (i = 2; i < 10; i += 2) { r[i] = 0; r[i + 1] = 8; }
        r[10] = 0xe2;
        r[11] = 3;
    } else if (pad_type_wireless == BT_DS3_CLONE) {
        memset(r + 4, 0x7f, 4);
        for (i = 21; i < 29; i += 2) r[i] = 2;
    }
    pad_changed = 1;
}

static void battery_set(uint8_t level, uint8_t charging) { battery.level = level; battery.charging = charging; battery.changed = 1; }

/* Reply of the interrupt IN endpoint, or NULL */
static const ptd *take_report(void) {
    if (ep[1].state != EP_DONE) return 0;
    ep[1].state = EP_IDLE;
    return ep[1].reply->actual ? ep[1].reply : 0;
}

static void poll_again(void) { usb_host_queue(1, 0, 0, ep[1].max_packet); }
static void out_done(void) { if (ep[2].state == EP_DONE) ep[2].state = EP_IDLE; }

/* ---- drivers ---------------------------------------------------------------------------------------- */

/* Hands the console's authentication request over to the controller; see relay_submit in console_device.c. */
void auth_relay_pump(uint8_t reset) {                                    /* 0x97ac */
    int8_t r;
    if (reset || !relay.state) { memset(&relay, 0, sizeof relay); relay.state = 1; return; }
    if (relay.state != 4) return;
    r = usb_host_control(0, (uint8_t *)&relay.setup, 0, relay.data, relay.setup.wLength);
    if (r < 0) usb_host_task(1);
    else if (r > 0) relay.state = 2;
}

void pad_task_hid(uint8_t restart) {                                     /* 0x95ca */
    const ptd *t;
    uint16_t len;
    int8_t r;
    if (restart) hid_state = 0;
    switch (hid_state) {
    case 0:
        pad_report_reset();
        feedback_resend(1);
        hid_state = 2;
        break;
    case 2:                                                              /* GET_DESCRIPTOR(report) */
        len = hid_map.length > 243 ? 243 : hid_map.length;
        memset(desc, 0, 8);
        desc[0] = 0x81;
        desc[1] = 6;
        desc[3] = 0x22;
        memcpy(desc + 6, &hid_map.length, 2);
        r = usb_host_control(0, desc, 0, 0, len);
        if (r < 0) hid_state = 0;
        else if (r > 0) {
            if (hid_descriptor_parse(pad_vid, ep[0].reply->data, len, &hid_map)) hid_state = 1;
            else { hid_state = 3; pad_type_usb = PAD_UNKNOWN; }
        }
        break;
    case 1:
        out_done();
        fb->led_changed = fb->rumble_changed = fb->turn_off = 0;         /* nothing to send to a generic device */
        if ((t = take_report())) {
            uint8_t with_id = hid_map.report_id != 0;
            if (!with_id || t->data[0] == hid_map.report_id)
                memcpy(next_report(), t->data + with_id, (t->actual > 51 ? 51 : t->actual) - with_id);
        }
        poll_again();
    }
}

#if FIRMWARE_VERSION >= 150
#define SEND_OUTPUT() dualsense_usb_output()
#else
#define SEND_OUTPUT() ps4_send_output()
#endif
void pad_task_ps4(uint8_t restart) {                                     /* 0x9ca6 */
    const ptd *t;
    if (restart) ps4_state = 0;
    switch (ps4_state) {
    case 0:
        pad_report_reset();
        feedback_resend(1);
        auth_relay_pump(1);
        if (get_console_type() == 3) console_connect();                  /* restart the exchange with this controller */
        ep[1].interval = 1;
        ps4_state = 1;
        break;
    case 1:
        if (relay.state == 4) { auth_relay_pump(0); if (relay.state == 4) ps4_state = 3; }
        out_done();
        if ((fb->rumble_changed || fb->led_changed || fb->turn_off) && SEND_OUTPUT()) {
            fb->led_changed = fb->rumble_changed = 0;
            if (fb->turn_off) { fb->turn_off = 0; host_delay = 255; ps4_state = 2; }
        }
#if FIRMWARE_VERSION >= 150
        if (ep[1].state == EP_DONE) dualsense_usb_input(ep[1].reply);
#endif
        t = take_report();
        if (t && t->data[0] == 1) {
            uint8_t b = t->data[30], level = (b & 0x0f) * 10 / 9;
            memcpy(next_report(), t->data + 1, 51);
            if (b != battery.raw) {
                battery.raw = b;
                if (level < 10) battery_set(level, (b & 0xf0) == 0x10); else battery_set(10, 0);
            }
        }
        if (ps4_state == 1) poll_again();
        break;
    case 2: if (!host_delay) usb_host_task(1); break;
    case 3: auth_relay_pump(0); if (relay.state != 4) ps4_state = 1; break;
    case 99: ps4_state = pgm_read_byte(F_SPARE_STATE_PS4);               /* never entered in the traced code */
    }
}

static uint8_t pairing_failed(void) {                                    /* next state */
    if (!ps3_pairing) return 0;
    ps3_pairing = 2;
    return 1;
}

void pad_task_ps3(uint8_t restart) {                                     /* 0xa052 */
    const ptd *t;
    int8_t r;
    switch (restart ? 0 : ps3_state) {
    case 0:
        ps3_pairing = 0;
        pad_report_reset();
        ps3_state = 2;
        break;
    case 2:
        r = usb_host_control(F_PS3_GET_01, 0, 0, desc, 64);
        if (r) ps3_state = r < 0 ? 0 : 3;
        break;
    case 3:
        memset(desc, 0, 48);
        desc[4] = 3;
        desc[5] = 1;
        desc[6] = 0xa0;                                                  /* selects the calibration block */
        r = usb_host_control(F_PS3_SET_EF, 0, 0, desc, 48);
        if (r) ps3_state = r < 0 ? 0 : 4;
        break;
    case 4:
        r = usb_host_control(F_PS3_GET_EF, 0, 0, desc, 64);
        if (r > 0) ps3_store_calibration(desc + 17);
        if (r) ps3_state = r < 0 ? 0 : 5;
        break;
    case 5:                                                              /* 42 0c 00 00: start reporting */
        r = usb_host_control(F_PS3_SET_F4, 0, F_PS3_START, 0, 4);
        if (r < 0) ps3_state = 0;
        else if (r > 0) { feedback_resend(1); ps3_state = load_ps3_auto_pair() ? 10 : 1; }
        break;
    case 8:                                                              /* 42 0b 00 00: turn off */
        r = usb_host_control(F_PS3_SET_F4, 0, F_PS3_STOP, 0, 4);
        if (r < 0) ps3_state = 1;
        else if (r > 0) { host_delay = 255; ps3_state = 9; }
        break;
    case 9: if (!host_delay) usb_host_task(1); break;
    case 10:                                                             /* read the host address stored in the pad */
        r = usb_host_control(F_PS3_GET_ADDRESS, 0, 0, desc, 64);
        if (r < 0) ps3_state = pairing_failed();
        else if (r > 0) {
            if (!host_address_matches(desc + 2)) ps3_state = 11;
            else { ps3_pairing = 0; ps3_state = 1; }
        }
        break;
    case 11:                                                             /* write the address of our Bluetooth dongle */
        if (load_host_address(desc + 2)) {
            if (ps3_pairing) ps3_pairing = 2;
            ps3_state = 1;
            break;
        }
        desc[0] = 1;
        desc[1] = 0;
        r = usb_host_control(F_PS3_SET_ADDRESS, 0, 0, desc, 8);
        if (r < 0) ps3_state = pairing_failed();
        else if (r > 0) { ps3_pairing = 0; ps3_state = 1; }
        break;
    case 1:
        out_done();
        if (fb->turn_off) { fb->turn_off = 0; ps3_state = 8; }
        else if (ps3_pairing == 1) ps3_state = 10;
        else if (fb->led_changed || fb->rumble_changed) {
            ps3_build_output();
            if (usb_host_queue(2, 0, desc, 49)) fb->led_changed = fb->rumble_changed = 0;
        }
        if ((t = take_report()) && t->data[0] == 1 && !t->data[1]) {
            uint8_t b = t->data[30];
            memcpy(next_report(), t->data + 2, 47);
            if (b != battery.raw) {
                if (b < 6) battery_set(b * 2, 0); else battery_set(10, b == 0xee);
                battery.raw = b;
            }
        }
        if (ps3_state == 1) poll_again();
    }
}

/* Called by the PC command 0x0b: waits up to 3.8 s. 0 ok, 1 no DualShock 3 connected, 2 failed */
uint8_t ps3_pair(void) {                                                 /* 0xa3b0 */
    uint8_t i;
    volatile uint8_t *p = &ps3_pairing;
    if (pad_type_usb != PAD_PS3) return 1;
    *p = 1;
    for (i = 255; i && *p == 1; i--) delay_ticks(15);
    if (!*p) return 0;
    *p = 0;
    return 2;
}

/* The console only accepts what the genuine controller sends, so everything but input is passed through. */
static void xb1_packet(const ptd *t) {
    const uint8_t *d = t->data;
    uint8_t *r;
    if (d[0] == 7 && (d[1] & 0xef) == 0x20) {                            /* guide button */
        r = next_report();
        if (report_cur) memcpy(r, report_cur, 51);
        xb1_guide = d[4] & 1;
        r[0] = xb1_guide;
        if (d[1] == 0x30) {                                              /* acknowledge */
            memset(desc, 0, 13);
            desc[0] = 1;
            desc[1] = 0x20;
            desc[2] = d[2];
            desc[3] = 9;
            desc[5] = 7;
            desc[6] = 0x20;
            desc[7] = 2;
            usb_host_queue(2, 0, desc, 13);
        }
    } else if (d[0] == 0x20 && !d[1]) {                                  /* input */
        uint8_t n = d[3];
        r = next_report();
        r[0] = xb1_guide;
        if (n == 0x1d) {                                                 /* Elite: second half is the unmapped state */
            n = 14;
            r[29] = d[32];
            if (d[32] & 0x20) d += 14;
        }
        memcpy(r + 1, d + 4, n);
    } else {
        relay.setup.bRequest = t->actual > 64 ? 64 : t->actual;
        if (!console_send_raw(d, relay.setup.bRequest)) { memcpy(desc, t->data, relay.setup.bRequest); xb1_state = 20; }
    }
}

void pad_task_xb1(uint8_t restart) {                                     /* 0xa4dc */
    const ptd *t;
    int8_t r;
    if (restart) xb1_state = 0;
    switch (xb1_state) {
    case 0:
        pad_report_reset();
        feedback_resend(1);
        last_rumble[0] = !fb->rumble[0];
        memset(&relay, 0, sizeof relay);
        fb->turn_off = fb->rumble_changed = 0;
        xb1_state = link_status() & 0x40 && !get_console_type() ? 1 : 2; /* the console itself wakes the controller */
        break;
    case 2: if (usb_host_transfer(1, 0, 0, ep[1].max_packet)) xb1_state = 3; break;
    case 3: r = usb_host_transfer(2, F_XB1_START, 0, 5); if (r) xb1_state = r < 0 ? 2 : 4; break;
    case 4: if (usb_host_transfer(1, 0, 0, ep[1].max_packet)) xb1_state = 5; break;
    case 5: r = usb_host_transfer(2, F_XB1_LED, 0, 7); if (r) xb1_state = r < 0 ? 4 : 1; break;
    case 10:
        r = usb_host_transfer(2, F_XB1_OFF, 0, 5);
        if (r < 0) xb1_state = 0;
        else if (r > 0) { pad_type_usb = PAD_NONE; fb->turn_off = 0; xb1_state = 11; }
        break;
    case 11: if (link_status() & 0x40) usb_host_task(1); break;
    case 20: if (console_send_raw(desc, relay.setup.bRequest)) xb1_state = 1; break;
    case 1:
        out_done();
        if (relay.state == 1) { if (usb_host_queue(2, 0, relay.data, relay.setup.bmRequestType)) relay.state = 0; }
        else if (fb->turn_off) xb1_state = 10;
        else if (fb->led_changed) fb->led_changed = 0;
        else if (fb->rumble_changed && xb1_send_rumble()) fb->rumble_changed = 0;
        if ((t = take_report())) xb1_packet(t);
        if (xb1_state == 1) poll_again();
    }
}

void pad_task_x360(uint8_t restart) {                                    /* 0xa9ec */
    const ptd *t;
    uint8_t s;
    if (restart) x360_state = 0;
    switch (x360_state) {
    case 0:
        pad_report_reset();
        feedback_resend(1);
        last_rumble[0] = !fb->rumble[0];
        x360_state = 1;
        if (link_status() & 0x40 && !get_console_type()) { console_connect(); auth_relay_pump(1); x360_state = 2; }
        break;
    case 2:                                                              /* only relaying the authentication */
        s = link_status();
        if (s == 0x20 || (!s && !host_delay)) x360_state = 1;
        else if (s) { auth_relay_pump(0); host_delay = 255; }
        break;
    case 1:
        if (hub.present == 1 && console_type == 2) { hub.present = 0; host_state = 0x2a; break; }
        out_done();
        if (fb->turn_off) fb->turn_off = 0;
        else if (fb->led_changed) {
            x360_build_led();
            if (ep_count < 3 || usb_host_queue(2, 0, desc, 3)) fb->led_changed = 0;
        } else if (fb->rumble_changed && (ep_count < 3 || x360_send_rumble())) fb->rumble_changed = 0;
        if ((t = take_report()) && !t->data[0] && t->data[1] >= 18) memcpy(next_report(), t->data + 2, 18);
        poll_again();
    }
}

void pad_task_x360_wireless(uint8_t restart) {                           /* 0xab90 */
    const ptd *t;
    if (restart) x360w_state = 0;
    switch (x360w_state) {
    case 0:
        feedback_resend(1);
        last_rumble[0] = !fb->rumble[0];
        x360w_state = 2;
        break;
    case 2:                                                              /* ask the receiver who is connected */
        desc[0] = 8;
        desc[1] = 0;
        if (usb_host_queue(2, 0, desc, 2)) x360w_state = 1;
        break;
    case 1:
        out_done();
        if (fb->turn_off) {
            memset(desc, 0, 12);
            desc[2] = 8;
            desc[3] = 0xc0;
            if (usb_host_queue(2, 0, desc, 12)) fb->turn_off = 0;
        } else if (fb->led_changed) {
            x360_build_led();
            if (usb_host_queue(2, 0, desc, 12)) fb->led_changed = 0;
        } else if (fb->rumble_changed && x360_send_rumble()) fb->rumble_changed = 0;
        if ((t = take_report())) {
            const uint8_t *d = t->data;
            if (!d[0]) {
                if ((d[1] & 0x0f) == 1) memcpy(next_report(), d + 6, 18);
                if ((d[3] & 0xf0) == 0x10) {
                    uint8_t b = battery.raw = d[4];
                    battery.level = b >= 0xe0 ? 10 : b >= 0xd0 ? 9 : b >= 0xc0 ? 8 : b >= 0xb0 ? 7 : b >= 0xa0 ? 6 : b >= 0x90 ? 4 : 2;
                    battery.changed = 1;
                }
            } else if (d[0] == 8) {                                      /* controller appeared or left */
                if (!(d[1] & 0x80)) {
                    pad_type_wireless = BT_NONE;
                    pad_report_reset();
                    battery.raw = 0;
                    battery.level = 10;
                    battery.changed = 1;
                } else if (!pad_type_wireless) {
                    pad_type_wireless = BT_X360;
                    pad_report_reset();
                    feedback_resend(1);
                }
            }
        }
        poll_again();
    }
}

/* ---- enumeration ------------------------------------------------------------------------------------ */

void usb_host_init(feedback *f) {                                        /* 0x54a6 */
    if (f) fb = f;
    memset(host_memory, 0, sizeof host_memory);
    isp_write_cmd_data32(0x81, 0, 0x0600);                               /* HcControl: USB suspend... */
    isp_write_cmd_data16(0xa0, 0x180b);                                  /* HcHardwareConfiguration */
    isp_write_cmd_data32(0x8d, 0x2000, 0x2edf);                          /* HcFmInterval */
    isp_write_cmd_data16(0xaa, 0x0400);                                  /* ITL buffer */
    isp_write_cmd_data16(0xab, 0x0800);                                  /* ATL buffer */
    isp_write_cmd_data32(0x84, 0x8000, 0x0040);                          /* HcInterruptEnable: root hub change */
    isp_write_cmd_data16(0xa5, 3);                                       /* HcuPInterruptEnable: SOF, ATL */
    isp_write_cmd_data32(0x92, 0x0500, 0x0201);                          /* root hub descriptors */
    isp_write_cmd_data32(0x93, 0, 0);
    isp_write_cmd_data32(0x94, 1, 0);                                    /* port power on */
    isp_write_cmd_data32(0x81, 0, 0x0680);                               /* ...operational */
}

static void reset_port(void) { isp_write_cmd_data32(0x95, 0, 0x10); }

/* One control transfer of the state machine; an error starts everything over. Returns 1 when done. */
static uint8_t done(int8_t r) {
    if (r < 0) host_state = 0;
    return r > 0;
}

static uint8_t request(uint8_t type, uint8_t code, uint16_t value, uint16_t index, uint8_t len) {
    req.bmRequestType = type;
    req.bRequest = code;
    req.wValue = value;
    req.wIndex = index;
    req.wLength = len;
    return done(usb_host_control(0, (uint8_t *)&req, 0, len ? hub.buf : 0, len));
}

enum { GET_STATUS = 0, SET_FEATURE = 3, SET_ADDRESS = 5, GET_DESCRIPTOR = 6, SET_CONFIGURATION = 9 };
enum { PORT_RESET = 4, PORT_POWER = 8 };
enum { HUB_ADDRESS = 0x10, AUTH_ADDRESS = 0x11, SECOND_ADDRESS = 0x12 };

static uint8_t port_feature(uint8_t feature, uint8_t port) { return request(0x23, SET_FEATURE, feature, port, 0); }
static void talk_to(uint8_t a, uint8_t max_packet) { address = a; ep[0].max_packet = max_packet; }

static void set_endpoint(uint8_t n, const uint8_t *d) {
    ep[n].number = d[2] << 4;
    ep[n].max_packet = d[4];
    ep[n].interval = d[6];
}

/* Reads the interface and endpoint descriptors in desc and chooses the driver. 0 = unsupported */
static uint8_t choose_driver(void) {
    int8_t off = desc[0];
    const uint8_t *d = desc + off;
    uint8_t n = d[4], wanted = 5;
#if FIRMWARE_VERSION >= 150
    if (is_dualsense(pad_pid)) desc[2] = 0xe1;                           /* takes the same way */
#endif
    if ((desc[2] == 0xe7) || desc[2] == 0xe1) {                            /* DualShock 4 v2: HID comes after the audio interfaces, use a fixed descriptor */
        memcpy_P(desc, (const void *)F_DS4_CONFIG, 41);
        off = desc[0];
        d = desc + off;
        n = d[4];
    }
    if (pad_type_usb == PAD_NONE)
        pad_type_usb = desc[4] && d[1] == 4 ? pad_type_by_class(d[5], d[6], d[7], F_CLASSES_INTERFACE, 20) : PAD_UNKNOWN;
    host_state = 10;
    if (d[1] != 4 || n < 1 || n > 3) return 0;
#define NEXT() (off = (uint8_t)off + *d, d = desc + off)
    switch (pad_type_usb) {
    case PAD_PS4: pad_task = pad_task_ps4; wanted = 0x21; break;
    case PAD_PS3: pad_task = pad_task_ps3; wanted = 0x21; break;
    case PAD_HID: pad_task = pad_task_hid; wanted = 0x21; break;
    case PAD_XB1: pad_task = pad_task_xb1; break;
    case PAD_X360: pad_task = pad_task_x360; break;
    case PAD_X360_RECEIVER: pad_task = pad_task_x360_wireless; break;
    case PAD_BT_DONGLE:                                                  /* HCI events, ACL in, ACL out */
        pad_task = pad_task_bluetooth;
        if (n != 3) return 0;
        while (d[1] != 5) NEXT();
        NEXT();
        if (d[4] != 64) return 0;
        NEXT();
        if (d[4] != 64) return 0;
        ep[1].number = 0x10; ep[1].max_packet = 16; ep[1].interval = 1; ep[1].direction = DIR_IN;
        ep[2].number = 0x20; ep[2].max_packet = 64; ep[2].interval = 1; ep[2].direction = DIR_IN;
        ep[3].number = 0x20; ep[3].max_packet = 64; ep[3].interval = 1; ep[3].direction = DIR_OUT;
        ep_count += 3;
        return 1;
    default: return 0;
    }
    if (wanted == 0x21) {                                                /* HID class descriptor gives the report length */
        if (d[5] != 3 || d[6]) return 0;
        while (d[1] != 0x21) NEXT();
        if (!d[5] || d[6] != 0x22) return 0;
        memcpy(&hid_map.length, d + 7, 2);
    }
    while (d[1] != 5) NEXT();
    ep[1].direction = DIR_IN;
    if (d[2] & 0x80) {
        set_endpoint(1, d);
        if (n == 3) return 0;
    } else {
        set_endpoint(2, d);
        if (n != 2) return 0;
    }
    if (n == 2) {
        NEXT();
        set_endpoint(d[2] & 0x80 ? 1 : 2, d);
        ep[2].direction = DIR_OUT;
    }
    ep_count += n;
    return 1;
#undef NEXT
}

/* Request of the console sent to the licensed controller at address 0x11 behind the hub */
static uint8_t forward(uint8_t len) {
    talk_to(AUTH_ADDRESS, 64);
    PORTF &= ~1;
    if (!done(usb_host_control(0, (uint8_t *)&hub.fwd, 0, hub.buf, len))) return 0;
    address = 1;
    host_state = 11;
    return 1;
}

static void forwarded(void) { PORTF |= 1; pad_task(0); }

static void next_state(uint8_t s, uint8_t delay) { host_state = s; host_delay = delay; }

void hub_next_port(void);                                                /* fixes.c */

static void enumerate(void) {
    uint8_t second = hub.dev_type[0] != 0, type;
    switch (host_state) {
    case 0:                                                              /* start over */
        memset(host_memory, 0, sizeof host_memory);
        pad_changed = 1;
        battery.raw = battery.charging = battery.changed = 0;
        battery.level = 10;
        tx_ptr = tx;
        next_state(2, 255);
        break;
    case 2: if (!host_delay) host_state = 3; break;
    case 3:                                                              /* HcRhPortStatus */
        if (!(isp_read_data32(0x15) & 1)) { host_state = 1; break; }     /* 1 = wait for a connection change */
        low_speed = isp_read_data32(0x15) & 0x200 ? 4 : 0;
        ep[0].max_packet = 8;
        ep_count = 1;
        reset_port();
        next_state(4, 100);
        break;
    case 4: if (!host_delay) host_state = 5; break;
    case 5:
        if (!done(usb_host_control(F_GET_DEVICE_8, 0, 0, desc, 8))) break;
        device_identity_check();
        ep[0].max_packet = desc[7];
        reset_port();
        next_state(6, 100);
        break;
    case 6:
        if (host_delay) break;
        hub.present = desc[4] == 9;
        host_state = hub.present ? 0x10 : 7;
        break;
    case 7:
        if (!done(usb_host_control(F_SET_ADDRESS, 0, 0, 0, 0))) break;
        address = pgm_read_byte(F_SET_ADDRESS + 2);
        host_state = 8;
        break;
    case 8:
        if (!done(usb_host_control(F_GET_DEVICE, 0, 0, desc, 18))) break;
        memcpy(&pad_vid, desc + 8, 2);
        memcpy(&pad_pid, desc + 10, 2);
        pad_type_usb = pad_type_by_vid_pid(*(uint16_t *)(desc + 10));
        if (pad_type_usb == PAD_UNKNOWN) pad_type_usb = pad_type_by_class(desc[4], desc[5], desc[6], F_CLASSES_DEVICE, 20);
        host_state = pad_type_usb == PAD_UNKNOWN ? 1 : 9;
        break;
    case 9:
        if (!done(usb_host_control(F_GET_CONFIG, 0, 0, desc, 64))) break;
        config_interfaces = desc[4];
        if (!choose_driver()) { pad_task = 0; pad_type_usb = PAD_UNKNOWN; host_state = 1; }
        break;
    case 10:
        if (!done(usb_host_control(F_SET_CONFIG, 0, 0, 0, 0))) break;
        pad_task(1);
        host_state = pad_type_usb == PAD_XB1 && config_interfaces != 1 && (uint8_t)pad_pid != 0xea ? 12 : 11;
        break;
    case 11: pad_task(0); break;

    /* a composite Xbox One device; both writes below miss their variables by two bytes in the original */
    case 12:
        hub_address_unused = HUB_ADDRESS;
        if (request(0x80, GET_DESCRIPTOR, 0x0100, 0, 8)) { hub.max_packet = max_packet_unused = hub.buf[7]; next_state(13, 255); }
        break;
    case 13: if (request(0x80, GET_DESCRIPTOR, 0x0200, 0, 64)) next_state(14, 255); break;
    case 14: if (request(0, SET_CONFIGURATION, 1, 0, 0)) next_state(11, 255); break;

    /* hub */
    case 0x10: if (request(0, SET_ADDRESS, HUB_ADDRESS, 0, 0)) next_state(0x11, 255); break;
    case 0x11:
        address = HUB_ADDRESS;
        if (request(0x80, GET_DESCRIPTOR, 0x0100, 0, 8)) { hub.max_packet = ep[0].max_packet = hub.buf[7]; next_state(0x12, 255); }
        break;
    case 0x12: if (request(0x80, GET_DESCRIPTOR, 0x0200, 0, 64)) next_state(0x13, 255); break;
    case 0x13: if (request(0, SET_CONFIGURATION, 1, 0, 0)) next_state(0x14, 255); break;
    case 0x14:
        if (!request(0xa0, GET_DESCRIPTOR, 0, 0, 64)) break;
        hub.ports = hub.buf[2];
        hub.port = hub.ports + 1;
        hub.individual_power = hub.buf[3] & 1;
        memset(hub.dev_port, 0, 4);
        hub.auth_device = hub.retries = hub.unused = 0;
        next_state(0x15, 255);
        break;
#if FIRMWARE_VERSION >= 150
    case 0x15: hub_next_port(); break;
#else
    case 0x15: host_state = --hub.port ? 0x16 : 0; break;                /* ports from the last to the first */
#endif
    case 0x16:
        talk_to(HUB_ADDRESS, hub.max_packet);
        if (request(0xa3, GET_STATUS, 0, hub.port, 4)) host_state = 0x17;
        break;
    case 0x17: if (port_feature(PORT_POWER, hub.port)) next_state(0x18, 255); break;
    case 0x18: if (!host_delay) host_state = 0x19; break;
    case 0x19: if (request(0xa3, GET_STATUS, 0, hub.port, 4)) host_state = 0x1a; break;
    case 0x1a: if (port_feature(PORT_RESET, hub.port)) next_state(0x1b, 100); break;
    case 0x1b: if (!host_delay) host_state = 0x1c; break;
    case 0x1c:
        if (request(0xa3, GET_STATUS, 0, hub.port, 4))
            host_state = hub.buf[0] == 3 ? 0x1e : hub.buf[0] == 1 ? 0x1a : 0x15;   /* enabled / connected only / empty */
        break;
    case 0x1d:
        if (hub.retries == 100) { hub.retries = 0; host_state = 0x15; }
        else { hub.retries++; host_state = 0x1b; }
        break;
    case 0x1e:
        address = 0;
        if (!request(0x80, GET_DESCRIPTOR, 0x0100, 0, 8)) break;
        ep[0].max_packet = hub.dev_max_packet[second] = hub.buf[7];
        host_state = 0x1f;
        break;
    case 0x1f:
        address = 0;
        if (request(0x80, GET_DESCRIPTOR, 0x0100, 0, 18)) { memcpy(&hub.dev_vid, hub.buf + 8, 4); host_state = 0x20; }
        break;
    case 0x20:
        if (!request(0x80, GET_DESCRIPTOR, 0x0200, 0, 64)) break;
        memcpy(hub.dev_class, hub.buf + 14, 3);
        pad_vid = hub.dev_vid;
        type = pad_type_by_vid_pid(hub.dev_pid);
        if ((uint8_t)hub.dev_pid == 0x55) hub.auth_device = 0x55;
        if (type == PAD_UNKNOWN) type = pad_type_by_class(hub.dev_class[0], hub.dev_class[1], hub.dev_class[2], F_CLASSES_INTERFACE, 40);
        if (type == PAD_UNKNOWN) { host_state = 0x15; break; }
        hub.dev_port[second] = hub.port;
        hub.dev_type[second] = type;
        host_state = 0x21;
        break;
    case 0x21:
        talk_to(HUB_ADDRESS, hub.max_packet);
        if (port_feature(PORT_RESET, hub.port)) { next_state(0x22, 100); address = 0; }
        break;
    case 0x22:
        if (host_delay) break;
        if (!hub.present) { ep[0].max_packet = hub.dev_max_packet[0]; host_state = 0x24; }
        else if (!hub.dev_type[1]) host_state = 0x23;
        else {                                                           /* the second device is used as the controller */
            ep[0].max_packet = hub.dev_max_packet[1];
            ep_count = 1;
            host_state = 7;
            if (console_type == 3) console_connect();
        }
        break;
    case 0x23:                                                           /* the first one stays for authentication */
        talk_to(0, hub.dev_max_packet[0]);
        if (request(0, SET_ADDRESS, AUTH_ADDRESS, 0, 0)) host_state = 0x15;
        break;
    case 0x24:
        talk_to(HUB_ADDRESS, hub.max_packet);
        if (!port_feature(PORT_RESET, hub.dev_port[0])) break;
        talk_to(0, hub.dev_max_packet[0]);
        next_state(0x25, 100);
        ep_count = 1;
        break;
    case 0x25: if (!host_delay) host_state = 7; break;

    case 0x26: if (forward(8)) forwarded(); break;
    case 0x27: if (forward(64)) forwarded(); break;
    case 0x28: if (forward(16)) { ep0_send(1, 0, hub.buf, 16); forwarded(); } break;
    case 0x29: if (forward(64)) { ep0_send(1, 0, hub.buf, 64); forwarded(); } break;

    /* Xbox: the genuine controller has done its part, switch to the other device */
    case 0x2a:
        talk_to(HUB_ADDRESS, hub.max_packet);
        if (port_feature(PORT_RESET, hub.dev_port[1])) { next_state(0x2b, 100); address = 0; }
        break;
    case 0x2b: if (!host_delay) host_state = 0x2c; break;
    case 0x2c: if (request(0, SET_ADDRESS, SECOND_ADDRESS, 0, 0)) next_state(0x2d, 100); break;
    case 0x2d:
        talk_to(HUB_ADDRESS, hub.max_packet);
        if (!port_feature(PORT_RESET, hub.dev_port[0])) break;
        talk_to(0, hub.dev_max_packet[0]);
        next_state(0x2e, 100);
        ep_count = 1;
        break;
    case 0x2e: if (!host_delay) host_state = 7; break;
    case 0x42: host_state = pgm_read_byte(F_SPARE_STATE);                /* never entered in the traced code */
    }
}

void usb_host_task(uint8_t restart) {                                    /* 0x7c1a */
    if (restart) host_state = 0;
    if (isp_read_data16(0x2c) & 0x20) {                                  /* HcBufferStatus: ATL done */
        isp_read_block(rx, sent_len);
        collect_results();
    } else if (sent_len) return;
    enumerate();
    if (!tx_len) return;
    *tx_last |= 8;                                                       /* mark the last descriptor */
    isp_write_block(tx, tx_len);
    sent_len = tx_len;
    tx_len = 0;
    tx_ptr = tx;
}

void usb_host_isr(void) {                                                /* 0x94e2, INT1 */
    uint16_t irq = isp_read_data16(0x24);
    uint8_t i;
    if (irq & 1) {                                                       /* start of frame, 1 ms */
        for (i = 1; i < ep_count; i++) if (ep[i].wait) ep[i].wait--;
        if (host_delay) host_delay--;
        usb_host_task(0);
    } else if (irq & 2 && options & 2) usb_host_task(0);
    if (irq & 0x10 && isp_read_data32(0x15) & 0x10000) {               /* connection changed: something was plugged in or out */
        usb_host_task(1);
        isp_write_cmd_data32(0x95, 1, 0);
    }
    isp_write_cmd_data16(0xa4, irq);
}
