#pragma once
#include <stdint.h>

/* CAN IDs */
#define UDS_ID_REQUEST            0x7E0U
#define UDS_ID_RESPONSE           0x7E8U

/* Services */
#define UDS_SID_SESSION           0x10U
#define UDS_SID_RESET             0x11U
#define UDS_SID_DOWNLOAD          0x34U
#define UDS_SID_TRANSFER          0x36U
#define UDS_SID_EXIT              0x37U

/* Sub-functions */
#define UDS_SESSION_PROGRAMMING   0x02U
#define UDS_RESET_HARD            0x01U

/* Replies */
#define UDS_POSITIVE_OFFSET       0x40U   /* success = SID + 0x40 */
#define UDS_NEGATIVE              0x7FU   /* failure = 7F, SID, NRC */

/* Negative response codes */
#define UDS_NRC_UNKNOWN_SERVICE   0x11U
#define UDS_NRC_BAD_LENGTH        0x13U
#define UDS_NRC_WRONG_ORDER       0x24U
#define UDS_NRC_OUT_OF_RANGE      0x31U
#define UDS_NRC_PROGRAM_FAIL      0x72U
#define UDS_NRC_WRONG_COUNTER     0x73U
#define UDS_NRC_PENDING           0x78U

/* Firmware bytes per 0x36 block */
#define UDS_BLOCK_SIZE            56U

typedef struct{
    uint8_t PCI;
    uint8_t SID_request;
    uint8_t sub_function;
    uint8_t counter;
    uint8_t data_format;
    uint8_t size_addr_format;
    uint32_t flash_addr;
    uint32_t firmware_size;
    uint8_t NRC;
    uint8_t firmware_bytes[56];
} UDS_Request_Frame_t;

typedef struct{
    uint8_t PCI;
    uint8_t SID_response;
    uint8_t sub_function;
    uint8_t size_format;
    uint8_t max_length;
    uint8_t NRC;
    uint32_t normal_time;
    uint32_t pending_time;
    uint8_t counter;
    uint8_t firmware_bytes[56];
} UDS_Response_Frame_t;

typedef enum {
    REQUEST_FRAME_OK,
    REQUEST_FRAME_INVALID,
    REQUEST_FAIL,
    REQUEST_COMPLETE
} Request_Status_t;


