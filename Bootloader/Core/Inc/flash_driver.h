#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "stm32g4xx.h"

#define FLASH_SR_ERRORS (FLASH_SR_PROGERR | \
                         FLASH_SR_SIZERR |  \
                         FLASH_SR_PGAERR |  \
                         FLASH_SR_PGSERR |  \
                         FLASH_SR_WRPERR)

typedef enum {
    DRIVER_FLASH_OK,
    DRIVER_FLASH_ERR,
    DRIVER_FLASH_BUSY,
    DRIVER_FLASH_INVALID_ADDRESS,
    DRIVER_FLASH_INVALID_PARAM
} flash_status_t;

typedef enum {
    BANK1,
    BANK2
} bank_t;

flash_status_t flash_erase(uint32_t erase_start_addr, uint32_t len, bank_t bank);
flash_status_t flash_write(uint32_t erase_start_addr, const uint32_t *data, uint32_t len, bank_t bank);
