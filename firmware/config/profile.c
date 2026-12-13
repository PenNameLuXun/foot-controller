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
    const FootSensorPosition position = p->sensor_position;
    const int x = position.forward_percent, y = position.left_percent;
    const int forward = position.forward_radius_mm, left = position.left_radius_mm;
    if (position.shape > FOOT_SHAPE_RECTANGLE || abs(x) > 100 || abs(y) > 100 ||
        (position.shape != FOOT_SHAPE_RECTANGLE && x * x + y * y > 10000) ||
        (position.shape == FOOT_SHAPE_CIRCLE && forward != left) ||
        ((x || y || forward || left || position.shape) &&
         (forward < FOOT_POSITION_MIN_RADIUS_MM || forward > FOOT_POSITION_MAX_RADIUS_MM ||
          left < FOOT_POSITION_MIN_RADIUS_MM || left > FOOT_POSITION_MAX_RADIUS_MM))) {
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

bool foot_position_legacy_compatible(FootSensorPosition position)
{
    const unsigned radius = position.forward_radius_mm;
    return position.shape == FOOT_SHAPE_CIRCLE && radius == position.left_radius_mm &&
        (radius == 0 || (radius >= FOOT_POSITION_MIN_DIAMETER_CM * 5 &&
         radius <= FOOT_POSITION_MAX_DIAMETER_CM * 5 && radius % 5 == 0));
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
        .sensor_position = { .forward_percent = (int8_t)bytes[18], .left_percent = (int8_t)bytes[19],
            .forward_radius_mm = bytes[20] * 5, .left_radius_mm = bytes[20] * 5 },
    };
    if (bytes[21]) {
        p.sensor_position = (FootSensorPosition){ .shape = bytes[21] - 1,
            .forward_percent = (int8_t)bytes[22], .left_percent = (int8_t)bytes[23],
            .forward_radius_mm = foot_read16(bytes + 24), .left_radius_mm = foot_read16(bytes + 26) };
    }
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
    const FootSensorPosition position = p->sensor_position;
    if (foot_position_legacy_compatible(position)) {
        bytes[18] = (uint8_t)position.forward_percent;
        bytes[19] = (uint8_t)position.left_percent;
        bytes[20] = position.forward_radius_mm / 5;
    } else {
        bytes[21] = position.shape + 1;
        bytes[22] = (uint8_t)position.forward_percent;
        bytes[23] = (uint8_t)position.left_percent;
        foot_write16(bytes + 24, position.forward_radius_mm);
        foot_write16(bytes + 26, position.left_radius_mm);
    }
}

FootProfile foot_profile_from_report(const uint8_t report[FOOT_REPORT_LEN])
{
    uint8_t bytes[FOOT_CONFIG_LEN] = { 0 };
    memcpy(bytes, report + FOOT_R_CONFIG, FOOT_CONFIG_LEGACY_LEN);
    if (report[FOOT_R_CAPABILITIES] & FOOT_CAP_SENSOR_SHAPE) {
        memcpy(bytes + FOOT_CONFIG_LEGACY_LEN, report + FOOT_R_CONFIG_EXT,
               FOOT_CONFIG_LEN - FOOT_CONFIG_LEGACY_LEN);
    }
    return foot_profile_decode(bytes);
}

void foot_profile_to_report(const FootProfile *profile, uint8_t report[FOOT_REPORT_LEN])
{
    uint8_t bytes[FOOT_CONFIG_LEN];
    foot_profile_encode(profile, bytes);
    memcpy(report + FOOT_R_CONFIG, bytes, FOOT_CONFIG_LEGACY_LEN);
    memcpy(report + FOOT_R_CONFIG_EXT, bytes + FOOT_CONFIG_LEGACY_LEN, FOOT_CONFIG_LEN - FOOT_CONFIG_LEGACY_LEN);
}
