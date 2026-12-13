#include "config_store.h"
#include "stm32f1xx_hal.h"

#include <string.h>

enum {
    PAGE_BYTES = 1024,
    PAYLOAD_OFFSET = 8,
    ZERO_OFFSET = PAYLOAD_OFFSET + FOOT_CONFIG_LEN,
    LEGACY_ZERO_OFFSET = PAYLOAD_OFFSET + FOOT_CONFIG_LEGACY_LEN,
    LEGACY_CRC_OFFSET = 36,
    CRC_OFFSET = 44,
    COMMIT_OFFSET = CRC_OFFSET + 4,
    COMMIT = 0x243c,
};

static const uint32_t magic = 0x46434631;
static const uint32_t shape_magic = 0x46434632;
extern uint8_t __config_start[];

static const uint8_t *page(unsigned index)
{
    return __config_start + index * PAGE_BYTES;
}

static uint32_t crc32(const uint8_t *data, unsigned size)
{
    uint32_t crc = UINT32_MAX;
    for (unsigned i = 0; i < size; ++i) {
        crc ^= data[i];
        for (unsigned bit = 0; bit < 8; ++bit) {
            uint32_t low = crc & 1;
            crc = (crc >> 1) ^ (low ? 0xedb88320U : 0);
        }
    }
    return ~crc;
}

static bool decode(const uint8_t *record, FootConfiguration *config)
{
    const uint32_t format = foot_read32(record);
    const bool legacy = format == magic;
    const unsigned crc_offset = legacy ? LEGACY_CRC_OFFSET : CRC_OFFSET;
    if ((!legacy && format != shape_magic) || foot_read16(record + crc_offset + 4) != COMMIT ||
        foot_read32(record + crc_offset) != crc32(record, crc_offset)) {
        return false;
    }
    const unsigned zero_offset = legacy ? LEGACY_ZERO_OFFSET : ZERO_OFFSET;
    uint8_t bytes[FOOT_CONFIG_LEN] = { 0 };
    memcpy(bytes, record + PAYLOAD_OFFSET, zero_offset - PAYLOAD_OFFSET);
    config->profile = foot_profile_decode(bytes);
    int64_t norm = 0;
    for (unsigned i = 0; i < 3; ++i) {
        int16_t axis = (int16_t)foot_read16(record + zero_offset + 2 * i);
        config->zero[i] = axis;
        norm += (int32_t)axis * axis;
    }
    return foot_profile_valid(&config->profile) &&
           (norm == 0 || (norm >= 15000L * 15000L && norm <= 17500L * 17500L));
}

static int newest(FootConfiguration *config)
{
    FootConfiguration first, second;
    bool has_first = decode(page(0), &first);
    bool has_second = decode(page(1), &second);
    if (!has_first && !has_second) {
        return -1;
    }
    uint32_t difference = foot_read32(page(1) + 4) - foot_read32(page(0) + 4);
    if (has_second && (!has_first || (difference != 0 && difference < 0x80000000UL))) {
        *config = second;
        return 1;
    }
    *config = first;
    return 0;
}

bool foot_config_load(FootConfiguration *config)
{
    return newest(config) >= 0;
}

bool foot_config_equal(const FootConfiguration *first, const FootConfiguration *second)
{
    uint8_t a[FOOT_CONFIG_LEN], b[FOOT_CONFIG_LEN];
    foot_profile_encode(&first->profile, a);
    foot_profile_encode(&second->profile, b);
    return memcmp(a, b, sizeof(a)) == 0 &&
           memcmp(first->zero, second->zero, sizeof(first->zero)) == 0;
}

bool foot_config_save(const FootConfiguration *config)
{
    FootConfiguration existing;
    int current = newest(&existing);
    if (current >= 0 && foot_config_equal(config, &existing)) {
        return true;
    }
    uint8_t record[COMMIT_OFFSET + 2] = { 0 };
    foot_write32(record, shape_magic);
    foot_write32(record + 4, current < 0 ? 1 : foot_read32(page((unsigned)current) + 4) + 1);
    foot_profile_encode(&config->profile, record + PAYLOAD_OFFSET);
    for (unsigned i = 0; i < 3; ++i) {
        foot_write16(record + ZERO_OFFSET + 2 * i, (uint16_t)config->zero[i]);
    }
    foot_write32(record + CRC_OFFSET, crc32(record, CRC_OFFSET));
    foot_write16(record + COMMIT_OFFSET, COMMIT);

    const uint8_t *destination = page(current == 0 ? 1 : 0);
    FLASH_EraseInitTypeDef erase = {
        .TypeErase = FLASH_TYPEERASE_PAGES,
        .PageAddress = (uint32_t)(uintptr_t)destination,
        .NbPages = 1,
    };
    if (HAL_FLASH_Unlock() != HAL_OK) {
        return false;
    }
    uint32_t page_error;
    HAL_StatusTypeDef status = HAL_FLASHEx_Erase(&erase, &page_error);
    /* Writing the marker last leaves the current page recoverable after power loss. */
    for (unsigned offset = 0; status == HAL_OK && offset < sizeof(record); offset += 2) {
        status = HAL_FLASH_Program(FLASH_TYPEPROGRAM_HALFWORD, erase.PageAddress + offset,
                                   foot_read16(record + offset));
    }
    HAL_FLASH_Lock();
    return status == HAL_OK && decode(destination, &existing) && foot_config_equal(config, &existing);
}
