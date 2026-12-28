#pragma once 

#define FLASH_PAGE_SIZE_BYTES          (2u * 1024u)
#define APP_HEADER_SIZE                (2u * 1024u)
#define TOTAL_PAGE_COUNT               128u
#define BL_START_ADDR                  0x08000000   //32KB
#define APP_HEADER_START_ADDR          0x08008000   //2KB
#define APP_START_ADDR                 0x08008800   //222KB
#define APP_MAX_SIZE                   (222u * 1024u)
#define APP_END_ADDR                   (APP_START_ADDR + APP_MAX_SIZE)


#define APP_STAGING_HEADER_START_ADDR   APP_END_ADDR
#define APP_STAGING_START_ADDR         (APP_END_ADDR + FLASH_PAGE_SIZE_BYTES)
#define APP_STAGING_END_ADDR           (APP_STAGING_START_ADDR + APP_MAX_SIZE)
