/* Reconstruction of the Bluetooth stack of CronusMAX PLUS v1.24: HCI, L2CAP, SDP query and HID for DualShock 3/4,
 * Wii Remote and Wii U Pro Controller through a USB dongle, 0xadb8-0xce58.
 * Checked by tests/verify_bluetooth_c.mjs against the original machine code. */
#include "version.h"
#include <stdint.h>
#include <string.h>
#include <avr/pgmspace.h>
extern uint8_t active_slot;              /* @0x0142 */

enum { BT_NONE, BT_DS3, BT_WII, BT_X360, BT_WIIU_PRO, BT_DS4 };
enum { EP_IDLE, EP_QUEUED, EP_DONE };

typedef struct { uint8_t actual, status, max_packet, endpoint, length, direction, address, zero, data[]; } ptd;
typedef struct { uint8_t number, max_packet, interval, direction, toggle, wait, errors; ptd *reply; uint8_t state; } endpoint;
typedef struct { uint8_t bmRequestType, bRequest; uint16_t wValue, wIndex, wLength; } usb_setup;
typedef struct {
    uint8_t turn_off, led_console[4], led_override, led[4], led_changed;
    uint8_t rumble_blocked, rumble[4], rumble_changed, rumble_scale;
} feedback;

enum { CH_SDP, CH_CONTROL, CH_INTERRUPT };

extern endpoint ep[4];                /* @0x0207: control, HCI events, ACL in, ACL out */
extern struct {                       /* @0x049d, outgoing or reassembled ACL packet */
    uint16_t handle, acl_length, length, cid;
    uint8_t payload[80];
} acl_buf;
extern struct {                       /* @0x01f4 */
    struct { uint16_t local, remote; } channel[3];
    uint8_t *packet;                  /* @0x0200, ACL packet being handled */
    uint8_t signal_id;                /* @0x0202 */
    uint8_t step;                     /* @0x0203, DualShock 3 start-up: 6, 7, 8; 1 = running */
    int16_t missing;                  /* @0x0204, bytes of a packet split over USB transfers */
    uint8_t wii_status;               /* @0x0206 */
} l2cap;
extern struct {                       /* @0x0596 */
    uint8_t incoming, connected, ready, timeout;
    uint16_t handle;                  /* with the "first packet" flag 0x2000 */
    uint8_t peer[6];
    uint8_t name_left;                /* rest of the 255-byte name event */
} bt;
extern uint8_t l2cap_state, hci_state;                                   /* @0x0122, 0x0124 */
extern uint8_t relay_divider;         /* @0x0120 */
extern uint8_t channel;               /* @0x0121 */
extern uint8_t sdp_transaction;       /* @0x0123 */
extern uint8_t rumble_hold;           /* @0x012f */
extern uint8_t rumble_mode;           /* @0x0130: 0 always, 1 and 2 only on change, 3 off */
extern uint8_t host_delay, pad_type_wireless, wii_extension;
extern uint8_t last_rumble[2];
extern struct { uint8_t raw, level, charging, changed; } battery;
extern feedback *fb;
extern uint8_t led_brightness;        /* @0x0150 */
extern uint8_t options;          /* @0x0152 */
extern struct { uint8_t state; usb_setup setup; uint8_t data[65]; } relay;                     /* @0x054c */
extern uint8_t accel_calibrated;      /* @0x0531 */
extern struct { int16_t zero, range; } accel_cal[2][3];                  /* @0x0532: Wii Remote, Nunchuk */
extern uint8_t pad_reports[2][51], *report_cur, *report_next;

uint8_t usb_host_queue(uint8_t n, uint16_t flash, const void *ram, uint8_t len);               /* 0x77b4 */
int8_t usb_host_control(uint16_t setup_flash, const void *setup, uint16_t data_flash, void *data, uint8_t len);
void pad_report_reset(void);                                             /* 0x75a6 */
void auth_relay_pump(uint8_t reset);                                     /* 0x97ac */
void ps3_store_calibration(const uint8_t *p);                            /* 0x9e76 */
void feedback_resend(uint8_t now);                                       /* 0x4324 */
uint8_t rumble_scaled(uint8_t i);                                        /* 0x43be */
uint8_t get_console_type(void);                                          /* 0x321a */
void console_connect(void);                                              /* 0x2f24 */
uint32_t crc32(const void *p, uint16_t len);                             /* 0x10cf0 */
uint8_t load_discovery(void);                                            /* 0x10562, EEPROM 0x38 */
uint8_t load_bt_rumble(void);                                          /* 0x10780, EEPROM 0x58 */
void update_host_address(const uint8_t *p);                              /* 0x1066e, EEPROM 0x49 */
uint8_t load_host_address(uint8_t *p);                                   /* 0x10690 */

/* Constant packets of the image */
enum {
    F_PS4_OUTPUT = 0x0e04, F_WII_INIT = 0x0e1f /* 23-byte register writes, overlapping */, F_WII_READ_NUNCHUK = 0x0e56,
    F_WII_READ_EXTENSION = 0x0e66, F_PS3_ENABLE = 0x0e81, F_PS3_GET_EF = 0x0e87, F_PS3_SET_EF = 0x0e8b, F_CONFIG_MTU = 0x0e93,
    F_SDP_QUERY = 0x0e97, F_HCI_SCAN_ENABLE = 0x0eb0, F_HCI_CLASS = 0x0eaa, F_HCI_READ_ADDRESS = 0x0eb4,
    F_HCI_CONNECT = 0x0eb7, F_HCI_RESET = 0x0ec7, F_HCI_INQUIRY = 0x0eca, F_PS3_OUTPUT = 0x0ef0
};

/* ---- L2CAP ------------------------------------------------------------------------------------------ */

/* Data already in acl_buf.payload when both pointers are 0 */
uint8_t l2cap_send(uint16_t cid, uint16_t flash, const uint8_t *ram, uint8_t len) {            /* 0xadb8 */
    acl_buf.handle = bt.handle;
    acl_buf.acl_length = len + 4;
    acl_buf.length = len;
    acl_buf.cid = cid;
    if (flash) memcpy_P(acl_buf.payload, (const void *)flash, len);
    else if (ram) memcpy(acl_buf.payload, ram, len);
    return usb_host_queue(3, 0, &acl_buf, len + 8);
}

enum { SIG_CONNECT = 2, SIG_CONNECTED, SIG_CONFIGURE, SIG_CONFIGURED, SIG_DISCONNECT, SIG_DISCONNECTED };

uint8_t l2cap_signal(uint8_t code, uint8_t id, uint16_t a, uint16_t b, uint16_t flash, const uint8_t *ram, uint8_t len) {   /* 0xae2a */
    uint8_t *p = acl_buf.payload;
    uint16_t size = len + 4;
    p[0] = code;
    p[1] = id;
    memcpy(p + 2, &size, 2);
    memcpy(p + 4, &a, 2);
    memcpy(p + 6, &b, 2);
    if (flash) memcpy_P(p + 8, (const void *)flash, len);
    else if (ram) memcpy(p + 8, ram, len);
    else memset(p + 8, 0, len);
    if (!++l2cap.signal_id) l2cap.signal_id = 1;
    return l2cap_send(1, 0, 0, len + 8);
}

/* From a PSM or one of our channel numbers */
static uint8_t channel_index(uint16_t v) {                               /* 0xaece */
    return v == 0x11 || v == 0x60 ? CH_CONTROL : v == 0x13 || v == 0x61 ? CH_INTERRUPT : CH_SDP;
}

/* Asks a DualShock 3 for its HID record; the answer is only paged through, not used. */
static uint8_t sdp_query(uint8_t continuation, uint16_t rest) {          /* 0xaef8 */
    uint8_t *p = acl_buf.payload, extra = 1;
    memcpy_P(p, (const void *)F_SDP_QUERY, 19);
    if (!continuation && !rest) { sdp_transaction = 0; p[19] = 0; }
    else { extra = 3; p[4] = 17; p[19] = continuation; memcpy(p + 20, &rest, 2); }
    p[2] = sdp_transaction++;
    p[3] = 0;
    return l2cap_send(l2cap.channel[CH_SDP].remote, 0, 0, 19 + extra);
}

/* ---- rumble and LEDs -------------------------------------------------------------------------------- */

void bt_load_rumble_mode(void) { rumble_mode = load_bt_rumble(); }     /* 0xaf6e */

/* Saves radio bandwidth: 1 = nothing has to be sent */
static uint8_t output_redundant(void) {
    if (rumble_mode == 3) {
        if (!fb->led_changed) return 1;
        fb->rumble[0] = fb->rumble[1] = 0;
        return 0;
    }
    if (rumble_mode != 1 && rumble_mode != 2) return 0;
    if (rumble_mode == 2 && rumble_hold) {                               /* hold the previous strength for a while */
        if (fb->rumble[0]) fb->rumble[0] = last_rumble[0];
        if (fb->rumble[1]) fb->rumble[1] = last_rumble[1];
    }
    if (fb->led_changed || !rumble_hold || fb->rumble[0] != last_rumble[0] || fb->rumble[1] != last_rumble[1]) return 0;
    rumble_hold--;
    return 1;
}

#if FIRMWARE_VERSION >= 150
uint8_t light_motor(void);                                               /* dualsense.c */
uint32_t white_bt_crc(uint8_t *p, uint16_t len);                         /* fixes.c */
#endif
uint8_t bt_ps4_output(void) {                                            /* 0xaf78 */
    uint8_t *p = acl_buf.payload;
    uint32_t crc;
    if (output_redundant()) return 1;
    memcpy_P(p, (const void *)F_PS4_OUTPUT, 27);
    memset(p + 27, 0, 48);
#if FIRMWARE_VERSION >= 150
    p[7] = light_motor();
#else
    p[7] = rumble_scaled(1);
#endif
    p[8] = rumble_scaled(0);
    if (fb->led[0]) p[11] |= led_brightness;                             /* blue */
    if (fb->led[1]) p[9] |= led_brightness;                              /* red */
    if (fb->led[2]) p[10] |= led_brightness;                             /* green */
    if (fb->led[3]) { p[9] |= led_brightness; p[11] |= led_brightness; }
#if FIRMWARE_VERSION >= 150
    crc = white_bt_crc(p, 75);
#else
    crc = crc32(p, 75);
#endif
    memcpy(p + 75, &crc, 4);
    return l2cap_send(l2cap.channel[CH_INTERRUPT].remote, 0, 0, 79);
}

uint8_t bt_ps3_output(void) {                                            /* 0xb0c8 */
    uint8_t *p = acl_buf.payload, i;
    if (output_redundant()) return 1;
    memcpy_P(p + 1, (const void *)F_PS3_OUTPUT, 49);
    p[0] = 0x52;
    p[4] = rumble_scaled(1);
    p[6] = rumble_scaled(0);
    for (i = 0; i < 4; i++) {
        uint8_t *b = p + 28 - 5 * i;
        if (!fb->led[i]) continue;
        p[11] |= 2 << i;
        if (fb->led[i] == 2) { b[0] = 0x03; b[1] = 0xeb; b[2] = b[3] = 0x7d; }                 /* fast blink */
        else if (fb->led[i] == 3) { b[0] = 0x27; b[1] = 0x10; b[2] = b[3] = 0x32; }            /* slow blink */
    }
    if (!l2cap_send(l2cap.channel[CH_CONTROL].remote, 0, 0, 50)) return 0;
    if (rumble_mode) { rumble_hold = 5; memcpy(last_rumble, fb->rumble, 2); }
    return 1;
}

uint8_t bt_wii_output(void) {                                            /* 0xb2e0 */
    uint8_t *p = acl_buf.payload, i;
    last_rumble[1] = fb->rumble[0] | fb->rumble[1];
    if (last_rumble[1] == last_rumble[0] && !fb->led_changed) return 1;
    p[0] = 0xa2;
    p[1] = 0x11;
    p[2] = 0;
    for (i = 0; i < 4; i++) if (fb->led[i]) p[2] |= 0x10 << i;
    if (last_rumble[1] > 120) p[2] |= 1;                                 /* the motor is on or off only */
    if (!l2cap_send(l2cap.channel[CH_INTERRUPT].remote, 0, 0, 3)) return 0;
    last_rumble[0] = last_rumble[1];
    return 1;
}

/* ---- input reports ---------------------------------------------------------------------------------- */

void wii_store_calibration(const uint8_t *b, uint8_t nunchuk) {          /* 0xb384 */
    uint8_t i, shift = 4;
    for (i = 0; i < 3; i++, shift -= 2) {
        int16_t zero = b[i] << 2 | (b[3] >> shift & 3);
        accel_cal[!!nunchuk][i].zero = zero;
        accel_cal[!!nunchuk][i].range = (b[4 + i] << 2 | (b[7] >> shift & 3)) - zero;
    }
    if (!nunchuk) accel_calibrated = 1;
}

static uint8_t *next_report(void) {
    if (!report_next) report_next = report_cur == pad_reports[0] ? pad_reports[1] : pad_reports[0];
    return report_next;
}

static void battery_set(uint8_t level, uint8_t charging) { battery.level = level; battery.charging = charging; battery.changed = 1; }

static uint8_t is_wii(void) { return pad_type_wireless == BT_WII || pad_type_wireless == BT_WIIU_PRO; }

/* Start-up steps, see l2cap_task */
enum {
    L_INIT = 0, L_RUN = 1, L_OPEN_CONTROL, L_OPEN_INTERRUPT, L_CONFIGURE, L_SDP, L_PS3_SET_EF, L_PS3_GET_EF, L_PS3_ENABLE,
    L_WII_STATUS = 9, L_WII_EXT_INIT1, L_WII_EXT_INIT2, L_WII_EXT_TYPE, L_WII_NUNCHUK_CAL, L_WII_CAL, L_WII_IR1, L_WII_IR2,
    L_WII_IR_SETUP = 17, L_WII_MODE = 22, L_PS4_ENABLE = 30, L_PS4_AUTH = 31, L_OFF = 255
};

/* d = whole ACL packet, HID data from d[8]: a1 = input report, then the report number */
static void wii_input(const uint8_t *d) {
    uint8_t v;
    switch (d[9]) {
    case 0x34:                                                           /* buttons and 19 bytes of extension */
        memcpy(next_report(), d + 10, 13);
        v = l2cap.packet[22] >> 4;
        if (v != battery.raw) { battery.raw = v; battery.level = (v & 7) * 2 + 2; battery.changed = 1; }
        break;
    case 0x37: memcpy(next_report(), d + 10, l2cap.wii_status == 2 ? 21 : 15); break;
    case 0x20:                                                           /* status: bit 1 = extension plugged in */
        v = d[12] & 2;
        if (v != l2cap.wii_status) {
            l2cap.wii_status = v;
            if (v) l2cap_state = L_WII_EXT_INIT1;
            else { l2cap_state = L_WII_CAL; wii_extension = 0; }
        }
        if (pad_type_wireless == BT_WII) {
            battery.raw = d[15];
            battery.level = d[15] < 141 ? d[15] / 14 : 10;
            battery.changed = 1;
        }
        break;
    case 0x21:                                                           /* memory read, d[14] = low address */
        if (d[14] == 0x16) { wii_store_calibration(d + 15, 0); l2cap_state = L_WII_IR1; }
        else if (d[14] == 0x20) { wii_store_calibration(d + 15, 1); l2cap_state = L_WII_CAL; }
        else if (d[14] == 0xfa) {                                        /* extension identifier */
            for (v = 15; v < 21 && d[v] == 0xff; v++);
            if (v == 21) { l2cap_state = L_WII_EXT_INIT1; break; }
            l2cap_state = pad_type_wireless == BT_WIIU_PRO ? L_WII_MODE : L_WII_CAL;
            if (d[17] != 0xa4 || d[18] != 0x20) break;
            if (!d[19]) { if (!d[20]) { wii_extension = 1; l2cap_state = L_WII_NUNCHUK_CAL; } }
            else if (d[19] == 1 && (d[20] == 1 || d[20] == 0x20)) wii_extension = 2;           /* Classic or Wii U Pro */
            pad_report_reset();
        }
        break;
    case 0x22:                                                           /* acknowledge of report d[12], d[13] = error */
        if (d[12] == 0x13) l2cap_state = d[13] ? L_WII_IR1 : L_WII_IR2;
        else if (d[12] == 0x1a) l2cap_state = d[13] ? L_WII_IR2 : L_WII_IR_SETUP;
    }
}

static void interrupt_packet(const uint8_t *d) {
    uint8_t v;
    if (pad_type_wireless == BT_DS4) {
        if (d[8] != 0xa1 || d[9] != 0x11) return;
        memcpy(next_report(), d + 12, 51);
        v = l2cap.packet[41];
        if (v != battery.raw) {
            uint8_t level = (v & 0x0f) * 10 / 9;
            battery.raw = v;
            if (level < 10) battery_set(level, (v & 0xf0) == 0x10); else battery_set(10, 0);
        }
    } else if (pad_type_wireless == BT_DS3) {
        if (d[8] != 0xa1 || d[9] != 1 || d[10]) return;
        memcpy(next_report(), d + 11, 47);
        v = l2cap.packet[39];
        if (v != battery.raw) {
            battery.raw = v;
            if (v < 6) battery_set(v * 2, 0); else battery_set(10, v == 0xee);
        }
    } else if (is_wii()) wii_input(d);
}

/* Result 1 = the output stage of l2cap_task must be skipped */
static uint8_t control_packet(uint8_t *d) {
    uint8_t r = d[8];
    if (pad_type_wireless == BT_DS4) {
        if (relay.state == 5) {                                          /* answer to an authentication request */
            if (r == 0xa3) {
                uint8_t n = relay.setup.wLength;
                memcpy(relay.data, l2cap.packet + 9, n);
                memset(relay.data + (int16_t)(n - 4), 0, 4);             /* the console must not see the Bluetooth CRC */
            }
            relay.state = 2;
        }
        return 0;
    }
    if (pad_type_wireless != BT_DS3) return 0;
    if (r & 0xf8) {
        if (r != 0xa3 || d[9] != 0xef || d[10] != 0xef) return 0;
        ps3_store_calibration(d + 26);
        l2cap_state = l2cap.step = L_PS3_ENABLE;
        return 1;
    }
    switch (l2cap.step) {                                                /* HIDP handshake: 0 = accepted, else repeat */
    case L_PS3_SET_EF: l2cap_state = l2cap.step = r ? L_PS3_SET_EF : L_PS3_GET_EF; return 0;
    case L_PS3_GET_EF: if (r) l2cap_state = L_PS3_GET_EF; return 1;
    case L_PS3_ENABLE:
        if (r) { l2cap_state = L_PS3_ENABLE; return 1; }
        feedback_resend(1);
        l2cap.step = L_RUN;
    }
    return 0;
}

static uint16_t word(const uint8_t *p) { return p[0] | p[1] << 8; }

static uint8_t signalling_packet(uint8_t *p) {                           /* 1 = skip the output stage */
    uint8_t id = p[1];
    switch (p[0]) {
    case SIG_CONNECT:                                                    /* the controller opens a channel */
        channel = channel_index(word(p + 4));
        l2cap.channel[channel].remote = word(p + 6);
        l2cap_signal(SIG_CONNECTED, id, l2cap.channel[channel].local, l2cap.channel[channel].remote, 0, 0, 4);
        break;
    case SIG_CONNECTED:
        if (p[8]) break;
        channel = channel_index(word(p + 6));
        l2cap.channel[channel].remote = word(p + 4);
        l2cap_signal(SIG_CONFIGURE, l2cap.signal_id, l2cap.channel[channel].remote, 0, F_CONFIG_MTU, 0, 4);
        break;
    case SIG_CONFIGURE:                                                  /* accept everything */
        channel = channel_index(word(p + 4));
        p[6] = p[7] = 0;
        l2cap_signal(SIG_CONFIGURED, id, l2cap.channel[channel].remote, 0, 0, p + 6, p[2] - 2);
        if (bt.incoming) l2cap_state = L_CONFIGURE;
        else if (pad_type_wireless == BT_DS4) {
            if (channel == CH_CONTROL) l2cap_state = L_OPEN_INTERRUPT;
            else if (channel == CH_INTERRUPT) l2cap_state = L_PS4_ENABLE;
        } else if (pad_type_wireless == BT_DS3) {
            if (channel == CH_SDP) l2cap_state = L_SDP;
        } else if (is_wii()) {
            if (channel == CH_CONTROL) l2cap_state = L_OPEN_INTERRUPT;
            else if (channel == CH_INTERRUPT) { l2cap.wii_status = 0xff; l2cap_state = L_WII_STATUS; }
        }
        break;
    case SIG_CONFIGURED:                                                 /* DualShock 3: both HID channels are up, open SDP */
        if (pad_type_wireless != BT_DS3 || !l2cap.channel[CH_CONTROL].remote || !l2cap.channel[CH_INTERRUPT].remote || l2cap.channel[CH_SDP].remote) break;
        bt.incoming = 0;
        l2cap_signal(SIG_CONNECT, l2cap.signal_id, 1, l2cap.channel[CH_SDP].local, 0, 0, 0);
        break;
    case SIG_DISCONNECT:
        channel = channel_index(word(p + 4));
        l2cap_signal(SIG_DISCONNECTED, id, l2cap.channel[channel].local, l2cap.channel[channel].remote, 0, 0, 0);
        l2cap.channel[channel].remote = 0;
        break;
    case SIG_DISCONNECTED:
        channel = channel_index(word(p + 6));
        l2cap.channel[channel].remote = 0;
        if (pad_type_wireless == BT_DS3 && channel == CH_SDP) { l2cap_state = l2cap.step = L_PS3_SET_EF; return 1; }
    }
    return 0;
}

/* 1 = the controller closed the SDP exchange with an error */
static uint8_t sdp_packet(const uint8_t *d) {
    if (d[8] == 7) {
        const uint8_t *tail = l2cap.packet + d[2];                       /* continuation state at the end */
        if (tail[2] || tail[3]) { bt.timeout = 255; sdp_query(tail[1], word(tail + 2)); }
        else {
            bt.timeout = 0;
            l2cap_signal(SIG_DISCONNECT, l2cap.signal_id, l2cap.channel[channel].remote, l2cap.channel[channel].local, 0, 0, 0);
        }
    }
    return d[8] == 1;
}

/* Joins USB transfers and L2CAP fragments. 1 = l2cap.packet is a complete L2CAP packet */
static uint8_t reassemble(const ptd *t) {
    uint8_t *buf = (uint8_t *)&acl_buf, *p = l2cap.packet = (uint8_t *)t->data;
    uint16_t total;
    int16_t room, n = t->actual;
    if (l2cap.missing <= 0) {
        total = word(p + 2) + 4;
        if ((word(p) ^ bt.handle) & 0x0fff) return 0;
        if (n < total && (p[1] & 0xf0) == 0x20) {
            memcpy(buf, p, n < 88 ? n : 88);
            l2cap.missing = total - n;
            return 0;
        }
    } else {
        if ((acl_buf.handle ^ bt.handle) & 0x0fff || (buf[1] & 0xf0) != 0x20) { l2cap.missing = 0; return 0; }
        room = 88 - (int16_t)(acl_buf.acl_length + 4 - l2cap.missing);
        if (room > 0) memcpy(buf + 88 - room, p, n < room ? n : room);
        l2cap.missing -= t->actual;
        if (l2cap.missing > 0) return 0;
        p = l2cap.packet = buf;
    }
    if ((p[1] & 0xf0) == 0x10) {                                         /* continuation of the packet in acl_buf */
        room = 84 - acl_buf.acl_length;
        n = word(p + 2);
        if (room > 0) memcpy(buf + 88 - room, p + 4, n < room ? n : room);
        acl_buf.acl_length += word(p + 2);
        if (acl_buf.acl_length < (uint16_t)(acl_buf.length + 4)) return 0;
        l2cap.packet = buf;
        return 1;
    }
    if ((p[1] & 0xf0) != 0x20) return 0;
    if (word(p + 2) >= (uint16_t)(word(p + 4) + 4)) return 1;
    if (p != buf) { n = word(p + 2) + 4; memcpy(buf, p, n < 89 ? n : 88); }
    return 0;
}

static void read_acl(void) { usb_host_queue(2, 0, 0, ep[2].max_packet); }

#if FIRMWARE_VERSION >= 150
#define BT_PS4_OUTPUT dualsense_bt_output
uint8_t dualsense_bt_output(void);                                       /* dualsense.c */
void dualsense_bt_input(void);
void dualsense_bt_event(ptd *t);
#else
#define BT_PS4_OUTPUT bt_ps4_output
#endif

/* 1 = disconnect */
static uint8_t receive(void) {
    const ptd *t = ep[2].reply;
    uint8_t *d, result = 0, skip = 0, sent = 1;
    if (t->actual) {
        if (!reassemble(t)) return 0;
        if (relay.state == 4) {
            if (!(options & 8)) l2cap_state = L_PS4_AUTH;
            else if (++relay_divider == 3) { l2cap_state = L_PS4_AUTH; relay_divider = 0; }
        }
        d = l2cap.packet;
        switch (word(d + 6)) {
        case 1: skip = signalling_packet(d + 8); break;
        case 0x50: if (pad_type_wireless == BT_DS3) result = sdp_packet(d); break;
        case 0x60: skip = control_packet(d); break;
        case 0x61:
#if FIRMWARE_VERSION >= 150
            dualsense_bt_input();
#endif
            interrupt_packet(d);
        }
    }
    if (skip || l2cap.step != L_RUN) return result;
    if (fb->turn_off) { fb->turn_off = 0; l2cap_state = L_OFF; return 1; }
    if (fb->rumble_changed || fb->led_changed) {
        if (pad_type_wireless == BT_DS4) sent = BT_PS4_OUTPUT();
        else if (pad_type_wireless == BT_DS3) sent = bt_ps3_output();
        else if (is_wii()) sent = bt_wii_output();
        if (sent) fb->led_changed = fb->rumble_changed = 0;
    }
    return result;
}

static uint8_t to_control(uint16_t flash, uint8_t len) { return l2cap_send(l2cap.channel[CH_CONTROL].remote, flash, 0, len); }
static uint8_t to_interrupt(uint16_t flash, uint8_t len) { return l2cap_send(l2cap.channel[CH_INTERRUPT].remote, flash, 0, len); }

/* Fixed messages of the Wii start-up, states 9..21. The register writes advance to the next state by themselves,
 * after the others the controller's answer decides. */
typedef struct { uint16_t flash; uint8_t len, advance; } message;
static const message wii_messages[] PROGMEM = {
    { 0x0e7e, 3, 0 },                       /* 9: request status */
    { 0x0e76, 23, 1 }, { 0x0e6e, 23, 1 },   /* 10, 11: write a400f0 = 55, a400fb = 00 */
    { F_WII_READ_EXTENSION, 8, 0 },         /* 12 */
    { 0x0e5e, 8, 0 }, { F_WII_READ_NUNCHUK, 8, 0 },                      /* 13, 14: calibration */
    { 0x0e53, 3, 0 }, { 0x0e50, 3, 0 },     /* 15, 16: infrared camera on */
    { 0x0e48, 23, 1 }, { 0x0e38, 23, 1 }, { 0x0e2f, 23, 1 }, { 0x0e27, 23, 1 }, { F_WII_INIT, 23, 1 }
};

uint8_t l2cap_task(uint8_t restart) {                                    /* 0xb4b6 */
    uint8_t *p = acl_buf.payload, sent = 0, result = 0;
    message m;
    if (restart) l2cap_state = L_INIT;
    switch (l2cap_state) {
    case L_INIT:
        bt_load_rumble_mode();
        last_rumble[0] = !fb->rumble[0];
        memset(&l2cap, 0, sizeof l2cap);
        channel = CH_SDP;
        l2cap.channel[CH_SDP].local = 0x50;
        l2cap.channel[CH_CONTROL].local = 0x60;
        l2cap.channel[CH_INTERRUPT].local = 0x61;
        l2cap.signal_id = 1;
        l2cap_state = bt.incoming ? L_RUN : L_OPEN_CONTROL;
        return 0;
    case L_OPEN_CONTROL: sent = l2cap_signal(SIG_CONNECT, l2cap.signal_id, 0x11, l2cap.channel[CH_CONTROL].local, 0, 0, 0); break;
    case L_OPEN_INTERRUPT: sent = l2cap_signal(SIG_CONNECT, l2cap.signal_id, 0x13, l2cap.channel[CH_INTERRUPT].local, 0, 0, 0); break;
    case L_CONFIGURE: sent = l2cap_signal(SIG_CONFIGURE, l2cap.signal_id, l2cap.channel[channel].remote, 0, 0, 0, 0); break;
    case L_SDP: if ((sent = sdp_query(0, 0))) bt.timeout = 255; break;
    case L_PS3_SET_EF:
        memcpy_P(p, (const void *)F_PS3_SET_EF, 8);
        memset(p + 8, 0, 42);
        p[8] = 0xa0;                                                     /* selects the calibration block */
        sent = to_control(0, 50);
        break;
    case L_PS3_GET_EF: sent = to_control(F_PS3_GET_EF, 4); break;
    case L_PS3_ENABLE: sent = to_control(F_PS3_ENABLE, 6); break;
    case 9: case 10: case 11: case 12: case 13: case 14: case 15: case 16: case 17: case 18: case 19: case 20: case 21:
        memcpy_PF(&m, pgm_get_far_address(wii_messages) + (l2cap_state - 9) * sizeof m, sizeof m);
        sent = to_interrupt(m.flash, m.len);
        if (sent && m.advance) { l2cap_state++; return 0; }
        break;
    case L_WII_MODE:                                                     /* continuous reports 0x34 or 0x37 */
        p[0] = 0xa2;
        p[1] = 0x12;
        p[2] = 4;
        p[3] = pad_type_wireless == BT_WIIU_PRO ? 0x34 : 0x37;
        if ((sent = to_interrupt(0, 4))) { feedback_resend(1); l2cap.step = L_RUN; }
        break;
    case L_PS4_ENABLE:                                                   /* reading feature 6 switches to full reports */
        p[0] = 0x4b;
        p[1] = 6;
        p[2] = 0x35;
        p[3] = 0;
        if (!(sent = to_control(0, 4))) break;
        feedback_resend(1);
        auth_relay_pump(1);
        if (get_console_type() == 3) console_connect();
        l2cap.step = L_RUN;
        break;
    case L_PS4_AUTH:
        sent = l2cap_send(l2cap.channel[CH_CONTROL].remote, 0, relay.data, relay.setup.bmRequestType & 0x80 ? 4 : (uint8_t)relay.setup.wLength + 1);
        if (sent) relay.state = 5;
        break;
    case L_RUN:
        if (ep[3].state == EP_DONE) ep[3].state = EP_IDLE;
        if (ep[2].state == EP_DONE) { result = receive(); ep[2].state = EP_IDLE; }
        if (l2cap_state != L_RUN) return result;
        read_acl();
        if (options & 8 && pad_type_wireless == BT_DS4 && l2cap.step == L_RUN && relay.state < 4) {
            do {                                                         /* fill the frame with reads */
                ep[2].toggle ^= 4;
                ep[2].state = EP_IDLE;
                ep[2].wait = 0;
            } while (usb_host_queue(2, 0, 0, ep[2].max_packet));
            ep[2].state = EP_QUEUED;
            ep[2].wait = ep[2].interval;
        }
        return result;
    }
    if (sent) l2cap_state = L_RUN;
    return 0;
}

/* ---- HCI -------------------------------------------------------------------------------------------- */

enum {
    H_INIT = 0, H_RUN, H_RESET, H_READ_ADDRESS, H_CLASS, H_SCAN_ENABLE, H_INQUIRY, H_CONNECT, H_ACCEPT, H_GET_NAME,
    H_AUTHENTICATE, H_NO_LINK_KEY, H_PIN, H_DISCONNECT, H_WAIT_INQUIRY = 99
};

/* Command from flash, or from acl_buf.payload when flash == 0 */
static uint8_t hci_command(uint16_t flash, uint8_t len) {
    uint8_t *s = (uint8_t *)&acl_buf;
    int8_t r;
    memset(s, 0, 8);
    s[0] = 0x20;
    s[6] = len;
    r = usb_host_control(0, s, flash, flash ? 0 : acl_buf.payload, len);
    if (r) hci_state = r < 0 ? H_INIT : H_RUN;
    return r > 0;
}

static uint8_t *link_command(uint8_t code, uint8_t len) {                /* opcode group 1; returns the parameters */
    uint8_t *p = acl_buf.payload;
    memset(p, 0, len + 3);
    p[0] = code;
    p[1] = 4;
    p[2] = len;
    return p + 3;
}

static uint8_t peer_command(uint8_t code, uint8_t len) { memcpy(link_command(code, len), bt.peer, 6); return hci_command(0, len + 3); }

static void handle_command(uint8_t code, uint8_t len) {
    uint16_t h = bt.handle & 0xdfff;
    uint8_t *p = link_command(code, len);
    memcpy(p, &h, 2);
    if (len == 3) p[2] = 0x13;                                           /* reason: remote user ended the connection */
    hci_command(0, len + 3);
}

static void pin_reply(void) {
    uint8_t *p = link_command(0x0d, 23), i;
    memcpy(p, bt.peer, 6);
    if (pad_type_wireless == BT_DS4) { p[6] = 4; memset(p + 7, '0', 4); }
    else if (pad_type_wireless == BT_WII) { p[6] = 6; memcpy(p + 7, bt.peer, 6); }
    else if (pad_type_wireless == BT_WIIU_PRO) {                         /* our own address, reversed */
        p[6] = 6;
        load_host_address(p + 19);
        for (i = 0; i < 6; i++) p[7 + i] = p[24 - i];
    }
    hci_command(0, 26);
}

static uint8_t free_to_connect(void) { return !bt.connected && !bt.incoming; }
static uint8_t name_is(const uint8_t *n, char a, char b, char c, char d, char e, char f, char g) {
    return n[0] == a && n[1] == b && n[2] == c && n[3] == d && n[4] == e && n[5] == f && n[6] == g;
}

static void hci_event(const uint8_t *e, uint8_t actual) {
    const uint8_t *n = e + 9;
    uint8_t i;
    switch (e[0]) {
    case 0x01:                                                           /* inquiry complete */
        if (e[2]) { hci_state = H_INIT; break; }
        if (!free_to_connect()) break;
        for (i = 0; i < 6 && !bt.peer[i]; i++);
        if (i == 6) { host_delay = 40; hci_state = H_WAIT_INQUIRY; }
        else hci_state = H_CONNECT;
        break;
    case 0x02:                                                           /* found: class of device 2504, 2508 or 0508 */
        if (free_to_connect() && !e[11] && ((e[12] == 4 && e[13] == 0x25) || (e[12] == 8 && (e[13] == 5 || e[13] == 0x25))))
            memcpy(bt.peer, e + 3, 6);
        break;
    case 0x03:                                                           /* connection complete */
        if (memcmp(e + 5, bt.peer, 6)) break;
        if (bt.connected || e[2]) { hci_state = H_INIT; break; }
        bt.connected = 1;
        bt.handle = word(e + 3) | 0x2000;
        l2cap_task(1);
        hci_state = H_GET_NAME;
        break;
    case 0x04:                                                           /* connection request */
        if (!free_to_connect()) break;
        bt.incoming = 1;
        memcpy(bt.peer, e + 2, 6);
        hci_state = H_ACCEPT;
        break;
    case 0x05: hci_state = H_INIT; break;                                /* disconnected */
    case 0x06:                                                           /* authentication complete */
        if (e[2]) { hci_state = H_INIT; break; }
        if (pad_type_wireless == BT_DS4) { bt.incoming = 0; l2cap_task(1); }
        bt.ready = 1;
        break;
    case 0x07:                                                           /* remote name, start of a 257-byte event */
        if (name_is(n, 'P', 'L', 'A', 'Y', 'S', 'T', 'A') || name_is(n, 'N', 'a', 'v', 'i', 'g', 'a', 't')) {
            pad_type_wireless = BT_DS3;
            pad_report_reset();
            bt.name_left = 1 - actual;
            bt.ready = 1;
        } else if (name_is(n, 'N', 'i', 'n', 't', 'e', 'n', 'd') || name_is(n, 'W', 'i', 'r', 'e', 'l', 'e', 's')) bt.name_left = 1 - actual;
        else hci_state = H_INIT;
        break;
    case 0x0e:                                                           /* command complete */
        switch (word(e + 3)) {
        case 0x0c03: bt.timeout = 0; hci_state = H_READ_ADDRESS; break;
        case 0x1009:
            for (i = 0; i < 6; i++) ((uint8_t *)&acl_buf)[i] = e[11 - i];
            update_host_address((uint8_t *)&acl_buf);
            hci_state = H_CLASS;
            break;
        case 0x0c24: hci_state = H_SCAN_ENABLE; break;
        case 0x0c1a: if (load_discovery()) hci_state = H_INQUIRY;
        }
        break;
    case 0x0f: if (e[2]) hci_state = H_INIT; break;                      /* command status */
    case 0x16: hci_state = H_PIN; break;
    case 0x17: hci_state = H_NO_LINK_KEY; break;
    }
}

/* "Wireless Controller" or "Nintendo RVL-CNT-01[-TR|-UC]": e = second 16-byte piece of the event */
static void name_continued(const uint8_t *e, uint8_t actual) {
    bt.name_left = bt.name_left < actual ? 0 : bt.name_left - actual;
    if (!pad_type_wireless) {
        if (e[0] == 's' && e[1] == ' ' && e[2] == 'C') { pad_type_wireless = BT_DS4; hci_state = H_AUTHENTICATE; }
        else if (e[12] == '-' && e[13] == 'T' && e[14] == 'R') { pad_type_wireless = BT_WII; hci_state = H_AUTHENTICATE; }
        else if (e[12] == '-' && e[13] == 'U' && e[14] == 'C') { pad_type_wireless = BT_WIIU_PRO; hci_state = H_AUTHENTICATE; }
        else { pad_type_wireless = BT_WII; bt.ready = 1; }
        pad_report_reset();
    }
    if (!bt.name_left) bt.timeout = 0;
}

void pad_task_bluetooth(uint8_t restart) {                               /* 0xc532 */
    if (restart) { bt.timeout = 0; hci_state = H_INIT; }
    if (bt.timeout && !--bt.timeout) hci_state = H_INIT;
    switch (hci_state) {
    case H_INIT:
        memset(&bt, 0, sizeof bt);
        battery.raw = 0;
        battery_set(10, 0);
        pad_type_wireless = BT_NONE;
        wii_extension = 0;
        hci_state = H_RESET; /* fall through */
    case H_RESET: if (hci_command(F_HCI_RESET, 3)) bt.timeout = 255; break;
    case H_READ_ADDRESS: hci_command(F_HCI_READ_ADDRESS, 3); break;
    case H_CLASS: hci_command(F_HCI_CLASS, 6); break;
    case H_SCAN_ENABLE: hci_command(F_HCI_SCAN_ENABLE, 4); break;
    case H_INQUIRY: hci_command(F_HCI_INQUIRY, 8); break;
    case H_CONNECT:
        memcpy_P(acl_buf.payload, (const void *)F_HCI_CONNECT, 16);
        memcpy(acl_buf.payload + 3, bt.peer, 6);
        hci_command(0, 16);
        break;
    case H_ACCEPT: peer_command(0x09, 7); break;
    case H_GET_NAME: if (peer_command(0x19, 10)) bt.timeout = 255; break;
    case H_AUTHENTICATE: handle_command(0x11, 2); break;
    case H_NO_LINK_KEY: peer_command(0x0c, 6); break;
    case H_PIN: pin_reply(); break;
    case H_DISCONNECT: handle_command(0x06, 3); break;
    case H_WAIT_INQUIRY: if (!host_delay) hci_state = H_INQUIRY; /* fall through */
    case H_RUN:
        if (ep[1].state == EP_DONE) {
            const ptd *t = ep[1].reply;
#if FIRMWARE_VERSION >= 150
            dualsense_bt_event(ep[1].reply);
#endif
            if (t->actual) {
                if (bt.name_left) name_continued(t->data, t->actual);
                else hci_event(t->data, t->actual);
            }
            ep[1].state = EP_IDLE;
        }
        if (bt.ready && l2cap_task(0)) hci_state = H_DISCONNECT;
        else if (hci_state == H_RUN) usb_host_queue(1, 0, 0, ep[1].max_packet);
    }
}
