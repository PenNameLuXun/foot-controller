#include "attitude.h"
#include "settings.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

static const uint32_t period_ms = 1000U / FOOT_MPU_SAMPLE_HZ;
static const int16_t level[] = { 0, 0, 16384 };
static const int16_t tilted[] = { -1428, 0, 16322 }; /* Pitch +5 degrees */
static const int16_t still[] = {
    (int16_t)(0.50f * FOOT_MPU_GYRO_LSB_PER_DPS),
    (int16_t)(-0.15f * FOOT_MPU_GYRO_LSB_PER_DPS),
    (int16_t)(0.80f * FOOT_MPU_GYRO_LSB_PER_DPS),
};
static const AttitudeConfig defaults = { .axes = { 1, 2, 3 }, .alpha = FOOT_FILTER_ALPHA };

static AttitudeReading feed(Attitude *attitude, const int16_t accel[3],
                            const int16_t gyro[3], uint32_t *tick, uint32_t samples)
{
    AttitudeReading reading = { 0 };
    for (uint32_t i = 0; i < samples; ++i) {
        *tick += period_ms;
        reading = attitude_update(attitude, accel, gyro, *tick);
    }
    return reading;
}

static void boot_bias_and_four_directions(void)
{
    Attitude attitude;
    CHECK(attitude_init(&attitude, defaults));
    uint32_t tick = 0;
    const uint32_t calibration_samples = FOOT_CALIBRATION_MS / period_ms;
    CHECK(feed(&attitude, tilted, still, &tick, calibration_samples).status ==
          ATTITUDE_CALIBRATING);
    AttitudeReading reading = feed(&attitude, tilted, still, &tick, 1);
    CHECK(reading.status == ATTITUDE_READY);
    CHECK(fabsf(reading.pitch - 5.0f) < 0.1f);
    CHECK(fabsf(attitude.gyro_bias[2] - still[2] / FOOT_MPU_GYRO_LSB_PER_DPS) < 0.002f);

    const int16_t poses[][3] = {
        { -1428, 0, 16322 }, { 1428, 0, 16322 },
        { 0, 1428, 16322 }, { 0, -1428, 16322 }, { 0, 0, 16384 },
    };
    const float expected[][2] = { { 5, 0 }, { -5, 0 }, { 0, 5 }, { 0, -5 }, { 0, 0 } };
    for (unsigned i = 0; i < sizeof(poses) / sizeof(poses[0]); ++i) {
        reading = feed(&attitude, poses[i], still, &tick, 300);
        CHECK(reading.status == ATTITUDE_READY);
        CHECK(fabsf(reading.pitch - expected[i][0]) < 0.1f);
        CHECK(fabsf(reading.roll - expected[i][1]) < 0.1f);
    }

    /* Gyroscope response before the accelerometer changes. */
    const int16_t gyro_pitch[] = {
        still[0], still[1] + (int16_t)(20 * FOOT_MPU_GYRO_LSB_PER_DPS), still[2],
    };
    reading = feed(&attitude, level, gyro_pitch, &tick, 20);
    CHECK(reading.pitch > 1.5f && reading.pitch < 2.0f);
    CHECK(fabsf(reading.roll) < 0.05f);
}

static void manual_level_and_invalid_data(void)
{
    Attitude attitude;
    CHECK(attitude_init(&attitude, defaults));
    uint32_t tick = UINT32_MAX - 1000;
    const uint32_t calibration_samples = FOOT_CALIBRATION_MS / period_ms;
    const int16_t moving[] = { 0, 650, 0 };
    const int16_t upside_down[] = { 0, 0, -16384 };
    const int16_t disconnected[] = { 0, 0, 0 };

    CHECK(feed(&attitude, tilted, still, &tick, calibration_samples + 1).status ==
          ATTITUDE_READY);
    attitude_request_level(&attitude);
    CHECK(feed(&attitude, tilted, moving, &tick, calibration_samples + 1).status ==
          ATTITUDE_CALIBRATING);
    CHECK(feed(&attitude, upside_down, still, &tick, calibration_samples + 1).status ==
          ATTITUDE_CALIBRATING);
    AttitudeReading reading = feed(&attitude, tilted, still, &tick, calibration_samples + 1);
    CHECK(reading.status == ATTITUDE_READY);
    CHECK(fabsf(reading.pitch) < 0.01f);
    CHECK(fabsf(reading.roll) < 0.01f);
    CHECK(feed(&attitude, disconnected, still, &tick, 1).status == ATTITUDE_INVALID);
    CHECK(feed(&attitude, tilted, still, &tick, 1).status == ATTITUDE_CALIBRATING);
    reading = feed(&attitude, tilted, still, &tick, calibration_samples);
    CHECK(reading.status == ATTITUDE_READY && fabsf(reading.pitch) < 0.01f);
    tick += FOOT_SENSOR_READY_TIMEOUT_MS;
    CHECK(feed(&attitude, tilted, still, &tick, 1).status == ATTITUDE_CALIBRATING);
}

static void mounting_orientation(void)
{
    Attitude attitude;
    AttitudeConfig config = { .axes = { 2, -1, 3 }, .reverse_pitch = true,
                              .reverse_roll = true, .alpha = 0.0f };
    CHECK(attitude_init(&attitude, config));
    uint32_t tick = 0;
    CHECK(feed(&attitude, level, still, &tick, FOOT_CALIBRATION_MS / period_ms + 1).status ==
          ATTITUDE_READY);
    const int16_t shifted[] = { 1428, 1428, 16259 };
    AttitudeReading reading = feed(&attitude, shifted, still, &tick, 1);
    CHECK(fabsf(reading.pitch - 5.0f) < 0.1f);
    CHECK(fabsf(reading.roll - 5.0f) < 0.1f);
    config.axes[0] = -2;
    CHECK(!attitude_init(&attitude, config));
    CHECK(feed(&attitude, level, still, &tick, 1).status == ATTITUDE_INVALID);
}

static void arbitrary_neutral(void)
{
    Attitude attitude;
    CHECK(attitude_init(&attitude, defaults));
    uint32_t tick = 0;
    const int16_t hanging[] = { 0, 8192, -14189 };
    const int16_t hanging_roll[] = { 0, 6924, -14849 };
    const uint32_t calibration_samples = FOOT_BENCH_CALIBRATION_MS / period_ms;
    attitude_request_neutral(&attitude);
    CHECK(feed(&attitude, hanging, still, &tick, calibration_samples).status ==
          ATTITUDE_CALIBRATING);
    AttitudeReading reading = feed(&attitude, hanging, still, &tick, 1);
    CHECK(reading.status == ATTITUDE_READY);
    CHECK(fabsf(reading.pitch) < 0.01f && fabsf(reading.roll) < 0.01f);
    reading = feed(&attitude, hanging_roll, still, &tick, 300);
    CHECK(fabsf(reading.pitch) < 0.1f && fabsf(reading.roll - 5.0f) < 0.1f);

    const int16_t vertical[] = { 16384, 0, 0 };
    const int16_t vertical_pitch[] = { 16322, 0, 1428 };
    attitude_request_neutral(&attitude);
    reading = feed(&attitude, vertical, still, &tick, calibration_samples + 1);
    CHECK(reading.status == ATTITUDE_READY);
    CHECK(fabsf(reading.pitch) < 0.01f && fabsf(reading.roll) < 0.01f);
    reading = feed(&attitude, vertical_pitch, still, &tick, 300);
    CHECK(fabsf(reading.pitch - 5.0f) < 0.1f && fabsf(reading.roll) < 0.1f);
}

static void transient_acceleration(void)
{
    Attitude attitude;
    CHECK(attitude_init(&attitude, defaults));
    uint32_t tick = 0;
    CHECK(feed(&attitude, level, still, &tick, FOOT_CALIBRATION_MS / period_ms + 1).status ==
          ATTITUDE_READY);
    const int16_t impulse[] = { 8200, 0, 22700 };
    CHECK(feed(&attitude, impulse, still, &tick, 1).status == ATTITUDE_READY);
    if (FOOT_BENCH_ANY_NEUTRAL) {
        const int16_t strong_impulse[] = { 25000, 25000, 25000 };
        CHECK(feed(&attitude, strong_impulse, still, &tick, 1).status == ATTITUDE_READY);
    }
    CHECK(fabsf(feed(&attitude, level, still, &tick, 1).pitch) < 0.01f);
    CHECK(feed(&attitude, impulse, still, &tick, FOOT_ATTITUDE_GYRO_ONLY_MS / period_ms).status ==
          ATTITUDE_READY);
    AttitudeReading reading = feed(&attitude, impulse, still, &tick, 1);
    CHECK(reading.status == ATTITUDE_INVALID && reading.fault == ATTITUDE_FAULT_ACCEL_TIMEOUT);
    const int16_t clipped[] = { 32767, 0, 0 };
    reading = feed(&attitude, level, clipped, &tick, 1);
    CHECK(reading.status == ATTITUDE_INVALID && reading.fault == ATTITUDE_FAULT_GYRO_SATURATION);
}

int main(void)
{
    boot_bias_and_four_directions();
    manual_level_and_invalid_data();
    mounting_orientation();
    arbitrary_neutral();
    transient_acceleration();
    puts("Attitude tests passed.");
    return EXIT_SUCCESS;
}
