#include "bl_validate.h"
#include "app_header.h"
#include "flash_layout.h"
#include "stm32g474xx.h"

static bool verify_ecdsa_signature(const app_header_t *app_header){

}
static uint32_t get_crc(uint32_t size_bytes){ //crc calculations
    RCC->AHB1ENR |= RCC_AHB1ENR_CRCEN; //start CRC clock
    (void)RCC->AHB1ENR;

    CRC->INIT = 0xFFFFFFFFu; //reset value used
    CRC->CR = CRC_CR_RESET | CRC_CR_REV_IN_0 | CRC_CR_REV_OUT;

    for(int i = 0; i < size_bytes; i++){
        *(volatile uint8_t *)&CRC->DR = *(volatile uint8_t *)(APP_NOT_VALIDATED_START_ADDR + i);
    }

    uint32_t crc_dr = CRC->DR;
    RCC->AHB1ENR &= ~RCC_AHB1ENR_CRCEN; //stop CRC clock

    return crc_dr ^ 0xFFFFFFFFu;
}

bl_validate_status_t is_app_valid(const app_header_t *app_header){
    if(app_header->magic != APP_HEADER_MAGIC) return BL_VALIDATE_MAGIC_INVALID;
    if((app_header->size == 0) || (app_header->size > APP_MAX_SIZE)) return BL_VALIDATE_SIZE_INVALID;
    if(app_header->valid_marker != APP_HEADER_VALID_MARKER) return BL_VALIDATE_MARKER_INVALID;
    if(app_header->crc != get_crc(app_header->size)) return BL_VALIDATE_CRC_INVALID;//must be after size. size is given to crc to determine how much of flash to read. 
    //if size is garbage, crc could read past end of flash
    if(!verify_ecdsa_signature(app_header)) return BL_VALIDATE_SIGNATURE_INVALID;

    return BL_VALIDATE_OK;
}