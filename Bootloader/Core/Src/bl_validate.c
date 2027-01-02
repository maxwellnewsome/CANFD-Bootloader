#include "bl_validate.h"
#include "app_header.h"
#include "flash_layout.h"
#include "stm32g474xx.h"
#include "uECC.h"
#include "public_key.h"

static bool verify_ecdsa_signature(const app_header_t *app_header, uint32_t app_start_addr) {
    uint8_t hash[32];
    uECC_SHA256_HashContext sha256;

    //hash the header fields before the signature, then the app
    uECC_SHA256_HashContext_init(&sha256); //give struct variables real functions to point to 
    sha256.uECC.init_hash(&sha256.uECC); //initialize hash
    sha256.uECC.update_hash(&sha256.uECC, (const uint8_t *)app_header, offsetof(app_header_t, ecdsa_signature));
    //only include up to signature, because hash on PC is made without it, as it does not exist yet
    sha256.uECC.update_hash(&sha256.uECC, (const uint8_t *)app_start_addr, app_header->size);
    sha256.uECC.finish_hash(&sha256.uECC, hash);

    //1 = signature was made from this hash with my private key
    return uECC_verify(PUBLIC_KEY, hash, sizeof(hash), app_header->ecdsa_signature, uECC_secp256r1()) == 1;
}

static uint32_t get_crc(uint32_t start_addr, uint32_t size_bytes) { //crc calculations, matches zlib.crc32
    RCC->AHB1ENR |= RCC_AHB1ENR_CRCEN; //start CRC clock
    (void)RCC->AHB1ENR;

    CRC->INIT = 0xFFFFFFFFu; //reset value used
    CRC->CR = CRC_CR_RESET | CRC_CR_REV_IN_0 | CRC_CR_REV_OUT;

    for (uint32_t i = 0; i < size_bytes; i++) {
        *(volatile uint8_t *)&CRC->DR = *(volatile uint8_t *)(start_addr + i);
    }

    uint32_t crc_dr = CRC->DR;
    RCC->AHB1ENR &= ~RCC_AHB1ENR_CRCEN; //stop CRC clock

    return crc_dr ^ 0xFFFFFFFFu;
}

bl_validate_status_t is_app_content_valid(const app_header_t *app_header, uint32_t app_start_addr) {
    if (app_header->magic != APP_HEADER_MAGIC) return BL_VALIDATE_MAGIC_INVALID;
    if ((app_header->size == 0) || (app_header->size > APP_MAX_SIZE)) return BL_VALIDATE_SIZE_INVALID;
    //must be after size. If size is garbage, crc could read past end of flash
    if (app_header->crc != get_crc(app_start_addr, app_header->size)) return BL_VALIDATE_CRC_INVALID;
    if (!verify_ecdsa_signature(app_header, app_start_addr)) return BL_VALIDATE_SIGNATURE_INVALID;

    return BL_VALIDATE_OK;
}

bl_validate_status_t is_app_valid(const app_header_t *app_header, uint32_t app_start_addr) {
    if (app_header->valid_marker != APP_HEADER_VALID_MARKER) return BL_VALIDATE_MARKER_INVALID;

    return is_app_content_valid(app_header, app_start_addr);
}
