#pragma once
#include <stdint.h>
#include <stddef.h>
#include "flash_layout.h"
#include "stm32g474xx.h"

#define APP_SIGNATURE_LEN       64u
#define APP_HEADER_MAGIC        0x126769ACu
#define APP_HEADER_VALID_MARKER 0x1849C8737F829ABu
#define APP_HEADER_CRC          0x4C11DB7u

typedef struct {
    uint32_t magic;
    uint32_t size;
    uint32_t fw_version;
    uint32_t crc;
    uint8_t ecdsa_signature[64];
    uint64_t valid_marker;
} app_header_t;

_Static_assert(sizeof(app_header_t) == 88u, "app header improper size");
_Static_assert(offsetof(app_header_t, valid_marker) % 8u == 0, "valid marker improper offset");
