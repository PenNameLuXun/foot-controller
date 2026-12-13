#include "attitude/attitude.h"
#include "bsp/board.h"
#include "config/config_store.h"
#include "control/movement.h"
#include "drivers/mpu6050.h"
#include "usb/keyboard.h"

#include <string.h>

typedef enum {
    DIAG_BOOT = 0,
    DIAG_CLOCK_FAULT = 1,
    DIAG_PROBING = 2,
    DIAG_SAMPLING = 3,
    DIAG_I2C_FAULT = 4,
    DIAG_WRONG_IDENTITY = 5,
    DIAG_NO_DATA = 6,
    DIAG_USB_FAULT = 7,
    DIAG_WATCHDOG_FAULT = 8,
} DiagState;

/* An even sequence marks a complete snapshot when the SWD host halts the core. */
typedef struct {
    uint32_t sequence;
    uint32_t magic;
    uint32_t state;
    uint32_t tick_ms;
    uint32_t identity;
    uint32_t i2c_error;
    uint32_t sample_count;
    uint32_t fault_count;
    int32_t accel[3];
    int32_t gyro[3];
    uint32_t sysclk_hz;
    uint32_t attitude_status;
    int32_t pitch_mdeg;
    int32_t roll_mdeg;
    uint32_t output_keys;
    uint32_t usb_epoch;
    uint32_t movement_armed;
    uint32_t last_attitude_fault;
    uint32_t gyro_scale_milli;
    uint32_t acknowledged_nonzero;
    uint32_t acknowledged_release;
} Diagnostics;

_Static_assert(sizeof(Diagnostics) == 25 * sizeof(uint32_t), "Update SWD reader");
volatile Diagnostics foot_diagnostics;
volatile uint32_t foot_request_level;
static Movement movement;
static uint32_t usb_epoch;
static Attitude attitude;
static FootConfiguration config;
static FootConfiguration saved_config;
static bool has_saved_config;
static bool monitor_only;
static bool save_pending;
static bool record_zero;
static uint32_t save_started_ms;
static uint8_t sequence;
static uint8_t command;
static uint8_t command_status;

static void set_sensor_position(FootSensorPosition position)
{
    attitude_set_sensor_offset(&attitude, position.forward_percent * position.forward_radius_mm * 0.00001f,
                               position.left_percent * position.left_radius_mm * 0.00001f);
}

static void reset_attitude(void)
{
    const FootProfile *p = &config.profile;
    attitude_init(&attitude, (AttitudeConfig) {
        .axes = { p->axes[0], p->axes[1], p->axes[2] },
        .alpha = p->alpha * 0.0001f,
        .reverse_pitch = (p->inversion & 1) != 0,
        .reverse_roll = (p->inversion & 2) != 0,
    });
    set_sensor_position(p->sensor_position);
    if (config.zero[0] || config.zero[1] || config.zero[2]) {
        attitude_restore_reference(&attitude, config.zero);
    } else if (FOOT_CAPTURE_LEVEL_AT_BOOT) {
        if (FOOT_BENCH_ANY_NEUTRAL) {
            attitude_request_neutral(&attitude);
        } else {
            attitude_request_level(&attitude);
        }
    }
}

static void publish_config(DiagState state, const MpuSample *sample, AttitudeReading angles)
{
    uint8_t report[FOOT_REPORT_LEN] = { FOOT_REPORT_ID, FOOT_PROTOCOL_VERSION };
    report[FOOT_R_SEQUENCE] = sequence;
    report[FOOT_R_STATUS] = command_status;
    report[FOOT_R_ACK_COMMAND] = command;
    report[FOOT_R_CAPABILITIES] = FOOT_CAP_ROTATION | FOOT_CAP_SENSOR_POSITION | FOOT_CAP_SENSOR_SHAPE;
    report[FOOT_R_FLAGS] =
        (angles.status == ATTITUDE_READY ? FOOT_STATUS_READY : 0) |
        (angles.status == ATTITUDE_CALIBRATING ? FOOT_STATUS_CALIBRATING : 0) |
        (movement.armed ? FOOT_STATUS_ARMED : 0) |
        (monitor_only ? FOOT_STATUS_MONITOR : 0) |
        (config.profile.output_enabled ? FOOT_STATUS_OUTPUT_ENABLED : 0) |
        (has_saved_config ? FOOT_STATUS_FLASH_SAVED : 0) |
        (!foot_config_equal(&config, &saved_config) ? FOOT_STATUS_DIRTY : 0);
    report[FOOT_R_KEYS] = movement.keys;
    report[FOOT_R_FAULT] = state >= DIAG_I2C_FAULT ? (uint8_t)state : (uint8_t)(angles.fault << 4);
    foot_write32(report + FOOT_R_TICK, HAL_GetTick());
    foot_write16(report + FOOT_R_PITCH, (uint16_t)(int16_t)(angles.pitch * 100.0f));
    foot_write16(report + FOOT_R_ROLL, (uint16_t)(int16_t)(angles.roll * 100.0f));
    foot_write16(report + FOOT_R_GYRO_SCALE, (uint16_t)(FOOT_MPU_GYRO_LSB_PER_DPS * 10));
    if (sample != NULL) {
        for (unsigned i = 0; i < 3; ++i) {
            foot_write16(report + FOOT_R_ACCEL + 2 * i, (uint16_t)sample->accel[i]);
            foot_write16(report + FOOT_R_GYRO + 2 * i, (uint16_t)sample->gyro[i]);
        }
    }
    foot_profile_to_report(&config.profile, report);
    config_usb_publish(report);
}

static void process_configuration(void)
{
    if (save_pending) {
        if (keyboard_all_up()) {
            bool saved = foot_config_save(&config);
            command_status = saved ? FOOT_RESULT_OK : FOOT_RESULT_FLASH_ERROR;
            if (saved) {
                saved_config = config;
                has_saved_config = true;
            }
            save_pending = false;
        } else if (HAL_GetTick() - save_started_ms > 1000U) {
            save_pending = false;
            command_status = FOOT_RESULT_FLASH_ERROR;
        }
        return;
    }

    uint8_t report[FOOT_REPORT_LEN];
    if (!config_usb_take(report) || report[FOOT_R_ID] != FOOT_REPORT_ID ||
        report[FOOT_R_VERSION] != FOOT_PROTOCOL_VERSION || report[FOOT_R_SEQUENCE] == 0) {
        return;
    }
    if (sequence == report[FOOT_R_SEQUENCE] && command == report[FOOT_R_COMMAND]) {
        return;
    }
    sequence = report[FOOT_R_SEQUENCE];
    command = report[FOOT_R_COMMAND];
    command_status = FOOT_RESULT_OK;

    switch (command) {
    case FOOT_CMD_APPLY: {
        FootProfile next = foot_profile_from_report(report);
        if (!(report[FOOT_R_CAPABILITIES] & FOOT_CAP_SENSOR_SHAPE) &&
            !foot_position_legacy_compatible(config.profile.sensor_position)) {
            next.sensor_position = config.profile.sensor_position;
        }
        if (!foot_profile_valid(&next)) {
            command_status = FOOT_RESULT_BAD_CONFIG;
            break;
        }
        bool changed_axes = memcmp(config.profile.axes, next.axes, sizeof(next.axes)) != 0;
        config.profile = next;
        if (changed_axes) {
            memset(config.zero, 0, sizeof(config.zero));
            record_zero = false;
            reset_attitude();
        } else {
            attitude.config.alpha = next.alpha * 0.0001f;
            attitude.config.reverse_pitch = (next.inversion & 1) != 0;
            attitude.config.reverse_roll = (next.inversion & 2) != 0;
            set_sensor_position(next.sensor_position);
        }
        movement = (Movement){ 0 };
        break;
    }
    case FOOT_CMD_SAVE:
        if (record_zero) {
            command_status = FOOT_RESULT_BUSY;
            break;
        }
        movement = (Movement){ 0 };
        save_pending = true;
        save_started_ms = HAL_GetTick();
        command_status = FOOT_RESULT_BUSY;
        break;
    case FOOT_CMD_DEFAULTS:
        config = (FootConfiguration){ .profile = foot_profile_default() };
        record_zero = false;
        reset_attitude();
        movement = (Movement){ 0 };
        break;
    case FOOT_CMD_LEVEL:
    case FOOT_CMD_NEUTRAL:
        if (command == FOOT_CMD_LEVEL) {
            attitude_request_level(&attitude);
        } else {
            attitude_request_neutral(&attitude);
        }
        record_zero = true;
        movement = (Movement){ 0 };
        break;
    case FOOT_CMD_MONITOR:
        monitor_only = (report[FOOT_R_FLAGS] & FOOT_STATUS_MONITOR) != 0;
        movement = (Movement){ 0 };
        break;
    default:
        command_status = FOOT_RESULT_BAD_COMMAND;
        break;
    }
    keyboard_service(0, usb_epoch, config.profile.keys);
}

static void publish(DiagState state, uint8_t identity, uint32_t i2c_error,
                    const MpuSample *sample, AttitudeReading angles)
{
    uint32_t nonzero, releases;
    keyboard_report_counts(&nonzero, &releases);
    ++foot_diagnostics.sequence;
    __DMB();
    foot_diagnostics.magic = 0x464F4F34U;
    foot_diagnostics.state = state;
    foot_diagnostics.tick_ms = HAL_GetTick();
    foot_diagnostics.identity = identity;
    foot_diagnostics.i2c_error = i2c_error;
    foot_diagnostics.sysclk_hz = SystemCoreClock;
    foot_diagnostics.attitude_status = angles.status;
    foot_diagnostics.pitch_mdeg = (int32_t)(angles.pitch * 1000.0f);
    foot_diagnostics.roll_mdeg = (int32_t)(angles.roll * 1000.0f);
    foot_diagnostics.output_keys = movement.keys;
    foot_diagnostics.usb_epoch = usb_epoch;
    foot_diagnostics.movement_armed = movement.armed;
    if (angles.fault != ATTITUDE_FAULT_NONE) {
        foot_diagnostics.last_attitude_fault = angles.fault;
    }
    foot_diagnostics.gyro_scale_milli = (uint32_t)(FOOT_MPU_GYRO_LSB_PER_DPS * 1000.0f);
    foot_diagnostics.acknowledged_nonzero = nonzero;
    foot_diagnostics.acknowledged_release = releases;
    if (sample != NULL) {
        ++foot_diagnostics.sample_count;
    }
    if (state == DIAG_CLOCK_FAULT || state >= DIAG_I2C_FAULT) {
        ++foot_diagnostics.fault_count;
    }
    for (unsigned i = 0; i < 3; ++i) {
        foot_diagnostics.accel[i] = sample != NULL ? sample->accel[i] : 0;
        foot_diagnostics.gyro[i] = sample != NULL ? sample->gyro[i] : 0;
    }
    __DMB();
    ++foot_diagnostics.sequence;
    publish_config(state, sample, angles);
}

static void update_movement(AttitudeReading reading, uint32_t now)
{
    uint32_t current_epoch = keyboard_epoch();
    if (current_epoch != usb_epoch) {
        movement = (Movement){ 0 };
        usb_epoch = current_epoch;
    }
    bool enabled = usb_epoch != 0 && config.profile.output_enabled && !monitor_only && !save_pending;
    movement_update(&movement, reading, enabled, now, &config.profile);
    board_ready_led(movement.armed);
    keyboard_service(movement.keys, usb_epoch, config.profile.keys);
}

int main(void)
{
    const AttitudeReading invalid = { .status = ATTITUDE_INVALID };
    if (HAL_Init() != HAL_OK || board_clock_init() != HAL_OK) {
        publish(DIAG_CLOCK_FAULT, 0, 0, NULL, invalid);
        for (;;) {
            __WFI();
        }
    }

    board_ready_led_init();
    config.profile = foot_profile_default();
    has_saved_config = foot_config_load(&saved_config);
    if (has_saved_config) {
        config = saved_config;
    } else {
        saved_config = config;
    }
    reset_attitude();
    IWDG_HandleTypeDef watchdog = {
        .Instance = IWDG,
        .Init = {
            .Prescaler = IWDG_PRESCALER_64,
            .Reload = FOOT_WATCHDOG_RELOAD,
        },
    };
    if (HAL_IWDG_Init(&watchdog) != HAL_OK) {
        publish(DIAG_WATCHDOG_FAULT, 0, 0, NULL, invalid);
        for (;;) {
            __WFI();
        }
    }
    if (!keyboard_start()) {
        publish(DIAG_USB_FAULT, 0, 0, NULL, invalid);
        for (;;) {
            __WFI();
        }
    }

    I2C_HandleTypeDef bus;
    for (;;) {
        HAL_IWDG_Refresh(&watchdog);
        attitude_restart(&attitude);
        update_movement(invalid, HAL_GetTick());
        uint8_t identity = 0;
        publish(DIAG_PROBING, identity, 0, NULL, invalid);
        MpuResult result = MPU_BUS_ERROR;
        if (board_i2c_init(&bus) == HAL_OK) {
            result = mpu_start(&bus, &identity);
        }

        DiagState fault = DIAG_I2C_FAULT;
        if (result == MPU_BAD_IDENTITY) {
            fault = DIAG_WRONG_IDENTITY;
        } else if (result == MPU_OK) {
            uint32_t last_sample_ms = HAL_GetTick();
            for (;;) {
                process_configuration();
                MpuSample sample;
                result = mpu_poll(&bus, &sample);
                if (result == MPU_BUS_ERROR) {
                    break;
                }
                uint32_t now = HAL_GetTick();
                if (result == MPU_OK) {
                    last_sample_ms = now;
                    if (foot_request_level != 0) {
                        foot_request_level = 0;
                        attitude_request_level(&attitude);
                        record_zero = true;
                    }
                    AttitudeReading reading = attitude_update(&attitude, sample.accel,
                                                             sample.gyro, now);
                    if (record_zero && reading.status == ATTITUDE_READY) {
                        for (unsigned axis = 0; axis < 3; ++axis) {
                            config.zero[axis] = (int16_t)(attitude.reference[2][axis] * 16384.0f);
                        }
                        record_zero = false;
                    }
                    update_movement(reading, now);
                    publish(DIAG_SAMPLING, identity, 0, &sample, reading);
                } else if (now - last_sample_ms >= FOOT_SENSOR_READY_TIMEOUT_MS) {
                    fault = DIAG_NO_DATA;
                    break;
                }
                keyboard_service(movement.keys, usb_epoch, config.profile.keys);
                HAL_IWDG_Refresh(&watchdog);
                __WFI();
            }
        }
        update_movement(invalid, HAL_GetTick());
        publish(fault, identity, HAL_I2C_GetError(&bus), NULL, invalid);
        uint32_t failed_ms = HAL_GetTick();
        while (HAL_GetTick() - failed_ms < FOOT_SENSOR_RETRY_MS) {
            process_configuration();
            keyboard_service(0, 0, config.profile.keys);
            publish_config(fault, NULL, invalid);
            HAL_IWDG_Refresh(&watchdog);
            __WFI();
        }
    }
}
