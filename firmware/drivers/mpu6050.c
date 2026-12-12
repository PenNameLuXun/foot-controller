#include "mpu6050.h"

enum {
    REG_SAMPLE_RATE_DIV = 0x19,
    REG_INT_ENABLE = 0x38,
    REG_INT_STATUS = 0x3A,
    REG_ACCEL_XOUT_H = 0x3B,
    REG_POWER_MGMT_1 = 0x6B,
    REG_WHO_AM_I = 0x75,
    POWER_RESET = 0x80,
    CLOCK_PLL_X_GYRO = 0x01,
    DATA_READY = 0x01,
    FILTERED_OUTPUT_HZ = 1000,
};

_Static_assert(FOOT_MPU_DLPF >= 1 && FOOT_MPU_DLPF <= 6,
               "The configured sample rate assumes the 1 kHz filtered output");
_Static_assert(FILTERED_OUTPUT_HZ % FOOT_MPU_SAMPLE_HZ == 0 &&
               FILTERED_OUTPUT_HZ / FOOT_MPU_SAMPLE_HZ <= 256,
               "Sample rate must be representable by the MPU6050 divider");

static HAL_StatusTypeDef read_registers(I2C_HandleTypeDef *bus, uint8_t reg,
                                        uint8_t *data, uint16_t size)
{
    return HAL_I2C_Mem_Read(bus, FOOT_MPU_ADDRESS << 1, reg, I2C_MEMADD_SIZE_8BIT,
                           data, size, FOOT_I2C_TIMEOUT_MS);
}

static HAL_StatusTypeDef write_registers(I2C_HandleTypeDef *bus, uint8_t reg,
                                         uint8_t *data, uint16_t size)
{
    return HAL_I2C_Mem_Write(bus, FOOT_MPU_ADDRESS << 1, reg, I2C_MEMADD_SIZE_8BIT,
                            data, size, FOOT_I2C_TIMEOUT_MS);
}

MpuResult mpu_start(I2C_HandleTypeDef *bus, uint8_t *identity)
{
    *identity = 0;
    if (read_registers(bus, REG_WHO_AM_I, identity, 1) != HAL_OK) {
        return MPU_BUS_ERROR;
    }
    if (*identity != FOOT_MPU_EXPECTED_WHO_AM_I) {
        return MPU_BAD_IDENTITY;
    }

    uint8_t power = POWER_RESET;
    if (write_registers(bus, REG_POWER_MGMT_1, &power, 1) != HAL_OK) {
        return MPU_BUS_ERROR;
    }
    HAL_Delay(FOOT_SENSOR_RESET_MS);

    power = CLOCK_PLL_X_GYRO;
    if (write_registers(bus, REG_POWER_MGMT_1, &power, 1) != HAL_OK) {
        return MPU_BUS_ERROR;
    }
    HAL_Delay(FOOT_SENSOR_WAKE_MS);

    uint8_t config[] = {
        FILTERED_OUTPUT_HZ / FOOT_MPU_SAMPLE_HZ - 1U,
        FOOT_MPU_DLPF,
        FOOT_MPU_GYRO_RANGE << 3,
        FOOT_MPU_ACCEL_RANGE << 3,
    };
    if (write_registers(bus, REG_SAMPLE_RATE_DIV, config, sizeof(config)) != HAL_OK) {
        return MPU_BUS_ERROR;
    }

    uint8_t interrupt = DATA_READY;
    return write_registers(bus, REG_INT_ENABLE, &interrupt, 1) == HAL_OK
        ? MPU_OK : MPU_BUS_ERROR;
}

static int16_t decode_axis(const uint8_t *data)
{
    int32_t value = ((int32_t)data[0] << 8) | data[1];
    return (int16_t)(value < 32768 ? value : value - 65536);
}

MpuResult mpu_poll(I2C_HandleTypeDef *bus, MpuSample *sample)
{
    uint8_t status;
    if (read_registers(bus, REG_INT_STATUS, &status, 1) != HAL_OK) {
        return MPU_BUS_ERROR;
    }
    if ((status & DATA_READY) == 0) {
        return MPU_NOT_READY;
    }

    /* The contiguous snapshot includes two temperature bytes at offsets 6 and 7. */
    uint8_t data[14];
    if (read_registers(bus, REG_ACCEL_XOUT_H, data, sizeof(data)) != HAL_OK) {
        return MPU_BUS_ERROR;
    }
    for (unsigned i = 0; i < 3; ++i) {
        sample->accel[i] = decode_axis(&data[2 * i]);
        sample->gyro[i] = decode_axis(&data[8 + 2 * i]);
    }
    return MPU_OK;
}
