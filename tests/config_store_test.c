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
    changed.profile.sensor_position = (FootSensorPosition){ -100, 100, FOOT_SHAPE_RECTANGLE, 83, 28 };
    FootProfile invalid_position = changed.profile;
    invalid_position.sensor_position.shape = FOOT_SHAPE_ELLIPSE;
    CHECK(!foot_profile_valid(&invalid_position));
    invalid_position = changed.profile;
    invalid_position.sensor_position.left_radius_mm = 0;
    CHECK(!foot_profile_valid(&invalid_position));
    uint8_t legacy_bytes[FOOT_CONFIG_LEN] = { 0 };
    foot_profile_encode(&original.profile, legacy_bytes);
    legacy_bytes[18] = 20;
    legacy_bytes[19] = 40;
    legacy_bytes[20] = 42;
    const FootProfile legacy = foot_profile_decode(legacy_bytes);
    CHECK(legacy.sensor_position.shape == FOOT_SHAPE_CIRCLE);
    CHECK(legacy.sensor_position.forward_radius_mm == 210 && legacy.sensor_position.left_radius_mm == 210);
    uint8_t report[FOOT_REPORT_LEN] = { 0 };
    report[FOOT_R_CAPABILITIES] = FOOT_CAP_SENSOR_SHAPE;
    report[FOOT_R_ACK_COMMAND] = FOOT_CMD_APPLY;
    foot_profile_to_report(&changed.profile, report);
    const FootProfile received = foot_profile_from_report(report);
    CHECK(report[FOOT_R_ACK_COMMAND] == FOOT_CMD_APPLY);
    CHECK(received.sensor_position.shape == FOOT_SHAPE_RECTANGLE && received.sensor_position.left_radius_mm == 28);
    changed.zero[2] = 16384;
    before_failure = 24; /* Body and CRC written, commit marker still absent. */
    CHECK(!foot_config_save(&changed) && !unlocked);
    CHECK(foot_config_load(&readback) && foot_config_equal(&original, &readback));

    before_failure = -1;
    CHECK(foot_config_save(&changed));
    CHECK(foot_config_load(&readback) && foot_config_equal(&changed, &readback));
    __config_start[PAGE_BYTES + 11] ^= 1;
    CHECK(foot_config_load(&readback) && foot_config_equal(&original, &readback));

    /* An FCF1 page with circular offset 20/40%, diameter 42 cm, and a saved zero. */
    static const uint8_t legacy_page[] = {
        0x31, 0x46, 0x43, 0x46, 0x0d, 0x00, 0x00, 0x00, 0x2c, 0x01, 0x96, 0x00,
        0x48, 0x26, 0x58, 0x02, 0x01, 0x02, 0x03, 0x00, 0x1a, 0x04, 0x16, 0x07,
        0x01, 0x00, 0x14, 0x28, 0x2a, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x00,
        0x63, 0x65, 0xba, 0xf5, 0x3c, 0x24,
    };
    memset(__config_start, 0xff, sizeof(__config_start));
    memcpy(__config_start, legacy_page, sizeof(legacy_page));
    CHECK(foot_config_load(&readback));
    CHECK(readback.zero[2] == 16384 && readback.profile.sensor_position.left_percent == 40);
    CHECK(readback.profile.sensor_position.left_radius_mm == 210);
    CHECK(foot_config_save(&changed) && foot_config_load(&readback) && foot_config_equal(&changed, &readback));
    puts("Configuration storage tests passed.");
    return EXIT_SUCCESS;
}
