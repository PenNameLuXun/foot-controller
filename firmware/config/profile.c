#include "profile.h"
#include "settings.h"

#include <stdlib.h>
#include <string.h>

FootProfile foot_profile_default(void)
{
    return (FootProfile){
        .engage = (uint16_t)(100 * FOOT_MOVE_ENGAGE_DEG),
        .release = (uint16_t)(100 * FOOT_MOVE_RELEASE_DEG),
        .alpha = (uint16_t)(10000 * FOOT_FILTER_ALPHA + 0.5f),
        .hysteresis = (uint16_t)(100 * FOOT_MOVE_DIRECTION_HYST_DEG),
        .axes = { FOOT_FORWARD_AXIS, FOOT_LEFT_AXIS, FOOT_UP_AXIS },
        .keys = { 0x1a, 0x04, 0x16, 0x07 },
        .inversion = (FOOT_REVERSE_PITCH ? 1 : 0) | (FOOT_REVERSE_ROLL ? 2 : 0),
        .output_enabled = true,
    };
}

bool foot_profile_valid(const FootProfile *p)
{
    if (p->engage < 50 || p->engage > 1500 || p->release == 0 || p->release >= p->engage ||
        p->alpha > 9995 || p->hysteresis > 1500 || p->inversion > 3 || p->rotation > 3) {
        return false;
    }
    int determinant = 1;
    for (unsigned i = 0; i < 3; ++i) {
        int axis = abs(p->axes[i]);
        if (axis < 1 || axis > 3) {
            return false;
        }
        if (p->axes[i] < 0) {
            determinant = -determinant;
        }
        for (unsigned j = 0; j < i; ++j) {
            int earlier = abs(p->axes[j]);
            if (earlier == axis) {
                return false;
            }
            if (earlier > axis) {
                determinant = -determinant;
            }
        }
    }
    if (determinant != 1) {
        return false;
    }
    for (unsigned i = 0; i < 4; ++i) {
        if (p->keys[i] < 4 || p->keys[i] > 0x65) {
            return false;
        }
        for (unsigned j = 0; j < i; ++j) {
            if (p->keys[i] == p->keys[j]) {
                return false;
            }
        }
    }
    return true;
}

FootProfile foot_profile_decode(const uint8_t bytes[FOOT_CONFIG_LEN])
{
    FootProfile p = {
        .engage = foot_read16(bytes),
        .release = foot_read16(bytes + 2),
        .alpha = foot_read16(bytes + 4),
        .hysteresis = foot_read16(bytes + 6),
        .axes = { (int8_t)bytes[8], (int8_t)bytes[9], (int8_t)bytes[10] },
        .inversion = bytes[11],
        .output_enabled = (bytes[16] & 1) != 0,
        .rotation = bytes[17],
    };
    memcpy(p.keys, bytes + 12, sizeof(p.keys));
    return p;
}

void foot_profile_encode(const FootProfile *p, uint8_t bytes[FOOT_CONFIG_LEN])
{
    memset(bytes, 0, FOOT_CONFIG_LEN);
    foot_write16(bytes, p->engage);
    foot_write16(bytes + 2, p->release);
    foot_write16(bytes + 4, p->alpha);
    foot_write16(bytes + 6, p->hysteresis);
    for (unsigned i = 0; i < 3; ++i) {
        bytes[8 + i] = (uint8_t)p->axes[i];
    }
    bytes[11] = p->inversion;
    memcpy(bytes + 12, p->keys, sizeof(p->keys));
    bytes[16] = p->output_enabled ? 1 : 0;
    bytes[17] = p->rotation;
}
