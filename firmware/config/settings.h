#ifndef FOOT_SETTINGS_H
#define FOOT_SETTINGS_H

#define FOOT_HSE_HZ                    8000000U
#define FOOT_SYSCLK_HZ                72000000U
#define FOOT_USB_CLK_HZ               48000000U
#define FOOT_I2C_HZ                     100000U
#define FOOT_I2C_TIMEOUT_MS                  8U
#define FOOT_I2C_RECOVERY_EDGE_MS            1U
#define FOOT_SENSOR_RETRY_MS               250U
#define FOOT_SENSOR_WAKE_MS                 40U
#define FOOT_SENSOR_RESET_MS               100U
#define FOOT_SENSOR_READY_TIMEOUT_MS        30U
#define FOOT_MPU_ADDRESS                  0x68U
#define FOOT_MPU_EXPECTED_WHO_AM_I        0x68U
#define FOOT_MPU_SAMPLE_HZ                  200U
#define FOOT_MPU_DLPF                       0x3U
#define FOOT_MPU_ACCEL_RANGE                0x0U /* AFS_SEL 0: ±2 g */
#define FOOT_MPU_ACCEL_LSB_PER_G        16384.0f
#define FOOT_BENCH_ANY_NEUTRAL                1
#if FOOT_BENCH_ANY_NEUTRAL
#define FOOT_MPU_GYRO_RANGE                 0x3U /* ±2000 degrees/s */
#define FOOT_MPU_GYRO_LSB_PER_DPS          16.4f
#define FOOT_ATTITUDE_GYRO_ONLY_MS           220U
#define FOOT_ATTITUDE_MIN_VALID_G           0.25f
#define FOOT_ATTITUDE_MAX_VALID_G           3.50f
#else
#define FOOT_MPU_GYRO_RANGE                 0x0U /* ±250 degrees/s */
#define FOOT_MPU_GYRO_LSB_PER_DPS         131.0f
#define FOOT_ATTITUDE_GYRO_ONLY_MS           100U
#define FOOT_ATTITUDE_MIN_VALID_G           0.40f
#define FOOT_ATTITUDE_MAX_VALID_G           1.80f
#endif

/* Signed, one-based sensor axes for board forward, left and up. */
#define FOOT_FORWARD_AXIS                   1
#define FOOT_LEFT_AXIS                      2
#define FOOT_UP_AXIS                        3
#define FOOT_REVERSE_PITCH                  0
#define FOOT_REVERSE_ROLL                   0
#define FOOT_FILTER_ALPHA                   0.98f
#define FOOT_CALIBRATION_MS              2000U
#define FOOT_CALIBRATION_MAX_GYRO_DPS       3.0f
#define FOOT_CALIBRATION_MAX_DELTA_G        0.025f
#define FOOT_CALIBRATION_MIN_NORM_G         0.90f
#define FOOT_CALIBRATION_MAX_NORM_G         1.10f
#define FOOT_CALIBRATION_MIN_UP             0.966f /* cos(15 degrees) */
#define FOOT_ATTITUDE_MIN_NORM_G            0.80f
#define FOOT_ATTITUDE_MAX_NORM_G            1.20f
#define FOOT_ATTITUDE_GYRO_SAT_COUNTS      32760
#define FOOT_POSITION_ACCEL_FILTER_SEC     0.015f
#define FOOT_POSITION_MAX_CORRECTION_G     0.45f

#define FOOT_CAPTURE_LEVEL_AT_BOOT           1
#define FOOT_BENCH_CALIBRATION_MS             750U
#define FOOT_BENCH_CALIBRATION_MAX_GYRO_DPS   6.0f
#define FOOT_BENCH_CALIBRATION_MAX_DELTA_G    0.040f
#define FOOT_MOVE_ENGAGE_DEG                3.0f
#define FOOT_MOVE_RELEASE_DEG               1.5f
#define FOOT_MOVE_DIRECTION_HYST_DEG         6.0f
#define FOOT_MOVE_CENTER_MS                 120U
#define FOOT_MOVE_DESIGN_TILT_DEG           10.0f
#define FOOT_MOVE_MAX_VALID_DEG             30.0f
#define FOOT_USB_INTERVAL_MS                  8U
#define FOOT_USB_RECONNECT_MS                30U
#define FOOT_WATCHDOG_RELOAD                749U /* 64x prescaler, ~1.2 s nominal */

#endif
