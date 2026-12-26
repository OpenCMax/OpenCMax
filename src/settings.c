/* Reconstruction of the EEPROM settings of CronusMAX PLUS v1.24, 0x104f0-0x10aa0.
 * Checked by tests/verify_system.mjs against the original machine code. */
#include <stdint.h>
#include <string.h>
#include <avr/eeprom.h>

enum {
    EE_SLOT_SIZE = 0x18,        /* 9 words, script size, 0 or above 0x1000 = empty */
    EE_CONSOLE = 0x30,          /* 0 automatic, 1..4 forced */
    EE_DISCOVERY = 0x38,        /* Bluetooth inquiry on start */
    EE_CTRL_BUTTON = 0x40,      /* pad button that replaces the device button, 0..20 */
    EE_PS3_AUTO_PAIR = 0x48,
    EE_HOST_ADDRESS = 0x49,     /* Bluetooth address of the dongle, 6 bytes */
    EE_REMEMBER_SLOT = 0x50, EE_LAST_SLOT = 0x51,
    EE_BT_RUMBLE = 0x58,        /* 0..3, see bluetooth.c */
    EE_LOCKED = 0x60,           /* 1 = the chip check refuses to run the device; set by PC command 0xfa */
    EE_UNKNOWN_64 = 0x64,       /* sent in the 0xf1 reply */
    EE_OPTIONS = 0x68,          /* 4 bits */
    EE_LED_MODE = 0x70, EE_LED_BRIGHTNESS = 0x71,
    EE_PS4_RECONNECT = 0x78, EE_IDLE_MINUTES = 0x80,
    EE_PVAR = 0x100,            /* 11 x 16 words, script variables */
    EE_SLOT_RECORD = 0x260      /* 9 x 60 bytes, type, length and name for the PC program */
};

extern uint8_t options;         /* @0x0152 */
extern uint8_t led_mode;    /* @0x0151 */
extern uint8_t led_brightness;  /* @0x0150 */
extern uint8_t idle_minutes;    /* @0x014f, switch the pad off after */

static uint8_t get(uint16_t a) { return eeprom_read_byte((const uint8_t *)a); }

static uint8_t save(uint16_t a, uint8_t v) {                             /* 1 = the value has changed */
    if (get(a) == v) return 0;
    eeprom_write_byte((uint8_t *)a, v);
    return 1;
}

uint8_t save_console(uint8_t v) { return save(EE_CONSOLE, v); }          /* 0x104f0 */
uint8_t load_console(void) {                                             /* 0x10514 */
    uint8_t v = get(EE_CONSOLE);
    if (v <= 4) return v;
    save_console(0);
    eeprom_write_byte((uint8_t *)EE_UNKNOWN_64, get(EE_UNKNOWN_64) - 1);
    return 0;
}

uint8_t save_discovery(uint8_t v) { return save(EE_DISCOVERY, v); }      /* 0x1053e */
uint8_t load_discovery(void) {                                           /* 0x10562 */
    uint8_t v = get(EE_DISCOVERY);
    if (v > 1) { save_discovery(0); v = 0; }
    return v;
}

void save_ctrl_button(uint8_t v) { save(EE_CTRL_BUTTON, v); }            /* 0x10582 */
uint8_t load_ctrl_button(void) {                                         /* 0x105a0 */
    uint8_t v = get(EE_CTRL_BUTTON);
    if (v > 20) { save_ctrl_button(0); v = 0; }
    return v;
}

uint16_t slot_size(uint8_t index) {                                      /* 0x105b6 */
    uint16_t v = eeprom_read_word((const uint16_t *)(EE_SLOT_SIZE + 2 * index));
    return v > 0x1000 ? 0 : v;
}

void erase_slots(void) {                                                 /* 0x105d0: sizes and script variables */
    uint16_t a;
    for (a = EE_SLOT_SIZE; a < EE_CONSOLE; a++) eeprom_update_byte((uint8_t *)a, 0xff);
    for (a = EE_PVAR; a < EE_SLOT_RECORD; a++) eeprom_update_byte((uint8_t *)a, 0xff);
}

uint8_t host_address_matches(const uint8_t *p) {                         /* 0x10604 */
    uint8_t b[6];
    eeprom_read_block(b, (const void *)EE_HOST_ADDRESS, 6);
    return !memcmp(b, p, 6);
}
void update_host_address(const uint8_t *p) {                             /* 0x1066e */
    if (!host_address_matches(p)) eeprom_write_block(p, (void *)EE_HOST_ADDRESS, 6);
}
uint8_t load_host_address(uint8_t *p) {                                  /* 0x10690, 1 = never stored */
    uint8_t i;
    eeprom_read_block(p, (const void *)EE_HOST_ADDRESS, 6);
    for (i = 0; i < 6; i++) if (p[i] != 0xff) return 0;
    return 1;
}

void save_ps3_auto_pair(uint8_t v) { save(EE_PS3_AUTO_PAIR, v); }        /* 0x106ca */
uint8_t load_ps3_auto_pair(void) {                                       /* 0x106e8 */
    uint8_t v = get(EE_PS3_AUTO_PAIR);
    if (v > 1) { save_ps3_auto_pair(1); v = 1; }
    return v;
}

void save_remember_slot(uint8_t v) { save(EE_REMEMBER_SLOT, v); }        /* 0x106fe */
uint8_t load_remember_slot(void) {                                       /* 0x1071c */
    uint8_t v = get(EE_REMEMBER_SLOT);
    if (v > 1) { save_remember_slot(0); v = 0; }
    return v;
}
uint8_t load_last_slot(void) {                                           /* 0x10732 */
    uint8_t v;
    if (!get(EE_REMEMBER_SLOT)) return 0;
    v = get(EE_LAST_SLOT);
    return v > 9 ? 0 : v;
}
void save_last_slot(uint8_t v) {                                         /* 0x10752 */
    if (get(EE_REMEMBER_SLOT) && v <= 9) save(EE_LAST_SLOT, v);
}

uint8_t load_bt_rumble(void) {                                           /* 0x10780 */
    uint8_t v = get(EE_BT_RUMBLE);
    if (v > 3) { save_console(1); v = 1; }                               /* original mistake: writes the console type */
    return v;
}
uint8_t save_bt_rumble(uint8_t v) { return save(EE_BT_RUMBLE, v); }      /* 0x10796 */

uint8_t load_unknown_64(void) { return get(EE_UNKNOWN_64); }             /* 0x107ba */
uint8_t is_locked(void) { return get(EE_LOCKED) == 1; }                  /* 0x107c4 */
void save_locked(uint8_t v) { if (get(EE_LOCKED) != v) eeprom_write_byte((uint8_t *)EE_LOCKED, v != 0); }             /* 0x107d8 */

uint8_t save_options(uint8_t v) {                                        /* 0x107fc */
    if (!save(EE_OPTIONS, v)) return 0;
    options = v;
    return 1;
}
uint8_t load_options(void) {                                             /* 0x10824 */
    uint8_t v = get(EE_OPTIONS);
    if (v > 15) { save_options(0); v = 0; }
    return options = v;
}

void save_led_settings(uint8_t mode, uint8_t brightness) {                       /* 0x1083e */
    if (mode != led_mode) { eeprom_write_byte((uint8_t *)EE_LED_MODE, mode); led_mode = mode; }
    if (brightness != led_brightness) { eeprom_write_byte((uint8_t *)EE_LED_BRIGHTNESS, brightness); led_brightness = brightness; }
}
void load_led_settings(void) {                                              /* 0x10878 */
    uint8_t v = get(EE_LED_MODE);
    if (v >= 0x88) { save_led_settings(0x82, 0x55); return; }
    led_mode = v;
    led_brightness = get(EE_LED_BRIGHTNESS);
    if (!led_brightness) { led_brightness = 1; save_led_settings(v, 1); }   /* already equal: not written */
}

uint8_t save_ps4_reconnect(uint8_t v) { return save(EE_PS4_RECONNECT, v); }                    /* 0x108ba */
uint8_t load_ps4_reconnect(void) {                                       /* 0x108de */
    uint8_t v = get(EE_PS4_RECONNECT);
    if (v > 1) { save_ps4_reconnect(0); v = 0; }
    return v;
}

void save_idle_minutes(uint8_t v) {                                      /* 0x108fe */
    if (v == idle_minutes) return;
    if (v != 5 && v != 10 && v != 15 && v != 20 && v != 30 && v != 60) v = 0;
    idle_minutes = v;
    eeprom_write_byte((uint8_t *)EE_IDLE_MINUTES, v);
}
void load_idle_minutes(void) {                                           /* 0x10934 */
    idle_minutes = get(EE_IDLE_MINUTES);
    if (idle_minutes > 60) save_idle_minutes(0);
}

/* Slot record packed for the PC program: type:4, length:15, size:13. Returns the script size, 32 for a record of
 * type 2 or 0xffff = no valid record. */
uint16_t read_slot_record(uint8_t index, uint8_t *p) {                   /* 0x109d2 */
    uint16_t size = slot_size(index), n;
    if (!size) return 0xffff;
    eeprom_read_block(p, (const void *)(EE_SLOT_RECORD + 60 * index), 60);
    memcpy(&n, p + 1, 2);
    if (p[3] || (n ? p[0] != 2 : p[0] != 1 && p[0] != 3 && p[0] != 4)) return 0xffff;
    p[0] = (p[0] & 15) | n << 4;
    p[1] = n >> 4;
    p[2] = (n >> 12 & 7) | size << 3;
    p[3] = size >> 5;
    return (p[0] & 15) == 2 ? 32 : size;
}
