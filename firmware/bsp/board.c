#include "board.h"

HAL_StatusTypeDef board_clock_init(void)
{
    _Static_assert(FOOT_SYSCLK_HZ == FOOT_HSE_HZ * 9U, "Update PLL settings");
    RCC_OscInitTypeDef oscillator = {
        .OscillatorType = RCC_OSCILLATORTYPE_HSE,
        .HSEState = RCC_HSE_ON,
        .PLL = {
            .PLLState = RCC_PLL_ON,
            .PLLSource = RCC_PLLSOURCE_HSE,
            .PLLMUL = RCC_PLL_MUL9,
        },
    };
    HAL_StatusTypeDef status = HAL_RCC_OscConfig(&oscillator);
    if (status != HAL_OK) {
        return status;
    }

    RCC_ClkInitTypeDef clocks = {
        .ClockType = RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_HCLK |
                     RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2,
        .SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK,
        .AHBCLKDivider = RCC_SYSCLK_DIV1,
        .APB1CLKDivider = RCC_HCLK_DIV2,
        .APB2CLKDivider = RCC_HCLK_DIV1,
    };
    return HAL_RCC_ClockConfig(&clocks, FLASH_LATENCY_2);
}

static GPIO_PinState i2c_line(uint16_t pin, GPIO_PinState value)
{
    HAL_GPIO_WritePin(GPIOB, pin, value);
    HAL_Delay(FOOT_I2C_RECOVERY_EDGE_MS);
    return HAL_GPIO_ReadPin(GPIOB, pin);
}

static bool recover_i2c_lines(void)
{
    const uint16_t scl = GPIO_PIN_6;
    const uint16_t sda = GPIO_PIN_7;
    GPIO_InitTypeDef gpio = {
        .Pin = scl | sda,
        .Mode = GPIO_MODE_OUTPUT_OD,
        .Speed = GPIO_SPEED_FREQ_HIGH,
    };
    HAL_GPIO_WritePin(GPIOB, gpio.Pin, GPIO_PIN_SET);
    HAL_GPIO_Init(GPIOB, &gpio);
    if (i2c_line(scl, GPIO_PIN_SET) != GPIO_PIN_SET) {
        return false;
    }

    /* Give a slave interrupted in a read up to nine clocks to release SDA. */
    for (unsigned pulse = 0; pulse < 9 && HAL_GPIO_ReadPin(GPIOB, sda) == GPIO_PIN_RESET;
         ++pulse) {
        i2c_line(scl, GPIO_PIN_RESET);
        if (i2c_line(scl, GPIO_PIN_SET) != GPIO_PIN_SET) {
            return false;
        }
    }
    if (HAL_GPIO_ReadPin(GPIOB, sda) != GPIO_PIN_SET) {
        return false;
    }

    /* ES096: transition both lines and leave a STOP before resetting the peripheral. */
    bool idle = i2c_line(sda, GPIO_PIN_RESET) == GPIO_PIN_RESET &&
                i2c_line(scl, GPIO_PIN_RESET) == GPIO_PIN_RESET &&
                i2c_line(scl, GPIO_PIN_SET) == GPIO_PIN_SET;
    bool data_released = i2c_line(sda, GPIO_PIN_SET) == GPIO_PIN_SET;
    HAL_GPIO_WritePin(GPIOB, scl, GPIO_PIN_SET);
    if (!idle || !data_released) {
        return false;
    }
    gpio.Mode = GPIO_MODE_AF_OD;
    HAL_GPIO_Init(GPIOB, &gpio);
    SET_BIT(I2C1->CR1, I2C_CR1_SWRST);
    CLEAR_BIT(I2C1->CR1, I2C_CR1_SWRST);
    return true;
}

HAL_StatusTypeDef board_i2c_init(I2C_HandleTypeDef *bus)
{
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_I2C1_CLK_ENABLE();
    __HAL_RCC_I2C1_FORCE_RESET();
    __HAL_RCC_I2C1_RELEASE_RESET();
    *bus = (I2C_HandleTypeDef) {
        .Instance = I2C1,
        .Init = {
            .ClockSpeed = FOOT_I2C_HZ,
            .DutyCycle = I2C_DUTYCYCLE_2,
            .AddressingMode = I2C_ADDRESSINGMODE_7BIT,
            .DualAddressMode = I2C_DUALADDRESS_DISABLE,
            .GeneralCallMode = I2C_GENERALCALL_DISABLE,
            .NoStretchMode = I2C_NOSTRETCH_DISABLE,
        },
    };
    if (!recover_i2c_lines()) {
        bus->ErrorCode = HAL_I2C_ERROR_TIMEOUT;
        return HAL_TIMEOUT;
    }
    return HAL_I2C_Init(bus);
}

void board_ready_led_init(void)
{
    __HAL_RCC_GPIOC_CLK_ENABLE();
    board_ready_led(false);
    GPIO_InitTypeDef led = {
        .Pin = GPIO_PIN_13,
        .Mode = GPIO_MODE_OUTPUT_PP,
        .Speed = GPIO_SPEED_FREQ_LOW,
    };
    HAL_GPIO_Init(GPIOC, &led);
}

void board_ready_led(bool ready)
{
    HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, ready ? GPIO_PIN_RESET : GPIO_PIN_SET);
}

void SysTick_Handler(void)
{
    HAL_IncTick();
}

/* The CMSIS reset handler invokes newlib's init array without the default CRT. */
void _init(void)
{
}
