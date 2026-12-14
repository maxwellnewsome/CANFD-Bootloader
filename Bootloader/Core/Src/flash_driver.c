#include "flash_driver.h"
#include "flash_layout.h"
#include "stm32g4xx.h"

void flash_unlock(void) {
    if(FLASH->CR & FLASH_CR_LOCK){
        FLASH->KEYR = FLASH_KEY1;
        FLASH->KEYR = FLASH_KEY2;
    }
}

void flash_lock(void) {
    while(FLASH->SR & FLASH_SR_BSY);

    FLASH->CR |= FLASH_CR_LOCK;
    return FLASH_OK;
}

static bool flash_valid_address(uint32_t erase_start_addr, uint32_t len){
    return (erase_start_addr >= APP_START_ADDR) &&
            (erase_start_addr + len <= APP_END_ADDR);
}

flash_status_t flash_erase(uint32_t erase_start_addr, uint32_t len){
    while(FLASH->SR & FLASH_SR_BSY);

    FLASH->SR |= FLASH_SR_PROGERR |
                    FLASH_SR_SIZERR | 
                    FLASH_SR_PGAERR | 
                    FLASH_SR_PGSERR | 
                    FLASH_SR_MISERR| 
                    FLASH_SR_WRPERR; //clear programming bits from prev programming

    FLASH->CR |= FLASH_CR_PER;   //enable page erase
    FLASH->CR &= ~FLASH_CR_BKER; //select bank 0 

    uint32_t pages_to_erase = (len + 1) / 2;

    for(uint32_t i = 0; i < pages_to_erase; i++){
        uint32_t page_to_erase_addr = erase_start_addr + (i * FLASH_PAGE_SIZE_BYTES);
        uint32_t page_to_erase = (page_to_erase_addr - APP_START_ADDR) / FLASH_PAGE_SIZE_BYTES;
        FLASH->CR &= 0xFFFFFD03; //clear current page number set in bits 3-9
        FLASH->CR |= page_to_erase << 3u;
        FLASH->CR &= FLASH_CR_STRT;
    }

    //need to figure out what to return /  tell if something went wrong (what reg's/bit fields?)
}

flash_status_t flash_write(uint32_t write_start_addr, uint8_t *data, uint32_t len){

}