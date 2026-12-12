#ifndef FOOT_MOVEMENT_H
#define FOOT_MOVEMENT_H

#include "attitude/attitude.h"
#include "config/profile.h"

enum {
    FOOT_KEY_W = 1 << 0,
    FOOT_KEY_A = 1 << 1,
    FOOT_KEY_S = 1 << 2,
    FOOT_KEY_D = 1 << 3,
    FOOT_KEYBOARD_REPORT_BYTES = 8,
};

typedef struct {
    bool armed;
    bool centering;
    uint8_t keys;
    uint8_t sector;
    uint32_t centered_since;
} Movement;

uint8_t movement_update(Movement *movement, AttitudeReading reading,
                        bool usb_ready, uint32_t now_ms, const FootProfile *profile);
void movement_keyboard_report(uint8_t keys, uint8_t report[FOOT_KEYBOARD_REPORT_BYTES],
                              const uint8_t usages[4]);

#endif
