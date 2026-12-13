#pragma once

#define FLASH_KEY_1             0x45670123
#define FLASH_KEY_2             0xCDEF89AB

typdef struct {
    FLASH_OK,
    FLASH_ERR
}flash_status_t;

void flash_unlock(void);
void flash_lock(void);
void flash_write(void);
void flash_valid_address(void);