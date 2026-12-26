/* Reconstruction of small shared functions of CronusMAX PLUS v1.24: board set-up 0x1b02, 0x2140, status and feedback
 * access 0x31f0-0x3254, 0x4324-0x43be, 0x770e, PS4 touchpad 0x9a84, DualShock 3 calibration 0x9e76.
 * Checked by tests/verify_system.mjs. */
#include <stdint.h>
#include <string.h>
#include <avr/io.h>

typedef struct {
    uint8_t turn_off, led_console[4], led_override, led[4], led_changed;
    uint8_t rumble_blocked, rumble[4], rumble_changed, rumble_scale;
} feedback;
typedef struct { uint8_t raw, level, charging, changed; } pad_battery;

extern feedback feedback_state;       /* @0x01e2 */
extern pad_battery battery;           /* @0x05a3 */
extern uint8_t console_type;          /* @0x0158 */
extern uint8_t link_state;            /* @0x0159 */
extern uint8_t remote_wakeup;           /* @0x015a */
extern uint8_t report[64];            /* @0x015b */
extern uint8_t report_len, report_ready;
extern uint8_t auth_countdown;        /* @0x01de, s */
extern uint8_t pad_type_usb, pad_type_wireless;
extern const uint8_t *report_cur;     /* @0x0499 */
extern uint8_t accel_calibrated;      /* @0x0531 */
extern struct { int16_t zero, range; } accel_cal[3];                     /* @0x0532 */

uint16_t isp_read_data16(uint16_t cmd);                                  /* 0x2080 */
void isp_write_cmd_data16(uint16_t cmd, uint16_t v);                     /* 0x2102 */
void console_connect(void);                                              /* 0x2f24 */
uint8_t get_controller_type(void);                                       /* 0x559a */

void board_leds_init(void) { DDRE |= 0x38; PORTE &= 0xc7; }              /* 0x1b02 */

/* 0 = one half of the ISP1161 does not answer with chip number 0x61xx */
uint8_t board_init(void) {                                               /* 0x2140 */
    DDRE = 0x83;
    DDRD = 0x09;
    PORTE |= 0x83;
    PORTD &= 0xf6;
    EICRA |= 0x28;                                                       /* INT1 host and INT2 device part: falling edge */
    EIMSK |= 0x06;
    if (isp_read_data16(0x27) >> 8 != 0x61) return 0;
    if (isp_read_data16(0x08b5) >> 8 != 0x61) return 0;
    isp_write_cmd_data16(0x08ba, 0x3240);                                /* hardware configuration of the device part */
    return 1;
}

uint8_t link_status(void) {                                              /* 0x31f0 */
    switch (link_state) {
    case 0: case 3: return 0;
    case 4: return 0x20;                                                 /* running */
    case 5: return 0xa0;                                                 /* running, authentication in progress */
    }
    return 0x40;
}

uint8_t get_console_type(void) { return link_state > 3 && console_type <= 4 ? console_type : 0; }                   /* 0x321a */

feedback *feedback_resend(uint8_t now) {                                 /* 0x4324 */
    if (now) feedback_state.led_changed = feedback_state.rumble_changed = 1;
    return &feedback_state;
}
void turn_off_pad(void) { feedback_state.turn_off = 1; }                 /* 0x4338 */
pad_battery *battery_resend(uint8_t now) { if (now) battery.changed = 1; return &battery; }    /* 0x770e */

uint8_t console_rebind(uint8_t now) {                                    /* 0x4340 */
    if (now) { link_state = 0; console_connect(); }
    return auth_countdown;
}

/* Packet of the pad passed on to an Xbox One unchanged; 0 = try again */
uint8_t console_send_raw(const uint8_t *p, uint8_t len) {                /* 0x4352 */
    if (console_type != 4 || link_state < 2) return 1;
    if (remote_wakeup) return remote_wakeup;
    if (report_ready) return 0;
    memcpy(report, p, len);
    report_ready = 1;
    report_len = len;
    return 1;
}

void select_rumble_scale(void) {                                         /* 0x439e, percent */
    feedback_state.rumble_scale = get_controller_type() == 0x40 && console_type == 4 ? 135 : 100;
}

/* Touch of a DualShock 4: 1/0x10 pressed, 2/0x20 x, 3/0x30 y; 1x..3x = second finger */
int16_t ps4_touch_query(uint8_t what) {                                  /* 0x9a84 */
    const uint8_t *t = report_cur;
    uint16_t v;
    if ((pad_type_usb != 7 && pad_type_wireless != 5) || !t) return 0;
    if (what == 0x10 || what == 0x20 || what == 0x30) { t += 4; what >>= 4; }
    if (what == 1) return t[34] & 0x80 ? 0 : 100;
    if (what == 2) { memcpy(&v, t + 35, 2); return (v & 0x0fff) / 9.595f - 100.0f; }
    if (what == 3) return (t[37] << 4 | t[36] >> 4) / 4.705f - 100.0f;
    return 0;
}

void ps3_store_calibration(const uint8_t *p) {                           /* 0x9e76, big endian pairs: zero, 1 g */
    uint8_t i;
    for (i = 0; i < 3; i++, p += 4) {
        accel_cal[i].zero = p[0] << 8 | p[1];
        accel_cal[i].range = accel_cal[i].zero - (p[2] << 8 | p[3]);
    }
    accel_calibrated = 1;
}
