#ifndef FOOT_PROFILE_H
#define FOOT_PROFILE_H

#include <stdbool.h>
#include "foot_protocol.h"

typedef struct {
    uint16_t engage, release, alpha, hysteresis;
    int8_t axes[3];
    uint8_t keys[4]; /* W, A, S, D in that order */
    uint8_t inversion;
    bool output_enabled;
    uint8_t rotation; /* Clockwise quarter turns applied to the direction sectors. */
} FootProfile;

typedef struct {
    FootProfile profile;
    int16_t zero[3]; /* Q14 gravity vector in board coordinates, or all zero. */
} FootConfiguration;

FootProfile foot_profile_default(void);
bool foot_profile_valid(const FootProfile *profile);
FootProfile foot_profile_decode(const uint8_t bytes[FOOT_CONFIG_LEN]);
void foot_profile_encode(const FootProfile *profile, uint8_t bytes[FOOT_CONFIG_LEN]);

#endif
