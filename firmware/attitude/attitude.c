#include "attitude.h"
#include "settings.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static const float degrees_per_radian = 57.2957795f;

static float norm_squared(const float vector[3])
{
    return vector[0] * vector[0] + vector[1] * vector[1] + vector[2] * vector[2];
}

static float dot(const float first[3], const float second[3])
{
    return first[0] * second[0] + first[1] * second[1] + first[2] * second[2];
}

static void cross(const float first[3], const float second[3], float output[3])
{
    output[0] = first[1] * second[2] - first[2] * second[1];
    output[1] = first[2] * second[0] - first[0] * second[2];
    output[2] = first[0] * second[1] - first[1] * second[0];
}

static void normalize(float vector[3])
{
    float magnitude = sqrtf(norm_squared(vector));
    for (unsigned axis = 0; axis < 3; ++axis) {
        vector[axis] /= magnitude;
    }
}

static void apply_orientation(const int16_t raw[3], const int8_t axes[3],
                              float scale, float output[3])
{
    for (unsigned axis = 0; axis < 3; ++axis) {
        int input = axes[axis];
        float value = raw[abs(input) - 1] / scale;
        output[axis] = input > 0 ? value : -value;
    }
}

bool attitude_init(Attitude *attitude, AttitudeConfig config)
{
    *attitude = (Attitude){
        .config = config,
        .reference = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } },
    };
    if (!isfinite(config.alpha) || config.alpha < 0.0f || config.alpha >= 1.0f) {
        return false;
    }

    int determinant = 1;
    for (unsigned axis = 0; axis < 3; ++axis) {
        int current = abs(config.axes[axis]);
        if (current < 1 || current > 3) {
            return false;
        }
        if (config.axes[axis] < 0) {
            determinant = -determinant;
        }
        for (unsigned previous = 0; previous < axis; ++previous) {
            int preceding = abs(config.axes[previous]);
            if (preceding == current) {
                return false;
            }
            if (preceding > current) {
                determinant = -determinant;
            }
        }
    }
    attitude->configured = determinant == 1;
    return attitude->configured;
}

void attitude_restart(Attitude *attitude)
{
    attitude->estimating = false;
    attitude->stationary_samples = 0;
    attitude->have_previous_gyro = false;
}

void attitude_set_sensor_offset(Attitude *attitude, float forward_m, float left_m)
{
    if (attitude->sensor_offset_m[0] == forward_m && attitude->sensor_offset_m[1] == left_m) {
        return;
    }
    attitude->sensor_offset_m[0] = forward_m;
    attitude->sensor_offset_m[1] = left_m;
    attitude_restart(attitude);
}

void attitude_request_level(Attitude *attitude)
{
    attitude_restart(attitude);
    attitude->pending_reference = ATTITUDE_LEVEL_REFERENCE;
}

void attitude_request_neutral(Attitude *attitude)
{
    attitude_restart(attitude);
    attitude->pending_reference = ATTITUDE_ANY_REFERENCE;
}

static void set_reference(Attitude *attitude, const float up[3])
{
    float (*basis)[3] = attitude->reference;
    memcpy(basis[2], up, sizeof(basis[2]));
    normalize(basis[2]);
    /* Preserve the forward axis unless it is nearly vertical, then preserve left. */
    unsigned axis = fabsf(basis[2][0]) < 0.8f ? 0 : 1;
    for (unsigned i = 0; i < 3; ++i) {
        basis[axis][i] = (i == axis ? 1.0f : 0.0f) - basis[2][axis] * basis[2][i];
    }
    normalize(basis[axis]);
    if (axis == 0) {
        cross(basis[2], basis[0], basis[1]);
    } else {
        cross(basis[1], basis[2], basis[0]);
    }
}

void attitude_restore_reference(Attitude *attitude, const int16_t zero[3])
{
    const float up[3] = { zero[0], zero[1], zero[2] };
    if (norm_squared(up) > 0.0f) {
        set_reference(attitude, up);
    }
}

static AttitudeReading angles(const float gravity[3])
{
    return (AttitudeReading) {
        .pitch = atan2f(-gravity[0], sqrtf(gravity[1] * gravity[1] +
                                        gravity[2] * gravity[2])) * degrees_per_radian,
        .roll = atan2f(gravity[1], gravity[2]) * degrees_per_radian,
        .status = ATTITUDE_READY,
    };
}

static void calibrate(Attitude *attitude, const float accel[3], const float gyro[3],
                      float accel_norm, uint32_t now_ms)
{
    float delta[3];
    for (unsigned axis = 0; axis < 3; ++axis) {
        delta[axis] = accel[axis] - attitude->anchor[axis];
    }

    bool bench = attitude->pending_reference == ATTITUDE_ANY_REFERENCE;
    float max_gyro = bench ? FOOT_BENCH_CALIBRATION_MAX_GYRO_DPS : FOOT_CALIBRATION_MAX_GYRO_DPS;
    float max_delta = bench ? FOOT_BENCH_CALIBRATION_MAX_DELTA_G : FOOT_CALIBRATION_MAX_DELTA_G;
    uint32_t duration_ms = bench ? FOOT_BENCH_CALIBRATION_MS : FOOT_CALIBRATION_MS;
    if (norm_squared(gyro) > max_gyro * max_gyro ||
        accel_norm < FOOT_CALIBRATION_MIN_NORM_G ||
        accel_norm > FOOT_CALIBRATION_MAX_NORM_G ||
        (attitude->pending_reference == ATTITUDE_LEVEL_REFERENCE &&
         accel[2] / accel_norm < FOOT_CALIBRATION_MIN_UP)) {
        attitude->stationary_samples = 0;
        return;
    }

    if (attitude->stationary_samples == 0 || norm_squared(delta) > max_delta * max_delta) {
        attitude->stationary_since_ms = now_ms;
        attitude->stationary_samples = 0;
        memcpy(attitude->anchor, accel, sizeof(attitude->anchor));
        memset(attitude->accel_sum, 0, sizeof(attitude->accel_sum));
        memset(attitude->gyro_sum, 0, sizeof(attitude->gyro_sum));
    }
    for (unsigned axis = 0; axis < 3; ++axis) {
        attitude->accel_sum[axis] += accel[axis];
        attitude->gyro_sum[axis] += gyro[axis];
    }
    ++attitude->stationary_samples;
    if (now_ms - attitude->stationary_since_ms < duration_ms) {
        return;
    }
    for (unsigned axis = 0; axis < 3; ++axis) {
        attitude->gravity[axis] = attitude->accel_sum[axis];
        attitude->gyro_bias[axis] = attitude->gyro_sum[axis] / attitude->stationary_samples;
    }
    normalize(attitude->gravity);
    if (attitude->pending_reference != ATTITUDE_KEEP_REFERENCE) {
        set_reference(attitude, attitude->gravity);
        attitude->pending_reference = ATTITUDE_KEEP_REFERENCE;
    }
    attitude->last_gravity_ms = now_ms;
    attitude->estimating = true;
}

static bool correct_sensor_offset(Attitude *attitude, float accel[3], const float gyro[3], float dt)
{
    const float *offset = attitude->sensor_offset_m;
    if (offset[0] == 0.0f && offset[1] == 0.0f) {
        return true;
    }
    if (!attitude->have_previous_gyro) {
        memcpy(attitude->previous_gyro_rad, gyro, sizeof(attitude->previous_gyro_rad));
        memset(attitude->angular_accel, 0, sizeof(attitude->angular_accel));
        attitude->have_previous_gyro = true;
        return false;
    }
    if (dt <= 0.0f) {
        return false;
    }
    const float gain = dt / (FOOT_POSITION_ACCEL_FILTER_SEC + dt);
    for (unsigned axis = 0; axis < 3; ++axis) {
        const float derivative = (gyro[axis] - attitude->previous_gyro_rad[axis]) / dt;
        attitude->angular_accel[axis] += gain * (derivative - attitude->angular_accel[axis]);
        attitude->previous_gyro_rad[axis] = gyro[axis];
    }
    float tangential[3], omega_cross_r[3], centripetal[3], correction_g[3];
    cross(attitude->angular_accel, offset, tangential);
    cross(gyro, offset, omega_cross_r);
    cross(gyro, omega_cross_r, centripetal);
    for (unsigned axis = 0; axis < 3; ++axis) {
        correction_g[axis] = (tangential[axis] + centripetal[axis]) / 9.80665f;
    }
    if (norm_squared(correction_g) > FOOT_POSITION_MAX_CORRECTION_G * FOOT_POSITION_MAX_CORRECTION_G) {
        return false;
    }
    for (unsigned axis = 0; axis < 3; ++axis) {
        accel[axis] -= correction_g[axis];
    }
    return true;
}

static void filter(Attitude *attitude, float accel[3], const float gyro[3], float dt,
                   bool use_accel)
{
    const float *g = attitude->gravity;
    /* The gravity reference rotates opposite to the sensor's angular velocity. */
    float prediction[3] = {
        g[0] + (g[1] * gyro[2] - g[2] * gyro[1]) * dt,
        g[1] + (g[2] * gyro[0] - g[0] * gyro[2]) * dt,
        g[2] + (g[0] * gyro[1] - g[1] * gyro[0]) * dt,
    };
    normalize(prediction);
    if (!use_accel) {
        memcpy(attitude->gravity, prediction, sizeof(attitude->gravity));
        return;
    }
    normalize(accel);
    float alpha = attitude->config.alpha;
    for (unsigned axis = 0; axis < 3; ++axis) {
        attitude->gravity[axis] = alpha * prediction[axis] + (1.0f - alpha) * accel[axis];
    }
    if (norm_squared(attitude->gravity) < 1e-6f) {
        memcpy(attitude->gravity, accel, sizeof(attitude->gravity));
    } else {
        normalize(attitude->gravity);
    }
}

static AttitudeReading invalidate(Attitude *attitude, unsigned fault)
{
    attitude_restart(attitude);
    return (AttitudeReading){ .status = ATTITUDE_INVALID, .fault = fault };
}

AttitudeReading attitude_update(Attitude *attitude, const int16_t accel_counts[3],
                                const int16_t gyro_counts[3], uint32_t now_ms)
{
    uint32_t dt_ms = now_ms - attitude->previous_ms;
    attitude->previous_ms = now_ms;
    if (!attitude->configured) {
        return invalidate(attitude, ATTITUDE_FAULT_CONFIG);
    }
    if (dt_ms > FOOT_SENSOR_READY_TIMEOUT_MS) {
        attitude_restart(attitude);
    }

    float accel[3], gyro[3];
    for (unsigned axis = 0; axis < 3; ++axis) {
        if (abs(gyro_counts[axis]) >= FOOT_ATTITUDE_GYRO_SAT_COUNTS) {
            return invalidate(attitude, ATTITUDE_FAULT_GYRO_SATURATION);
        }
    }
    apply_orientation(accel_counts, attitude->config.axes, FOOT_MPU_ACCEL_LSB_PER_G, accel);
    apply_orientation(gyro_counts, attitude->config.axes, FOOT_MPU_GYRO_LSB_PER_DPS, gyro);
    float magnitude = sqrtf(norm_squared(accel));
    if (magnitude < FOOT_ATTITUDE_MIN_VALID_G) {
        return invalidate(attitude, ATTITUDE_FAULT_ACCEL_LOW);
    }
    if (magnitude > FOOT_ATTITUDE_MAX_VALID_G) {
        return invalidate(attitude, ATTITUDE_FAULT_ACCEL_HIGH);
    }

    if (attitude->estimating) {
        const float dt = dt_ms * 0.001f;
        for (unsigned axis = 0; axis < 3; ++axis) {
            gyro[axis] = (gyro[axis] - attitude->gyro_bias[axis]) / degrees_per_radian;
        }
        const bool trustworthy = correct_sensor_offset(attitude, accel, gyro, dt);
        const float corrected_norm = norm_squared(accel);
        bool use_accel = trustworthy && corrected_norm >= FOOT_ATTITUDE_MIN_NORM_G * FOOT_ATTITUDE_MIN_NORM_G &&
                         corrected_norm <= FOOT_ATTITUDE_MAX_NORM_G * FOOT_ATTITUDE_MAX_NORM_G;
        if (use_accel) {
            attitude->last_gravity_ms = now_ms;
        } else if (now_ms - attitude->last_gravity_ms > FOOT_ATTITUDE_GYRO_ONLY_MS) {
            return invalidate(attitude, ATTITUDE_FAULT_ACCEL_TIMEOUT);
        }
        filter(attitude, accel, gyro, dt, use_accel);
    } else {
        calibrate(attitude, accel, gyro, magnitude, now_ms);
        if (!attitude->estimating) {
            return (AttitudeReading){ .status = ATTITUDE_CALIBRATING };
        }
    }

    float relative_gravity[3];
    for (unsigned axis = 0; axis < 3; ++axis) {
        relative_gravity[axis] = dot(attitude->gravity, attitude->reference[axis]);
    }
    AttitudeReading reading = angles(relative_gravity);
    reading.pitch *= attitude->config.reverse_pitch ? -1.0f : 1.0f;
    reading.roll *= attitude->config.reverse_roll ? -1.0f : 1.0f;
    return reading;
}
