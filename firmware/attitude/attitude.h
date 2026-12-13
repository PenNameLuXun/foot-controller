#ifndef FOOT_ATTITUDE_H
#define FOOT_ATTITUDE_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int8_t axes[3];
    bool reverse_pitch;
    bool reverse_roll;
    float alpha;
} AttitudeConfig;

typedef enum {
    ATTITUDE_INVALID = 0,
    ATTITUDE_CALIBRATING = 1,
    ATTITUDE_READY = 2,
} AttitudeStatus;

typedef struct {
    float pitch;
    float roll;
    AttitudeStatus status;
    unsigned fault;
} AttitudeReading;

enum {
    ATTITUDE_FAULT_NONE,
    ATTITUDE_FAULT_CONFIG,
    ATTITUDE_FAULT_GYRO_SATURATION,
    ATTITUDE_FAULT_ACCEL_LOW,
    ATTITUDE_FAULT_ACCEL_TIMEOUT,
    ATTITUDE_FAULT_ACCEL_HIGH,
};

typedef enum {
    ATTITUDE_KEEP_REFERENCE,
    ATTITUDE_LEVEL_REFERENCE,
    ATTITUDE_ANY_REFERENCE,
} AttitudeReference;

typedef struct {
    AttitudeConfig config;
    bool configured;
    bool estimating;
    AttitudeReference pending_reference;
    uint32_t previous_ms;
    uint32_t last_gravity_ms;
    uint32_t stationary_since_ms;
    uint32_t stationary_samples;
    float anchor[3];
    float gravity[3];
    float accel_sum[3];
    float gyro_sum[3];
    float gyro_bias[3];
    bool have_previous_gyro;
    float sensor_offset_m[3];
    float previous_gyro_rad[3];
    float angular_accel[3];
    float reference[3][3];
} Attitude;

bool attitude_init(Attitude *attitude, AttitudeConfig config);
void attitude_restart(Attitude *attitude);
void attitude_set_sensor_offset(Attitude *attitude, float forward_m, float left_m);
void attitude_request_level(Attitude *attitude);
void attitude_request_neutral(Attitude *attitude);
void attitude_restore_reference(Attitude *attitude, const int16_t zero[3]);
AttitudeReading attitude_update(Attitude *attitude, const int16_t accel_counts[3],
                                const int16_t gyro_counts[3], uint32_t now_ms);

#endif
