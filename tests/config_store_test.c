#include "config_store.h"
#include "stm32f1xx_hal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

enum { PAGE_BYTES = 1024 };
uint8_t __config_start[PAGE_BYTES * 2];
static bool unlocked;
static unsigned erases;
static int before_failure = -1;

static uint32_t offset(uint32_t address)
{
    return address - (uint32_t)(uintptr_t)__config_start;
}

HAL_StatusTypeDef HAL_FLASH_Unlock(void)
{
    unlocked = true;
    return HAL_OK;
}

HAL_StatusTypeDef HAL_FLASH_Lock(void)
{
    unlocked = false;
    return HAL_OK;
}

HAL_StatusTypeDef HAL_FLASHEx_Erase(FLASH_EraseInitTypeDef *erase, uint32_t *error)
{
    uint32_t start = offset(erase->PageAddress);
    CHECK(unlocked && erase->TypeErase == FLASH_TYPEERASE_PAGES && erase->NbPages == 1);
    CHECK(start == 0 || start == PAGE_BYTES);
    memset(__config_start + start, 0xff, PAGE_BYTES);
    ++erases;
    *error = UINT32_MAX;
    return HAL_OK;
}

HAL_StatusTypeDef HAL_FLASH_Program(uint32_t type, uint32_t address, uint64_t value)
{
    uint32_t start = offset(address);
    CHECK(unlocked && type == FLASH_TYPEPROGRAM_HALFWORD);
    CHECK(start < sizeof(__config_start) && start % 2 == 0);
    CHECK(foot_read16(__config_start + start) == UINT16_MAX);
    if (before_failure == 0) return HAL_ERROR;
    if (before_failure > 0) --before_failure;
    foot_write16(__config_start + start, (uint16_t)value);
    return HAL_OK;
}

int main(void)
{
    memset(__config_start, 0xff, sizeof(__config_start));
    FootConfiguration readback;
    FootConfiguration original = { .profile = foot_profile_default() };
    CHECK(!foot_config_load(&readback));
    CHECK(foot_config_save(&original) && !unlocked);
    CHECK(foot_config_load(&readback) && foot_config_equal(&original, &readback));
    CHECK(erases == 1);
    CHECK(foot_config_save(&original) && erases == 1);

    FootConfiguration changed = original;
    changed.profile.engage += 100;
    changed.profile.keys[0] = 0x52;
    changed.profile.output_enabled = false;
    changed.profile.rotation = 3;
    changed.zero[2] = 16384;
    before_failure = 20; /* Body and CRC written, commit marker still absent. */
    CHECK(!foot_config_save(&changed) && !unlocked);
    CHECK(foot_config_load(&readback) && foot_config_equal(&original, &readback));

    before_failure = -1;
    CHECK(foot_config_save(&changed));
    CHECK(foot_config_load(&readback) && foot_config_equal(&changed, &readback));
    __config_start[PAGE_BYTES + 11] ^= 1;
    CHECK(foot_config_load(&readback) && foot_config_equal(&original, &readback));
    puts("Configuration storage tests passed.");
    return EXIT_SUCCESS;
}
