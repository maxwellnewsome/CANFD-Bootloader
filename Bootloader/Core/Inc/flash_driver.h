#pragma once

typdef struct {
    FLASH_OK,
    FLASH_ERR,
    FLASH_BUSY,
    FLASH_INVALID_ADDRESS
}flash_status_t;

void flash_unlock(void);
flash_status_t flash_lock(void);
flash_status_t flash_write(void);
flash_status_t flash_valid_address(void);