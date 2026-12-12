#include "control/movement.h"
#include "settings.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

static FootProfile profile;

static uint8_t update(Movement *movement, float pitch, float roll, uint32_t now)
{
    return movement_update(movement, (AttitudeReading){
        .pitch = pitch, .roll = roll, .status = ATTITUDE_READY,
    }, true, now, &profile);
}

static void arm(Movement *movement, uint32_t now)
{
    CHECK(update(movement, 0, 0, now) == 0);
    CHECK(update(movement, 0, 0, now + FOOT_MOVE_CENTER_MS) == 0);
    CHECK(movement->armed);
}

static void directions_and_reports(void)
{
    Movement movement = { 0 };
    arm(&movement, 0);
    static const struct {
        float pitch;
        float roll;
        uint8_t keys;
        uint8_t report[FOOT_KEYBOARD_REPORT_BYTES];
    } poses[] = {
        { 5, 0, FOOT_KEY_W, {0, 0, 0x1a} },
        { 5, 5, FOOT_KEY_W | FOOT_KEY_D, {0, 0, 0x1a, 0x07} },
        { 0, 5, FOOT_KEY_D, {0, 0, 0x07} },
        { -5, 5, FOOT_KEY_S | FOOT_KEY_D, {0, 0, 0x16, 0x07} },
        { -5, 0, FOOT_KEY_S, {0, 0, 0x16} },
        { -5, -5, FOOT_KEY_S | FOOT_KEY_A, {0, 0, 0x04, 0x16} },
        { 0, -5, FOOT_KEY_A, {0, 0, 0x04} },
        { 5, -5, FOOT_KEY_W | FOOT_KEY_A, {0, 0, 0x1a, 0x04} },
        { 0, 0, 0, {0} },
    };
    for (unsigned i = 0; i < sizeof(poses) / sizeof(poses[0]); ++i) {
        uint8_t keys = update(&movement, poses[i].pitch, poses[i].roll, 200 + i * 10);
        CHECK(keys == poses[i].keys);
        uint8_t report[FOOT_KEYBOARD_REPORT_BYTES];
        movement_keyboard_report(keys, report, profile.keys);
        CHECK(memcmp(report, poses[i].report, sizeof(report)) == 0);
    }
    const uint8_t released[FOOT_KEYBOARD_REPORT_BYTES] = { 0 };
    uint8_t report[FOOT_KEYBOARD_REPORT_BYTES];
    movement_keyboard_report(FOOT_KEY_W | FOOT_KEY_S, report, profile.keys);
    CHECK(memcmp(report, released, sizeof(report)) == 0);
    movement_keyboard_report(FOOT_KEY_A | FOOT_KEY_D, report, profile.keys);
    CHECK(memcmp(report, released, sizeof(report)) == 0);
}

static void thresholds_hysteresis_and_faults(void)
{
    Movement movement = { 0 };
    CHECK(update(&movement, 5, 0, 0) == 0);
    arm(&movement, 10);
    CHECK(update(&movement, FOOT_MOVE_ENGAGE_DEG - 0.01f, 0, 200) == 0);
    CHECK(update(&movement, FOOT_MOVE_ENGAGE_DEG, 0, 205) == FOOT_KEY_W);
    CHECK(update(&movement, 5, 2.35f, 210) == FOOT_KEY_W); /* 25 degrees */
    CHECK(update(&movement, 5, 2.9f, 215) == (FOOT_KEY_W | FOOT_KEY_D));
    CHECK(update(&movement, 5, 1.9f, 220) == (FOOT_KEY_W | FOOT_KEY_D));
    CHECK(update(&movement, 2, 0, 225) == FOOT_KEY_W);
    CHECK(update(&movement, FOOT_MOVE_RELEASE_DEG, 0, 230) == 0);
    CHECK(update(&movement, 5, 0, 235) == FOOT_KEY_W);
    CHECK(movement_update(&movement, (AttitudeReading){.pitch = 5, .status = ATTITUDE_READY},
                          false, 240, &profile) == 0);
    CHECK(!movement.armed);
    CHECK(update(&movement, 5, 0, 245) == 0);
    arm(&movement, 300);
    CHECK(update(&movement, 5, 0, 430) == FOOT_KEY_W);
    CHECK(movement_update(&movement, (AttitudeReading){.status = ATTITUDE_CALIBRATING},
                          true, 435, &profile) == 0);
    CHECK(update(&movement, 5, 0, 440) == 0);
    arm(&movement, 500);
    CHECK(update(&movement, FOOT_MOVE_MAX_VALID_DEG + 1, 0, 630) == 0);
    CHECK(!movement.armed);
    arm(&movement, 700);
    CHECK(update(&movement, NAN, 0, 830) == 0);
    CHECK(!movement.armed);
}

static void rotations(void)
{
    static const float pitches[] = { 5, 5, 0, -5, -5, -5, 0, 5 };
    static const float rolls[] = { 0, 5, 5, 5, 0, -5, -5, -5 };
    static const uint8_t keys[] = {
        FOOT_KEY_W, FOOT_KEY_W | FOOT_KEY_D, FOOT_KEY_D, FOOT_KEY_D | FOOT_KEY_S,
        FOOT_KEY_S, FOOT_KEY_S | FOOT_KEY_A, FOOT_KEY_A, FOOT_KEY_W | FOOT_KEY_A,
    };
    for (unsigned rotation = 0; rotation < 4; ++rotation) {
        profile.rotation = rotation;
        Movement movement = { 0 };
        arm(&movement, 10);
        for (unsigned sector = 0; sector < 8; ++sector) {
            CHECK(update(&movement, pitches[sector], rolls[sector], 200 + sector * 10) ==
                  keys[(sector + rotation * 2) % 8]);
        }
        CHECK(update(&movement, 0, 0, 300) == 0);
    }
    profile.rotation = 4;
    CHECK(!foot_profile_valid(&profile));
    profile.rotation = 0;
}

int main(void)
{
    profile = foot_profile_default();
    directions_and_reports();
    thresholds_hysteresis_and_faults();
    rotations();
    puts("Movement tests passed.");
    return EXIT_SUCCESS;
}
