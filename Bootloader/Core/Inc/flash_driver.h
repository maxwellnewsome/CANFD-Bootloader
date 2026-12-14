#pragma once

typdef struct {
    FLASH_OK,
    FLASH_ERR,
    FLASH_BUSY,
    FLASH_INVALID_ADDRESS
}flash_status_t;

static void flash_unlock(void);
static void flash_lock(void);
static bool flash_valid_address(uint32_t erase_start_addr, size_t len);
static flash_status_t flash_erase(uint32_t erase_start_addr, uint32_t len);
flash_status_t flash_write(uint32_t erase_start_addr, uint8_t *data, uint32_t len);
