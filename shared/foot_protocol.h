#ifndef FOOT_PROTOCOL_H
#define FOOT_PROTOCOL_H

#include <stdint.h>

enum {
    FOOT_USB_VID = 0x0483, FOOT_USB_PID = 0x5711,
    FOOT_HID_USAGE_PAGE = 0xff60, FOOT_HID_USAGE = 0x01,
    FOOT_REPORT_LEN = 64, FOOT_REPORT_ID = 1, FOOT_PROTOCOL_VERSION = 1,
    FOOT_R_ID = 0, FOOT_R_VERSION = 1, FOOT_R_COMMAND = 2, FOOT_R_SEQUENCE = 3,
    FOOT_R_FLAGS = 4, FOOT_R_KEYS = 5, FOOT_R_FAULT = 6, FOOT_R_STATUS = 7,
    FOOT_R_TICK = 8, FOOT_R_PITCH = 12, FOOT_R_ROLL = 14, FOOT_R_ACCEL = 16,
    FOOT_R_GYRO = 22, FOOT_R_GYRO_SCALE = 28, FOOT_R_CONFIG = 30,
    FOOT_R_ACK_COMMAND = 51, FOOT_R_CAPABILITIES = 52, FOOT_R_CONFIG_EXT = 53,
    FOOT_CONFIG_LEGACY_LEN = 21, FOOT_CONFIG_LEN = 28,
};

enum { FOOT_CAP_ROTATION = 1, FOOT_CAP_SENSOR_POSITION = 2, FOOT_CAP_SENSOR_SHAPE = 4 };
enum { FOOT_POSITION_MIN_DIAMETER_CM = 10, FOOT_POSITION_MAX_DIAMETER_CM = 150 };
enum { FOOT_POSITION_MIN_RADIUS_MM = 5, FOOT_POSITION_MAX_RADIUS_MM = 750 };

enum {
    FOOT_CMD_APPLY = 1, FOOT_CMD_SAVE, FOOT_CMD_DEFAULTS, FOOT_CMD_LEVEL,
    FOOT_CMD_MONITOR, FOOT_CMD_NEUTRAL,
    FOOT_RESULT_OK = 0, FOOT_RESULT_BAD_CONFIG, FOOT_RESULT_BAD_COMMAND,
    FOOT_RESULT_FLASH_ERROR, FOOT_RESULT_BUSY,
};

enum {
    FOOT_STATUS_READY = 1, FOOT_STATUS_CALIBRATING = 2, FOOT_STATUS_ARMED = 4,
    FOOT_STATUS_MONITOR = 8, FOOT_STATUS_DIRTY = 16, FOOT_STATUS_FLASH_SAVED = 32,
    FOOT_STATUS_OUTPUT_ENABLED = 64,
};

/* All multibyte fields on USB and Flash are little-endian. Angles use 0.01 degrees. */
static inline uint16_t foot_read16(const uint8_t *data)
{
    return (uint16_t)(data[0] | (uint16_t)data[1] << 8);
}

static inline uint32_t foot_read32(const uint8_t *data)
{
    return foot_read16(data) | (uint32_t)foot_read16(data + 2) << 16;
}

static inline void foot_write16(uint8_t *data, uint16_t value)
{
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8);
}

static inline void foot_write32(uint8_t *data, uint32_t value)
{
    foot_write16(data, (uint16_t)value);
    foot_write16(data + 2, (uint16_t)(value >> 16));
}

#endif
