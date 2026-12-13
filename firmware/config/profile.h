#ifndef FOOT_PROFILE_H
#define FOOT_PROFILE_H

#include <stdbool.h>
#include "foot_protocol.h"

typedef struct {
    int8_t forward_percent, left_percent; /* Percent of the corresponding half extent. */
    uint8_t shape;
    uint16_t forward_radius_mm, left_radius_mm;
} FootSensorPosition;

enum { FOOT_SHAPE_CIRCLE, FOOT_SHAPE_ELLIPSE, FOOT_SHAPE_RECTANGLE };

typedef struct {
    uint16_t engage, release, alpha, hysteresis;
    int8_t axes[3];
    uint8_t keys[4]; /* W, A, S, D in that order */
    uint8_t inversion;
    bool output_enabled;
    uint8_t rotation; /* Clockwise quarter turns applied to the direction sectors. */
    FootSensorPosition sensor_position;
} FootProfile;

typedef struct {
    FootProfile profile;
    int16_t zero[3]; /* Q14 gravity vector in board coordinates, or all zero. */
} FootConfiguration;

FootProfile foot_profile_default(void);
bool foot_profile_valid(const FootProfile *profile);
FootProfile foot_profile_decode(const uint8_t bytes[FOOT_CONFIG_LEN]);
void foot_profile_encode(const FootProfile *profile, uint8_t bytes[FOOT_CONFIG_LEN]);
FootProfile foot_profile_from_report(const uint8_t report[FOOT_REPORT_LEN]);
void foot_profile_to_report(const FootProfile *profile, uint8_t report[FOOT_REPORT_LEN]);
bool foot_position_legacy_compatible(FootSensorPosition position);

#endif
