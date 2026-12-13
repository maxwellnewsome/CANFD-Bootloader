#include "flash_driver.h"
#include "stm32g4xx.h"

void flash_unlock(){
    flash->KEYR = FLASH_KEY_1;
}