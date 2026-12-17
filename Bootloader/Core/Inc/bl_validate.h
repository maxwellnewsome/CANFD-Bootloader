#pragma once
#include <stdbool.h>
#include "app_header.h"

typedef enum{
    BL_VALIDATE_OK,
    BL_VALIDATE_SIZE_INVALID,
    BL_VALIDATE_CRC_INVALID,
    BL_VALIDATE_SIGNATURE_INVALID,
    BL_VALIDATE_MAGIC_INVALID,
    BL_VALIDATE_MARKER_INVALID
}bl_validate_status_t;

bl_validate_status_t is_app_valid(const app_header_t app_header);