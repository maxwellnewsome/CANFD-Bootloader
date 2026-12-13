#include "flash_driver.h"
#include "stm32g4xx.h"

void flash_unlock(void) {
    if(FLASH->CR & FLASH_CR_LOCK){
        FLASH->KEYR = FLASH_KEY1;
        FLASH->KEYR = FLASH_KEY2;
    }
}

flash_status_t flash_lock(void) {
    while(FLASH->SR & FLASH_SR_BSY);

    FLASH->CR |= FLASH_CR_LOCK;
    return FLASH_OK;
}