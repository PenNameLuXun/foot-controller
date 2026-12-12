#ifndef FOOT_BOARD_H
#define FOOT_BOARD_H

#include <stdbool.h>
#include "stm32f1xx_hal.h"

HAL_StatusTypeDef board_clock_init(void);
HAL_StatusTypeDef board_i2c_init(I2C_HandleTypeDef *bus);
void board_ready_led_init(void);
void board_ready_led(bool ready);

#endif
