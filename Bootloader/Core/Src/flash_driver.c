#include "flash_driver.h"
#include "flash_layout.h"

static void flash_unlock() {
    if (FLASH->CR & FLASH_CR_LOCK) {
        FLASH->KEYR = FLASH_KEY1;
        FLASH->KEYR = FLASH_KEY2;
    }
}

static void flash_lock(void) {
    while (FLASH->SR & FLASH_SR_BSY);

    FLASH->CR |= FLASH_CR_LOCK;
}

static bool flash_valid_address(uint32_t start_addr, uint32_t len, bank_t bank) {
    uint32_t app_header_start_addr = ((bank == BANK1) ? APP_HEADER_START_ADDR : APP_STAGING_HEADER_START_ADDR);
    uint32_t app_end_addr = (app_header_start_addr + FLASH_PAGE_SIZE_BYTES + APP_MAX_SIZE);

    return (start_addr >= app_header_start_addr) &&
           (start_addr + len <= app_end_addr);
}


flash_status_t flash_erase(uint32_t erase_start_addr, uint32_t len, bank_t bank) {
    if (!flash_valid_address(erase_start_addr, len, bank)) return DRIVER_FLASH_INVALID_ADDRESS;
    if ((erase_start_addr % FLASH_PAGE_SIZE_BYTES) != 0u) return DRIVER_FLASH_INVALID_ADDRESS;

    flash_unlock();
    while (FLASH->SR & FLASH_SR_BSY);

    FLASH->SR = FLASH_SR_ERRORS; //clear programming bits from prev programming by writing a 1

    FLASH->CR |= FLASH_CR_PER;   //enable page erase
    if(bank == BANK2){
        FLASH->CR |= FLASH_CR_BKER; //BKER = 1 -> selects bank 2
    } else {
        FLASH->CR &= ~FLASH_CR_BKER; //BKER = 0 -> selects bank 1
    }

    uint32_t pages_to_erase = (len + FLASH_PAGE_SIZE_BYTES - 1) / FLASH_PAGE_SIZE_BYTES; //round up to multipes of 2KB

    for (uint32_t i = 0; i < pages_to_erase; i++) {
        uint32_t page_to_erase_addr = erase_start_addr + (i * FLASH_PAGE_SIZE_BYTES);
        uint32_t page_to_erase = (bank == BANK1) ? (page_to_erase_addr - BL_START_ADDR) / FLASH_PAGE_SIZE_BYTES :
                                                (page_to_erase_addr - APP_STAGING_HEADER_START_ADDR) / FLASH_PAGE_SIZE_BYTES;
        FLASH->CR &= ~FLASH_CR_PNB; //clear current page number set in bits 3-9
        FLASH->CR |= page_to_erase << FLASH_CR_PNB_Pos;
        FLASH->CR |= FLASH_CR_STRT;

        while (FLASH->SR & FLASH_SR_BSY);

        if (FLASH->SR & FLASH_SR_ERRORS) {
            FLASH->SR = FLASH_SR_ERRORS; //clear errors by writing a 1
            FLASH->CR &= ~FLASH_CR_PER; //disable page eroase
            flash_lock();
            return DRIVER_FLASH_ERR;
        }
    }

    FLASH->CR &= ~FLASH_CR_PER; //disable page eroase
    flash_lock();
    return DRIVER_FLASH_OK;
}

flash_status_t flash_write(uint32_t write_start_addr, const uint32_t *data, uint32_t len, bank_t bank) {
    if (!flash_valid_address(write_start_addr, len, bank) || ((write_start_addr % 8) != 0)) return DRIVER_FLASH_INVALID_ADDRESS;
    if (len % 8 != 0) return DRIVER_FLASH_INVALID_PARAM;

    flash_unlock();
    while (FLASH->SR & FLASH_SR_BSY);

    FLASH->SR = FLASH_SR_ERRORS; //clear programming bits from prev programming by writing a 1
    FLASH->CR |= FLASH_CR_PG;

    uint32_t words_to_write = len / 4u;

    for (uint32_t i = 0; i < words_to_write; i += 2) { //two words at a time
        volatile uint32_t *word_to_write_addr = (volatile uint32_t *)(write_start_addr + (i * 4));

        *word_to_write_addr = data[i];
        *(word_to_write_addr + 1u) = data[i + 1];

        while (FLASH->SR & FLASH_SR_BSY);

        if ((FLASH->SR & FLASH_SR_ERRORS) || *word_to_write_addr != data[i] ||
            *(word_to_write_addr + 1u) != data[i + 1]) {
            FLASH->SR = FLASH_SR_ERRORS; //clear errors by writing a 1
            FLASH->CR &= ~FLASH_CR_PG;
            flash_lock();
            return DRIVER_FLASH_ERR;
        }
    }

    FLASH->CR &= ~FLASH_CR_PG; //disable programming
    flash_lock();
    return DRIVER_FLASH_OK;
}
