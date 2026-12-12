#include "movement.h"
#include "settings.h"

#include <math.h>
#include <string.h>

static const uint8_t sector_keys[] = {
    FOOT_KEY_W, FOOT_KEY_W | FOOT_KEY_D, FOOT_KEY_D, FOOT_KEY_S | FOOT_KEY_D,
    FOOT_KEY_S, FOOT_KEY_S | FOOT_KEY_A, FOOT_KEY_A, FOOT_KEY_W | FOOT_KEY_A,
};

uint8_t movement_update(Movement *movement, AttitudeReading reading,
                        bool usb_ready, uint32_t now_ms, const FootProfile *profile)
{
    float release = profile->release * 0.01f;
    float engage = profile->engage * 0.01f;
    float magnitude_sq = reading.pitch * reading.pitch + reading.roll * reading.roll;
    if (!usb_ready || reading.status != ATTITUDE_READY || !isfinite(magnitude_sq) ||
        magnitude_sq > FOOT_MOVE_MAX_VALID_DEG * FOOT_MOVE_MAX_VALID_DEG) {
        *movement = (Movement){ 0 };
        return 0;
    }

    if (magnitude_sq <= release * release) {
        movement->keys = 0;
        if (!movement->centering) {
            movement->centering = true;
            movement->centered_since = now_ms;
        }
        if (now_ms - movement->centered_since >= FOOT_MOVE_CENTER_MS) {
            movement->armed = true;
        }
        return 0;
    }

    movement->centering = false;
    if (!movement->armed ||
        (!movement->keys && magnitude_sq < engage * engage)) {
        return 0;
    }

    float bearing = atan2f(reading.roll, reading.pitch) * 57.2957795f;
    if (bearing < 0.0f) {
        bearing += 360.0f;
    }
    if (movement->keys) {
        float delta = fabsf(bearing - movement->sector * 45.0f);
        if (delta > 180.0f) {
            delta = 360.0f - delta;
        }
        if (delta <= 22.5f + profile->hysteresis * 0.01f) {
            return movement->keys;
        }
    }
    movement->sector = ((unsigned)((bearing + 22.5f) / 45.0f)) % 8;
    unsigned output_sector = (movement->sector + 2U * profile->rotation) % 8;
    movement->keys = sector_keys[output_sector];
    return movement->keys;
}

void movement_keyboard_report(uint8_t keys, uint8_t report[FOOT_KEYBOARD_REPORT_BYTES],
                              const uint8_t usages[4])
{
    memset(report, 0, FOOT_KEYBOARD_REPORT_BYTES);
    if ((keys & (FOOT_KEY_W | FOOT_KEY_S)) == (FOOT_KEY_W | FOOT_KEY_S) ||
        (keys & (FOOT_KEY_A | FOOT_KEY_D)) == (FOOT_KEY_A | FOOT_KEY_D)) {
        return;
    }
    unsigned index = 2;
    for (unsigned key = 0; key < 4; ++key) {
        if (keys & (1U << key)) {
            report[index++] = usages[key];
        }
    }
}
