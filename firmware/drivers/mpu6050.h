#ifndef FOOT_MPU6050_H
#define FOOT_MPU6050_H

#include "stm32f1xx_hal.h"

typedef struct {
    int16_t accel[3];
    int16_t gyro[3];
} MpuSample;

typedef enum {
    MPU_OK,
    MPU_BUS_ERROR,
    MPU_BAD_IDENTITY,
    MPU_NOT_READY,
} MpuResult;

MpuResult mpu_start(I2C_HandleTypeDef *bus, uint8_t *identity);
MpuResult mpu_poll(I2C_HandleTypeDef *bus, MpuSample *sample);

#endif
