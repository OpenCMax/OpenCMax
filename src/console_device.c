/* Reconstruction of the console side of CronusMAX PLUS v1.24: the ISP1161A1 device controller as seen by the console
 * (enumeration, console detection, authentication hand-over, LED/rumble packets), 0x1b10, 0x2a84-0x3254, 0x43fa-0x54a4,
 * 0x97e0-0x99f0, and the GPC slot loader 0xd15e.
 * Checked by tests/verify_console_device.mjs against the original machine code. */
#include "version.h"
#include <stdint.h>
#include <string.h>
#include <avr/io.h>
#include <avr/pgmspace.h>

enum { CONSOLE_PS3 = 1, CONSOLE_X360, CONSOLE_PS4, CONSOLE_XB1 };
enum { PAD_X360 = 3, PAD_PS4 = 7, PAD_XB1 = 8, PAD_BT_DS4 = 5 };

enum link_state {
    LINK_IDLE, LINK_X360_AUTH, LINK_ACTIVE_STATUS /* only sends ready reports */, LINK_GREETING, LINK_RUN,
    LINK_PS4_AUTH_SENT, LINK_NO_AUTH, LINK_PS4_NO_PAD
};

typedef struct { uint8_t bmRequestType, bRequest; uint16_t wValue, wIndex, wLength; } usb_setup;
typedef struct { uint8_t raw, level, charging, changed; } pad_battery;

typedef struct {               /* @0x01e2 */
    uint8_t turn_off, led_console[4], led_override, led[4], led_changed;
    uint8_t rumble_blocked, rumble[4], rumble_changed, rumble_scale;
} feedback;

extern feedback feedback_state;
extern uint8_t active_slot;
extern uint8_t console_type;          /* @0x0158 */
extern uint8_t detected_type;         /* @0x0157, 0 = detect automatically, 0x80 = forced */
extern uint8_t link_state;            /* @0x0159 */
extern uint8_t remote_wakeup;         /* @0x015a */
extern uint8_t report[64];            /* @0x015b */
extern uint8_t report_len, report_ready;
extern uint8_t out[64];               /* @0x019d, last packet from the console */
extern uint8_t out_len;               /* @0x01dd */
extern uint8_t ps4_auth_countdown;    /* @0x01de */
extern uint8_t ps3_short_config;      /* @0x01df */
extern void (*out_parser)(void);      /* @0x01e0 */
extern usb_setup setup;               /* @0x0115 */
extern uint8_t ps3_ef_selector;       /* @0x0114 */
extern struct { uint16_t left; const uint8_t *ram; uint16_t flash; } ep0;    /* @0x010e */
extern uint8_t greeting_step;         /* @0x010d */
extern uint8_t suspend_count;         /* @0x0106 */
extern pad_battery *shown_battery;          /* @0x011e */
extern uint8_t led_mode;              /* @0x0151 */
extern uint8_t options;          /* @0x0152 */
extern uint8_t xb1_sequence;          /* @0x1da1 */
extern uint8_t x360_rounds, x360_round_step;                                 /* @0x1d00 */
extern uint8_t hub_present;           /* @0x1d38 */
extern uint8_t host_state;            /* @0x012e */
extern struct { usb_setup setup; uint8_t data[64]; } hub_request;            /* @0x1d40 */
extern uint8_t hub_reply_valid;       /* @0x1d92, 0x55 = data available */
extern struct { uint8_t state; usb_setup setup; uint8_t data[65]; } relay;   /* @0x054c, 1 idle, 2 answer ready, 4 request */
extern uint8_t relay_retry;           /* @0x021d */
extern uint8_t pad_type_usb, pad_type_wireless;
extern uint16_t pad_vid;

uint8_t load_ps4_reconnect(void);                                       /* 0x108de, EEPROM 0x78 */
uint32_t crc32(const void *p, uint16_t len);                            /* 0x10cf0 */
void usb_host_task(uint8_t restart);                                    /* 0x7c1a */
uint8_t usb_host_queue(uint8_t ep, uint16_t flash, const void *p, uint8_t len);   /* 0x77b4 */
uint16_t slot_size(uint8_t index);                                      /* 0x105b6 */
void gpc_unload(void);                                                  /* 0xd130 */
void show(uint8_t c);                                         /* 0xee38 */

void isp_write_cmd(uint16_t cmd);
uint16_t isp_read_data16(uint16_t cmd);
uint32_t isp_read_data32(uint16_t cmd);
void isp_write_cmd_data16(uint16_t cmd, uint16_t v);
void isp_write_cmd_data32(uint16_t cmd, uint16_t hi, uint16_t lo);
uint8_t isp_ep_read(uint8_t n, uint8_t *dst);
void isp_ep_write(uint8_t n, const uint8_t *src, uint16_t len);

/* ISP1161A1 device controller commands (0x08 in the high byte selects the device side). */
enum {
    DC_ENDPOINT_CONFIG = 0x820, DC_STALL = 0x840, DC_STATUS = 0x850, DC_CLEAR = 0x870, DC_CHECK = 0x8d0,
    DC_ADDRESS = 0x8b6, DC_MODE = 0x8b8, DC_HW_CONFIG_W = 0x8ba, DC_HW_CONFIG_R = 0x8bb, DC_INT = 0x8c0,
    DC_INT_ENABLE = 0x8c2, DC_ACK_SETUP = 0x8f4
};

/* Interrupt register bits used here. */
enum { INT_RESET = 1, INT_SOF = 0x10, INT_SUSPEND = 0x20, INT_EP0_OUT = 0x100, INT_EP0_IN = 0x200, INT_EP1 = 0x400, INT_EP2 = 0x800 };

/* Constant tables stay in the image; these are their flash addresses. */
enum {
    F_XB1_OS_ID = 0x064a /* X360 answer 0x90 */, F_XB1_OS_FEATURE = 0x065a, F_PS3_EF = 0x0682, F_PS3_EF_A0 = 0x06b3,
    F_PS3_F8 = 0x06e4, F_PS3_F7 = 0x06e9, F_PS3_F5 = 0x0729, F_PS3_F2 = 0x0759, F_PS3_OUT = 0x0789, F_PS3_01 = 0x07b9,
    F_PS3_HID = 0x07f9, F_PS4_F3 = 0x088d, F_PS4_03 = 0x0895, F_PS4_HID = 0x08c5, F_XB1_STR_EE = 0x0969,
    F_X360_STR4 = 0x097b, F_X360_STR3 = 0x0a2d, F_XB1_STR3 = 0x0a3d, F_X360_STR2 = 0x0a57, F_XB1_STR2 = 0x0a6d,
    F_PS3_STR2 = 0x0a83, F_PS4_STR2 = 0x0ab9, F_X360_STR1 = 0x0adb, F_PS3_STR1 = 0x0b09, F_PS4_STR1 = 0x0b13,
    F_STR0 = 0x0b4b, F_X360_CONFIG_ALT = 0x0b4f, F_X360_CONFIG = 0x0be8, F_XB1_CONFIG_ALT = 0x0c81,
    F_XB1_CONFIG = 0x0ce1, F_PS3_CONFIG = 0x0d41, F_PS4_CONFIG_ALT = 0x0d6a, F_PS4_CONFIG = 0x0d93,
    F_X360_DEVICE = 0x0dbc, F_XB1_DEVICE = 0x0dce, F_PS3_DEVICE = 0x0de0, F_PS4_DEVICE = 0x0df2,
    F_BT_GET_FEATURE = 0x0fea, F_BT_SET_FEATURE = 0x0ff3     /* masked with 0xa9 */
};

/* Our own small tables are read with far pointers, so the module may be linked anywhere in flash. */
#define FAR(x) pgm_get_far_address(x)

#define CONTROL_IN 1
#define REPORT_IN 2

/* ---- board LEDs ------------------------------------------------------------------------------------- */

#if FIRMWARE_VERSION < 150
static
#endif
void board_leds(uint8_t a, uint8_t b, uint8_t c) {                /* 0x1b10, PE3..PE5 */
    PORTE &= 0xc7;
    if (a) PORTE |= 1 << 3;
    if (b) PORTE |= 1 << 4;
    if (c) PORTE |= 1 << 5;
}

#if FIRMWARE_VERSION >= 150
void white_board_leds(uint8_t red, uint8_t green, uint8_t blue);
#endif
/* led_mode: bit 7 = what the pad shows, bit 6 = what the console asked for, otherwise three fixed bits. */
void leds_to_porte(feedback *f) {                                        /* 0x1b24 */
    const uint8_t *l;
    if (led_mode & 0x80) l = f->led;
    else if (led_mode & 0x40) l = f->led_console;
    else { board_leds(led_mode & 4, led_mode & 2, led_mode & 1); return; }
#if FIRMWARE_VERSION >= 150
    white_board_leds(l[1] || l[3], l[2], l[0] || l[3]);                  /* fixes.c */
#else
    board_leds(l[1] || l[3], l[2], l[0] || l[3]);
#endif
}

/* ---- packets from the console ----------------------------------------------------------------------- */

static void follow_console_leds(uint8_t n) {
    if (feedback_state.led_override) return;
    memcpy(feedback_state.led, feedback_state.led_console, n);
    feedback_state.led_changed = 1;
}

static void set_rumble(uint8_t heavy, uint8_t light) {
    if (feedback_state.rumble_blocked) return;
    feedback_state.rumble[0] = heavy;
    feedback_state.rumble[1] = light;
    feedback_state.rumble_changed = 1;
}

void parse_ps4(void) {                                                   /* 0x2a84 */
    if (out_len == 0x20 && out[0] == 5 && !feedback_state.rumble_blocked) {
        set_rumble(out[5], out[4]);
        if (pad_type_usb == PAD_PS4 || pad_type_wireless == PAD_BT_DS4) {        /* light bar colour */
            feedback_state.led_console[1] = out[6];
            feedback_state.led_console[2] = out[7];
            feedback_state.led_console[0] = out[8];
            follow_console_leds(3);
        }
    }
    leds_to_porte(&feedback_state);
}

/* off / solid / fast blink / slow blink, from the "time off" byte of the LED block */
static uint8_t ps3_led(uint8_t bit, uint8_t off_time) {
    if (!(out[9] & bit)) return 0;
    return !off_time ? 1 : off_time < 0x27 ? 2 : 3;
}

void parse_ps3(void) {                                                   /* 0x2b0a */
    if (out_len == 0x31) { set_rumble(out[5], out[3]); return; }         /* packet with report id */
    feedback_state.led_console[0] = ps3_led(0x02, out[26]);
    feedback_state.led_console[1] = ps3_led(0x04, out[21]);
    feedback_state.led_console[2] = ps3_led(0x08, out[16]);
    feedback_state.led_console[3] = ps3_led(0x10, out[11]);
    follow_console_leds(4);
    leds_to_porte(&feedback_state);
    if (out_len == 0x1e) set_rumble(out[4], out[2]);
}

void parse_x360(void) {                                                  /* 0x2c0c */
    uint8_t *l = feedback_state.led_console, i, cmd = out[2], v;
    if (out_len == 8) {
        if (!out[0]) set_rumble(out[3], out[4]);
        return;
    }
    if (out_len != 3 || out[0] != 1) return;
    if (cmd == 0 || (cmd >= 2 && cmd <= 9)) {
        memset(l, 0, 4);
        if (cmd) l[(cmd - 2) & 3] = 1;
    } else if (cmd < 16) {               /* change the mode of the LED that is lit, or of the first one */
        v = cmd == 1 || cmd == 11 || cmd == 14 ? 2 : 3;
        for (i = 0; i < 4 && !l[i]; i++);
        l[i & 3] = v;
    }
    follow_console_leds(4);
    leds_to_porte(&feedback_state);
}

static void relay_submit_xb1(const uint8_t *p, uint8_t len) {            /* 0xa3f2 */
    if (pad_type_usb != PAD_XB1) return;
    relay_retry = 0;
    if (usb_host_queue(2, 0, p, len)) return;
    relay.setup.bmRequestType = len;
    memcpy(relay.data, p, len);
    relay.state = 1;
}

/* GIP: byte 0 command, 1 flags, 2 sequence, 3 length */
void parse_xb1(void) {                                                   /* 0x2d8c */
    uint8_t len = out_len;
    if (len == 13 && out[0] == 9) {
        if (feedback_state.rumble_blocked) return;
        feedback_state.rumble[2] = out[7];
        feedback_state.rumble[3] = out[6];
        set_rumble(out[8], out[9]);
        return;
    }
    if (len > 64) len = 64;
    if (out[0] == 5 && out[1] == 0x20 && out[3] == 9 && out[4] == 6) {
        memset(out + 5, 0, 6);
        out[11] = 0x55;
        out[12] = 0x53;
    }
    relay_submit_xb1(out, len);
    if (out[0] == 6) {
        if (out[1] == 0x20 && out[3] == 2 && out[4] == 1 && !out[5]) link_state = LINK_RUN;   /* authenticated */
    } else if (out[0] == 5 && out[1] == 0x20 && out[3] == 1 && out[4] == 4) feedback_state.turn_off = 1;
}

/* ---- authentication mailbox shared with the USB host side ------------------------------------------- */

/* data == NULL: the console reads, otherwise it writes. The host side sends the request to the genuine controller.
 * Returns 0 if the previous request is still being processed. */
uint8_t relay_submit(const usb_setup *s, const uint8_t *data) {             /* 0x983e */
    uint8_t len;
    if (relay.state != 1) return 0;
    relay.setup = *s;
    if (relay.setup.wLength > 64) relay.setup.wLength = 64;
    len = relay.setup.wLength;
    if (pad_type_wireless == PAD_BT_DS4) {
        if (!data) {
            relay.data[0] = pgm_read_byte(F_BT_GET_FEATURE) ^ 0xa9;
            relay.data[1] = relay.setup.wValue;
            memcpy(relay.data + 2, &relay.setup.wLength, 2);
        } else {                         /* over Bluetooth the CRC covers the HIDP header as well */
            uint32_t crc;
            relay.data[0] = pgm_read_byte(F_BT_SET_FEATURE) ^ 0xa9;
            memcpy(relay.data + 1, data, len);
            crc = crc32(relay.data, len - 3);
            memcpy(relay.data + (int16_t)(len - 3), &crc, 4);
        }
    } else if (data) memcpy(relay.data, data, len);
    relay.state = 4;
    return 1;
}

/* 0 = nothing, 1 = data for the console, 2 = the request was a write and is done */
uint8_t relay_poll(void) {                                               /* 0x991a */
    if (relay.state != 2) return 0;
    relay.state = 1;
    return relay.setup.bmRequestType & 0x80 ? 1 : 2;
}

static uint8_t is_ps4_pad(void) { return pad_type_usb == PAD_PS4 || pad_type_wireless == PAD_BT_DS4; }

uint8_t ps4_relay_submit(const uint8_t *data) {                          /* 0x996c */
    if (!is_ps4_pad()) return 0;
    if (pad_vid == 0x146b) *(uint8_t *)&setup.wIndex = 3;                /* interface number of Nacon pads */
    return relay_submit(&setup, data);
}

static void x360_auth_restart(void) {                                    /* 0x9806 */
    if (pad_type_usb == PAD_X360 || pad_type_usb == PAD_XB1) usb_host_task(1);
}

/* ---- control endpoint ------------------------------------------------------------------------------- */

/* Sends a control answer in 64-byte packets: fresh = 1 starts it, 0 continues after the previous packet. */
void ep0_send(uint8_t fresh, uint16_t flash, const uint8_t *ram, uint16_t len) {   /* 0x4426 */
    if (fresh) { ep0.flash = flash; ep0.ram = ram; ep0.left = len; }
    if (!ep0.left) return;
    report_len = ep0.left > 64 ? 64 : ep0.left;
    if (ep0.flash) {
        memcpy_P(report, (const void *)ep0.flash, report_len);
        isp_ep_write(CONTROL_IN, report, report_len);
        ep0.flash += report_len;
    } else if (ep0.ram) {
        isp_ep_write(CONTROL_IN, ep0.ram, report_len);
        ep0.ram += report_len;
    }
    ep0.left -= report_len;
}

static void ack(void) { isp_ep_write(CONTROL_IN, 0, 0); }
static void stall(void) { isp_write_cmd(DC_STALL); isp_write_cmd(DC_STALL + 1); }
static void answer(uint16_t flash, uint16_t size) { ep0_send(1, flash, 0, setup.wLength < size ? setup.wLength : size); }

static void x360_greeting(uint8_t restart) {                             /* 0x4534 */
    static const uint8_t steps[4][3] PROGMEM = { { 1, 3, 0 }, { 2, 3, 0 }, { 3, 3, 3 }, { 8, 3, 0 } };
    if (restart) { greeting_step = 0; return; }
    if (greeting_step < 4) {
        memcpy_PF(report, FAR(steps) + 3 * greeting_step, 3);
        if (greeting_step == 3) link_state = LINK_RUN;
        else greeting_step++;
    }
    isp_ep_write(REPORT_IN, report, 3);
}

static void ps4_neutral_report(void) {                                   /* 0x44f2 */
    memset(report, 0, 64);
    report[0] = 1;
    memset(report + 1, 0x7f, 4);
    report[5] = 8;
    report[7] = 1;
    isp_ep_write(REPORT_IN, report, 64);
    link_state = LINK_RUN;
}

static uint8_t send_ready_report(uint8_t status) {                       /* 0x43fa */
    if (!report_ready || (status & 0x20)) return 0;                      /* endpoint buffer still full */
    isp_ep_write(REPORT_IN, report, report_len);
    report_ready = 0;
    return 1;
}

static void endpoint_config(uint_farptr_t cfg) {
    uint8_t i;
    for (i = 0; i < 6; i++) isp_write_cmd_data16(DC_ENDPOINT_CONFIG + 2 + i, pgm_read_byte_far(cfg + i));
}

static void console_disconnect(void) {                                   /* 0x2e72 */
    int8_t last = console_type == CONSOLE_X360 ? 5 : console_type == CONSOLE_XB1 ? 7 : console_type == CONSOLE_PS3 || console_type == CONSOLE_PS4 ? 3 : 1;
    isp_write_cmd_data16(DC_MODE, 0);                                    /* pull-up off */
    if (last == 7) isp_write_cmd(DC_CLEAR + 7);
    if (last >= 5) isp_write_cmd(DC_CLEAR + 5);
    if (last >= 3) isp_write_cmd(DC_CLEAR + 3);
    isp_write_cmd(DC_CLEAR);
    isp_write_cmd_data16(DC_ADDRESS, 0);
    isp_read_data32(DC_INT);
    if (last == 5) last = 7;
    for (; last >= 0; last--) isp_read_data16(DC_STATUS + last);
}

/* Drops off the console's bus and reconnects as the controller that belongs to console_type. */
void console_connect(void) {                                             /* 0x2f24 */
    static const uint8_t cfg_ps[6] PROGMEM = { 0xc3, 0x83, 0, 0, 0, 0 }, cfg_xb1[6] PROGMEM = { 0xc3, 0x83, 0xd8, 0x98, 0xc3, 0x83 },
                         cfg_x360[6] PROGMEM = { 0xc2, 0x82, 0xc2, 0x82, 0xc2, 0xc2 };
    uint8_t i;
    console_disconnect();
    memset(report, 0, 64);
    report_len = report_ready = 0;
    memset(out, 0, 64);
    out_len = 0;
    ps3_short_config = 0;
    out_parser = 0;
    memset(&feedback_state, 0, sizeof feedback_state);
    feedback_state.led_console[0] = feedback_state.led[0] = 1;
    feedback_state.led_changed = 1;
    leds_to_porte(&feedback_state);
    feedback_state.rumble_scale = 100;
    if (ps4_auth_countdown) ps4_auth_countdown = 22;
    isp_write_cmd_data16(DC_HW_CONFIG_W, isp_read_data16(DC_HW_CONFIG_R) | 2);
    isp_write_cmd_data32(DC_INT_ENABLE, 0, 0x0f31);
    isp_write_cmd_data16(DC_ENDPOINT_CONFIG, 0x83);
    isp_write_cmd_data16(DC_ENDPOINT_CONFIG + 1, 0xc3);
    switch (console_type) {
    case CONSOLE_PS4: out_parser = parse_ps4; endpoint_config(FAR(cfg_ps)); break;
    case CONSOLE_XB1: out_parser = parse_xb1; xb1_sequence = 0; endpoint_config(FAR(cfg_xb1)); break;
    case CONSOLE_PS3: out_parser = parse_ps3; endpoint_config(FAR(cfg_ps)); break;
    case CONSOLE_X360: out_parser = parse_x360; endpoint_config(FAR(cfg_x360)); break;
    }
    for (i = 8; i < 16; i++) isp_write_cmd_data16(DC_ENDPOINT_CONFIG + i, 0);
    isp_write_cmd_data16(DC_ADDRESS, 0x80);
    isp_write_cmd_data16(DC_MODE, 9);                                    /* pull-up on, interrupts on */
}

void set_console_type(uint8_t type, pad_battery *b) {                    /* 0x31b6 */
    if (b) shown_battery = b;
    detected_type = type ? 0x80 : 0;
    console_type = type ? type : CONSOLE_PS3;                            /* automatic detection starts as a PS3 pad */
    link_state = LINK_IDLE;
    ps4_auth_countdown = load_ps4_reconnect();
    console_connect();
}

/* The console gives itself away by the size of its first configuration descriptor request. */
static uint8_t detect_console(void) {                                    /* 1 = reconnecting as another pad */
    if (detected_type) return 0;
    switch (setup.wLength) {
    case 4: case 8: detected_type = CONSOLE_PS3; break;
    case 9: detected_type = CONSOLE_PS4; break;
    case 0xff: detected_type = CONSOLE_XB1; break;
    case 0x150: detected_type = CONSOLE_X360; break;
    }
    if (console_type == detected_type) return 0;
    console_type = detected_type;
    link_state = LINK_IDLE;
    console_connect();
    return 1;
}

typedef struct { uint8_t index, type; uint16_t flash; uint8_t size; } string_entry;
static const string_entry strings[] PROGMEM = {
    { 1, CONSOLE_PS4, F_PS4_STR1, 0x38 }, { 1, CONSOLE_PS3, F_PS3_STR1, 0x0a }, { 1, CONSOLE_X360, F_X360_STR1, 0x2e },
    { 2, CONSOLE_PS4, F_PS4_STR2, 0x22 }, { 2, CONSOLE_XB1, F_XB1_STR2, 0x16 }, { 2, CONSOLE_PS3, F_PS3_STR2, 0x36 },
    { 2, CONSOLE_X360, F_X360_STR2, 0x16 }, { 3, CONSOLE_XB1, F_XB1_STR3, 0x1a }, { 3, CONSOLE_X360, F_X360_STR3, 0x10 },
    { 4, CONSOLE_X360, F_X360_STR4, 0xb2 }, { 0xee, CONSOLE_XB1, F_XB1_STR_EE, 0x12 },
};

static uint8_t get_descriptor(void) {                                    /* returns 0 if unsupported */
    uint8_t alt = options & 4, index = setup.wValue, i;
    uint16_t vid;
    switch (setup.wValue >> 8) {
    case 1:
        switch (console_type) {
        case CONSOLE_PS4: answer(F_PS4_DEVICE, 18); return 1;
        case CONSOLE_XB1: answer(F_XB1_DEVICE, 18); return 1;
        case CONSOLE_PS3: answer(F_PS3_DEVICE, 18); return 1;
        case CONSOLE_X360:               /* carries the vendor of the authenticating controller */
            report_len = setup.wLength < 18 ? setup.wLength : 18;
            memcpy_P(report, (const void *)F_X360_DEVICE, report_len);
            vid = pad_type_usb == PAD_X360 ? pad_vid : 0x045e;
            memcpy(report + 8, &vid, 2);
            isp_ep_write(CONTROL_IN, report, report_len);
            return 1;
        }
        return 0;
    case 2:
        if (detect_console()) return 1;
        switch (console_type) {
        case CONSOLE_PS4: answer(alt ? F_PS4_CONFIG_ALT : F_PS4_CONFIG, 41); return 1;
        case CONSOLE_XB1: answer(alt ? F_XB1_CONFIG_ALT : F_XB1_CONFIG, 96); return 1;
        case CONSOLE_PS3:
            if (setup.wLength == 4) ps3_short_config = 1;
            answer(F_PS3_CONFIG, 41);
            return 1;
        case CONSOLE_X360:
            ep0_send(1, alt ? F_X360_CONFIG_ALT : F_X360_CONFIG, 0, setup.wLength == 0x50 || setup.wLength > 153 ? 153 : setup.wLength);
            return 1;
        }
        return 0;
    case 3:
        if (!index) { answer(F_STR0, 4); return 1; }
        for (i = 0; i < sizeof strings / sizeof *strings; i++) {
            string_entry e;
            memcpy_PF(&e, FAR(strings) + i * sizeof e, sizeof e);
            if (e.index == index && e.type == console_type) { answer(e.flash, e.size); return 1; }
        }
    }
    return 0;
}

static uint8_t standard_out(uint8_t recipient) {
    uint8_t v = setup.wValue;
    if (recipient) {
        if (recipient != 1 || setup.bRequest != 11) return 0;            /* SET_INTERFACE */
        if (console_type == CONSOLE_XB1 && setup.wIndex == 1) {
            if (setup.wValue == 1) { link_state = LINK_ACTIVE_STATUS; x360_auth_restart(); }
            else link_state = LINK_RUN;
        }
        ack();
        return 1;
    }
    switch (setup.bRequest) {
    case 1: if (v == 1) remote_wakeup = 0; ack(); return 1;              /* CLEAR_FEATURE */
    case 3: if (v == 1) remote_wakeup = 1; ack(); return 1;              /* SET_FEATURE */
    case 5: isp_write_cmd_data16(DC_ADDRESS, v | 0x80); ack(); return 1;
    case 9:                                                              /* SET_CONFIGURATION */
        ack();
        switch (console_type) {
        case CONSOLE_PS4: link_state = LINK_GREETING; break;
        case CONSOLE_XB1: break;
        case CONSOLE_X360:
            if (link_state != LINK_X360_AUTH) { link_state = LINK_GREETING; x360_greeting(1); }
            break;
        default: link_state = LINK_RUN;
        }
        return 1;
    }
    return 0;
}

static uint8_t standard_in(uint8_t recipient) {
    if (recipient) {
        if (recipient != 1 || setup.bRequest != 6 || setup.wValue >> 8 != 0x22) return 0;
        if (console_type == CONSOLE_PS4) { ep0_send(1, F_PS4_HID, 0, 164); return 1; }
        if (console_type == CONSOLE_PS3) { ep0_send(1, F_PS3_HID, 0, 148); return 1; }
        return 0;
    }
    if (setup.bRequest == 6) return get_descriptor();
    if (setup.bRequest) return 0;
    report[0] = report[1] = 0;                                           /* GET_STATUS */
    isp_ep_write(CONTROL_IN, report, 2);
    return 1;
}

uint8_t ps4_relay_poll(void) { return is_ps4_pad() ? relay_poll() : 3; } /* 0x999a */

#if FIRMWARE_VERSION >= 150
uint8_t dualsense_ps4_submit(const uint8_t *data);                       /* dualsense.c */
uint8_t dualsense_ps4_poll(void);
#define PS4_RELAY_SUBMIT dualsense_ps4_submit
#define PS4_RELAY_POLL dualsense_ps4_poll
#else
#define PS4_RELAY_SUBMIT ps4_relay_submit
#define PS4_RELAY_POLL ps4_relay_poll
#endif

#if FIRMWARE_VERSION >= 150
/* v1.24 only looks at the flag: it disturbs the search for devices and uses a hub that is already unplugged */
static uint8_t HUB_PRESENT(void) {
    uint8_t s = host_state;
    return console_type != CONSOLE_PS3 && (s == 11 || (s >= 0x26 && s < 0x2a)) ? hub_present : 0;
}
#else
#define HUB_PRESENT() hub_present
#endif

static void hub_forward(uint8_t next_state) { hub_request.setup = setup; host_state = next_state; }

static void ps4_request(const uint8_t *data) { link_state = PS4_RELAY_SUBMIT(data) ? LINK_PS4_AUTH_SENT : LINK_PS4_NO_PAD; }

static uint8_t has_licensed_ps4_pad(void) {                              /* 0x993c */
    return pad_type_usb == PAD_PS4 && (pad_vid == 0x0f0d || (pad_vid == 0x146b));
}

static uint8_t hid_get_report(void) {
    uint8_t id = setup.wValue, ps3 = console_type == CONSOLE_PS3, ps4 = console_type == CONSOLE_PS4;
    uint16_t want = setup.wLength;
    if (setup.wValue >> 8 != 3) {
        if (setup.wValue != 0x0201 || !ps3) return 0;
        ep0_send(1, F_PS3_OUT, 0, want < 64 ? want : 48);
        return 1;
    }
    switch (id) {
    case 0xf1: case 0xf2:                                                /* PS4: signature and its status */
        if (HUB_PRESENT() == 1) { hub_forward(id == 0xf1 ? 0x29 : 0x28); return 1; }
        if (ps4) { ps4_request(0); return 1; }
        if (!ps3 || id == 0xf1) return 0;
        memcpy_P(report, (const void *)F_PS3_F2, 48);                    /* adapter address, made unique by the timer */
        report[4] = TCNT1L;
        report[5] = TCNT1H;
        isp_ep_write(CONTROL_IN, report, want < 64 ? want : 18);
        return 1;
    case 0xf3:
        if (HUB_PRESENT() == 1) { if (hub_reply_valid == 0x55) hub_forward(0x26); }
        else if (ps4 && has_licensed_ps4_pad()) { ps4_request(0); return 1; }
        ep0_send(1, F_PS4_F3, 0, 8);
        return 1;
    case 3: if (!ps4) return 0; ep0_send(1, F_PS4_03, 0, 48); return 1;
    }
    if (!ps3) return 0;
    switch (id) {
    case 0x01: answer(F_PS3_01, 64); return 1;
    case 0xef: answer(ps3_ef_selector == 0xa0 ? F_PS3_EF_A0 : F_PS3_EF, 49); return 1;
    case 0xf5: ep0_send(1, F_PS3_F5, 0, want < 64 ? want : 8); return 1;
    case 0xf7: answer(F_PS3_F7, 64); return 1;
    case 0xf8: answer(F_PS3_F8, 5); return 1;
    }
    return 0;
}

static uint8_t vendor_request(uint8_t in, uint8_t recipient) {
    uint8_t *seen = report + 53;
    if (console_type == CONSOLE_XB1) {
        if (!in) { ack(); return 1; }
        if (recipient || setup.bRequest != 0x90) return 0;
        answer(F_XB1_OS_FEATURE, 40);
        return 1;
    }
    if (console_type != CONSOLE_X360) return 0;
    if (in) {
        if (!recipient && setup.bRequest == 0x90) { ep0_send(1, F_XB1_OS_ID, 0, 16); return 1; }
        if (recipient == 1 && (setup.bRequest & 0xf0) == 0x80) {         /* security exchange */
            if (setup.bRequest == 0x81) {
                if (link_state == LINK_X360_AUTH) x360_auth_restart();
                else link_state = LINK_X360_AUTH;
                x360_greeting(1);
            }
            if (link_state == LINK_X360_AUTH) relay_submit(&setup, setup.wLength ? relay.data : 0);
            return 1;
        }
        if (link_state == LINK_X360_AUTH && setup.bRequest == 1) link_state = LINK_GREETING;
        return 1;
    }
    if (link_state == LINK_X360_AUTH) {
        if (!setup.wLength) {
            if (recipient == 1 && (setup.bRequest & 0xf0) == 0x80) { relay_submit(&setup, 0); return 1; }
        } else if (setup.bRequest == 0x87) {     /* every third challenge is refused once, then three more pass */
            if (x360_rounds == 1) {
                if (++x360_round_step == 4) *seen = x360_rounds = x360_round_step = 0;
            } else if (!*seen) *seen = 1;
            else if (*seen == 1) { *seen = 2; x360_rounds = 1; x360_round_step = 0; return 0; }
            else *seen = 0;
        }
    }
    ack();
    return 1;
}

/* Data stage of a control write */
static void control_data(void) {
    out_len = isp_ep_read(0, out);
    switch (console_type) {
    case CONSOLE_PS4:
        if (setup.bmRequestType != 0x21 || setup.bRequest != 9 || setup.wValue != 0x03f0) return;
        if (HUB_PRESENT() == 1) { hub_forward(0x27); memcpy(hub_request.data, out, 64); }
        else ps4_request(out);
        return;
    case CONSOLE_X360:
        if (link_state == LINK_X360_AUTH && setup.bmRequestType == 0x41) relay_submit(&setup, out);
        return;
    case CONSOLE_PS3:
        if (setup.bmRequestType != 0x21 || setup.bRequest != 9) return;
        if (setup.wValue == 0x03ef) ps3_ef_selector = out[6];
        else if (setup.wValue == 0x0201) out_parser();
        else if (setup.wValue == 0x03f4 && out[0] == 0x42 && out[1] == 0x0b) { ps3_short_config = 0; feedback_state.turn_off = 1; }
    }
}

void control_endpoint(uint8_t in) {                                      /* 0x45b8 */
    uint8_t recipient, ok = 0;
    report_ready = 0;
    if (!(isp_read_data16(DC_STATUS + in) & 4)) {
        if (in) ep0_send(0, 0, 0, 0);
        else control_data();
        return;
    }
    isp_write_cmd(DC_ACK_SETUP);
    isp_ep_read(0, (uint8_t *)&setup);
    recipient = setup.bmRequestType & 0x1f;
    in = setup.bmRequestType & 0x80;
    switch (setup.bmRequestType & 0x60) {
    case 0x00: ok = in ? standard_in(recipient) : standard_out(recipient); break;
    case 0x20:
        if (recipient != 1) break;
        if (in) ok = setup.bRequest == 1 && hid_get_report();
        else if (setup.bRequest >= 9 && setup.bRequest <= 11) { ack(); ok = 1; }
        break;
    case 0x40: ok = vendor_request(in, recipient); break;
    }
    if (!ok) stall();
}

/* ---- interrupt from the device controller ----------------------------------------------------------- */

static void x360_battery(const pad_battery *b) {
    memset(report, 0, 29);
    report[3] = 0x13;
    report[4] = b->level == 10 ? 0xe2 : b->raw >= 9 ? 0xd2 : b->raw < 6 ? 0x92 : 0x92 + ((b->raw - 5) << 4);
    isp_ep_write(REPORT_IN, report, 29);
}

static void ps4_auth_step(void) {
    switch (PS4_RELAY_POLL()) {
    case 1: ep0_send(1, 0, relay.data, (uint8_t)relay.setup.wLength); link_state = LINK_RUN; break;
    case 2: if (!(uint8_t)relay.setup.wLength) ack(); link_state = LINK_RUN; break;
    case 3:                              /* nobody to sign: refuse, and reconnect before the console gives up */
        stall();
        if (!ps4_auth_countdown) link_state = LINK_NO_AUTH;
        else if (--ps4_auth_countdown >= 2) link_state = LINK_RUN;
        else { link_state = LINK_IDLE; console_connect(); }
    }
}

static void every_frame(void) {
    switch (link_state) {
    case LINK_X360_AUTH:
        switch (relay_poll()) {
        case 1: ep0_send(1, 0, relay.data, (uint8_t)relay.setup.wLength); break;
        case 2: if (!(uint8_t)relay.setup.wLength) ack();
        }
        break;
    case LINK_ACTIVE_STATUS: send_ready_report(isp_read_data16(DC_CHECK + 2)); break;
    case LINK_GREETING:
        if (console_type == CONSOLE_PS4) ps4_neutral_report();
        else if (console_type == CONSOLE_X360) x360_greeting(0);
        break;
    case LINK_PS4_AUTH_SENT: case LINK_PS4_NO_PAD:
        ps4_auth_step(); /* fall through */
    case LINK_RUN: case LINK_NO_AUTH:
        if (HUB_PRESENT() == 1 && console_type == CONSOLE_XB1) { hub_present = 0; host_state = 0x2a; }
        if (send_ready_report(isp_read_data16(DC_CHECK + 2)) || !shown_battery->changed) break;
        shown_battery->changed = 0;
        if (console_type == CONSOLE_X360) x360_battery(shown_battery);
    }
    suspend_count = 0xff;
}

void console_isr(void) {                                                 /* 0x517e, INT2 */
    uint32_t irq = isp_read_data32(DC_INT);
    if (irq & INT_RESET) {
        if (link_state >= LINK_GREETING) {
            link_state = LINK_IDLE;
            if (console_type == CONSOLE_PS4) suspend_count = CONSOLE_PS4;
        }
        console_connect();
        if (suspend_count == CONSOLE_PS4) feedback_state.turn_off = 1;
    }
    if (irq & INT_SOF) every_frame();
    else if (irq & INT_SUSPEND && !remote_wakeup && link_state && !--suspend_count) {
        link_state = LINK_IDLE;
        console_connect();
        if (console_type == CONSOLE_X360) feedback_state.turn_off = 1;
    }
    if (irq & INT_EP0_OUT) control_endpoint(0);
    if (irq & INT_EP0_IN) control_endpoint(1);
    if (irq & INT_EP1) {
        uint8_t status = isp_read_data16(DC_STATUS + 2);
        if (options & 1) send_ready_report(status);
    }
    if (irq & INT_EP2) {
        isp_read_data16(DC_STATUS + 3);
        out_len = isp_ep_read(3, out);
        out_parser();
    }
}

/* ---- GPC slot loader -------------------------------------------------------------------------------- */

#define SLOT_FLASH 0x15f00UL             /* nine 4 KB slots */
extern uint8_t gpc_code[4096];           /* @0x073d */
extern int16_t *gpc_sp;                  /* @0x073b */
extern int16_t gpc_stack[];              /* @0x05a7 */
extern const uint8_t *gpc_ip;            /* @0x0143 */
extern uint8_t active_slot;              /* @0x0142 */

void load_gpc_slot(uint8_t slot) {                                       /* 0xd15e, slot 1..9; 0 = unload */
    uint16_t size, i;
    uint8_t index = slot - 1;
    gpc_unload();
    if (index < 9 && (size = slot_size(index))) {
        for (i = 0; i < size; i += 4) {
            uint32_t v = pgm_read_dword_far(SLOT_FLASH + ((uint32_t)index << 12) + i);
            memcpy(gpc_code + i, &v, 4);
        }
        gpc_ip = gpc_code;
        gpc_sp = gpc_stack;
        active_slot = slot;
    }
    show(active_slot + '0');
}
