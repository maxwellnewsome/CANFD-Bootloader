#include <stdbool.h>
#include <string.h>
#include "app_header.h"
#include "stm32g4xx.h"
#include "boot_client.h"
#include "fdcan_driver.h"
#include "flash_driver.h"
#include "flash_layout.h"
#include "bl_validate.h"

#define TX_DONE_TIMEOUT_MS 10u

/* Must survive between messages */
static bool programming = false;
static uint8_t block_count = 0; //wraps at 256
static uint32_t firmware_bytes_left = 0u;
static uint32_t next_write_addr = 0u;
static bool downloading_header = false;
static bool downloading_app = false;
static bool downloaded_app = false;


/* UDS sends multi-byte numbers high byte first */
static uint32_t read_u32_be(const uint8_t *bytes) {
    return ((uint32_t)bytes[0] << 24u) |
           ((uint32_t)bytes[1] << 16u) |
           ((uint32_t)bytes[2] << 8u) |
           (uint32_t)bytes[3];
}

/*
    Takes the FDCAN rx frame and fills it into the format of a UDS request frame.
    REQUEST_FAIL or REQUEST_FRAME_INVALID = the SID can not be trusted, so do not reply.
    REQUEST_FRAME_OK = reply. NRC > 0 if the SID is unknown or the length is wrong for that SID.
*/
static Request_Status_t build_request_frame(UDS_Request_Frame_t *request_frame) {
    Fdcan_Frame_t rx_frame = {0};

    if (FDCAN_ReadRxMessage(&rx_frame) != FDCAN_OK) {
        return REQUEST_FAIL;
    }

    if (rx_frame.id != UDS_ID_REQUEST) {
        return REQUEST_FRAME_INVALID;
    }

    uint32_t pci_offset = 0u;

    if (rx_frame.data[0] == 0u) {
        request_frame->PCI = rx_frame.data[1]; //long frame
        pci_offset = 1u;
    } else {
        request_frame->PCI = rx_frame.data[0];
        if (request_frame->PCI > 7u) { //short frame holds 7 bytes max
            return REQUEST_FRAME_INVALID;
        }
    }

    //length must be real and fit inside the bytes that actually arrived
    if ((request_frame->PCI == 0u) || (1u + pci_offset + request_frame->PCI > rx_frame.len)) {
        return REQUEST_FRAME_INVALID;
    }

    const uint8_t *uds = &rx_frame.data[1u + pci_offset]; //uds[0] = SID for both short and long frames

    request_frame->SID_request = uds[0];

    switch (request_frame->SID_request) {
        case UDS_SID_RESET: //fall into session (same format)
            request_frame->sub_function = uds[1];
            if (request_frame->PCI != 2u) {
                request_frame->NRC = UDS_NRC_BAD_LENGTH;
            } else if (request_frame->sub_function != UDS_RESET_HARD) {
                request_frame->NRC = UDS_NRC_BAD_SUBFUNCTION;
            }
            break;
        case UDS_SID_SESSION:
            request_frame->sub_function = uds[1];
            if (request_frame->PCI != 2u) {
                request_frame->NRC = UDS_NRC_BAD_LENGTH;
            } else if (request_frame->sub_function != UDS_SESSION_PROGRAMMING) {
                request_frame->NRC = UDS_NRC_BAD_SUBFUNCTION;
            }
            break;

        case UDS_SID_DOWNLOAD:
            request_frame->data_format = uds[1];
            request_frame->size_addr_format = uds[2];
            request_frame->flash_addr = read_u32_be(&uds[3]);
            request_frame->firmware_size = read_u32_be(&uds[7]);

            if (request_frame->PCI != 11u) {
                request_frame->NRC = UDS_NRC_BAD_LENGTH;
            } else if (!programming) {
                request_frame->NRC = UDS_NRC_WRONG_SESSION;
            } else if ((request_frame->data_format != 0x00u) || (request_frame->size_addr_format != 0x44u)                      ||
                       ((request_frame->flash_addr != APP_START_ADDR) && (request_frame->flash_addr != APP_HEADER_START_ADDR))  || 
                       (request_frame->firmware_size > APP_MAX_SIZE)                                                            || 
                       ((request_frame->flash_addr == APP_HEADER_START_ADDR) && (request_frame->firmware_size != 80u))          ||
                       (request_frame->firmware_size == 0) || (request_frame->firmware_size % 8 != 0)) {
                /*flasher wants to write app start addr, but bootloader writes to staging addr first, then copoies valid app over*/
                request_frame->NRC = UDS_NRC_OUT_OF_RANGE;
            } else if ((request_frame->flash_addr == APP_HEADER_START_ADDR) && !downloaded_app) { //can't download header before app
                request_frame->NRC = UDS_NRC_WRONG_ORDER;
            }
            break;

        case UDS_SID_TRANSFER:
            //SID + counter + 1 to 56 firmware bytes
            if (!downloading_app && !downloading_header) { //check if download started yet
                request_frame->NRC = UDS_NRC_WRONG_ORDER;
            } else if ((((request_frame->PCI - 2u) == 0u) || (request_frame->PCI > UDS_BLOCK_SIZE + 2u) ||
                        ((request_frame->PCI - 2u) % 8) != 0)) {
                request_frame->NRC = UDS_NRC_BAD_LENGTH;
            }
            if (request_frame->NRC == 0) {
                request_frame->counter = uds[1];
                memcpy(request_frame->firmware_bytes, &uds[2], request_frame->PCI - 2u);
            }
            break;

        case UDS_SID_EXIT:
            if (request_frame->PCI != 1u) {
                request_frame->NRC = UDS_NRC_BAD_LENGTH;
            }
            break;

        default:
            request_frame->NRC = UDS_NRC_UNKNOWN_SERVICE;
            return REQUEST_FRAME_OK;
    }

    return REQUEST_FRAME_OK;
}

/*
    Builds and sends the reply from the finished request.
    NRC > 0 sends an error, otherwise the success reply for that SID.
*/
static Fdcan_Status_t send_response(const UDS_Request_Frame_t *request_frame) {
    Fdcan_Frame_t tx_frame = {0};

    tx_frame.id = UDS_ID_RESPONSE;
    tx_frame.len = 8u;
    memset(tx_frame.data, 0xCC, 8u); //pad beforehand

    if (request_frame->NRC != 0u) {
        tx_frame.data[0] = 0x03u;
        tx_frame.data[1] = UDS_NEGATIVE;
        tx_frame.data[2] = request_frame->SID_request;
        tx_frame.data[3] = request_frame->NRC;
        return FDCAN_SendTxMessage(&tx_frame);
    }

    tx_frame.data[1] = request_frame->SID_request + UDS_POSITIVE_OFFSET;

    switch (request_frame->SID_request) {
        case UDS_SID_RESET:
            tx_frame.data[0] = 0x02u;
            tx_frame.data[2] = request_frame->sub_function;
            break;
        case UDS_SID_SESSION:
            tx_frame.data[0] = 0x06u;
            tx_frame.data[2] = request_frame->sub_function;
            tx_frame.data[3] = 0x00u; //0x0032 = 50ms
            tx_frame.data[4] = 0x32u;
            tx_frame.data[5] = 0x01u; //0x01F4 * 10ms = 5s
            tx_frame.data[6] = 0xF4u;
            break;
        case UDS_SID_DOWNLOAD:
            tx_frame.data[0] = 0x03u;
            tx_frame.data[2] = 0x10u; //next field "Max length" is 1 byte long
            tx_frame.data[3] = UDS_BLOCK_SIZE + 2u; //58 = 1 byte SID, 1 byte counter, 56 firmware bytes
            break;
        case UDS_SID_TRANSFER:
            tx_frame.data[0] = 0x02u;
            tx_frame.data[2] = request_frame->counter;
            break;
        case UDS_SID_EXIT:
            tx_frame.data[0] = 0x01u;
            break;
        default:
            break;
    }

    return FDCAN_SendTxMessage(&tx_frame);
}

/*
    The three functions below return the NRC, 0 = success.
    They return an error until they are written, so the flasher is never told that unfinished work succeeded.
*/
static uint8_t start_download(const UDS_Request_Frame_t *request_frame) {

    downloading_app = false; //in case another download (0x34) comes in, we must replace
    downloading_header = false;

    UDS_Request_Frame_t pending_frame = {0};
    pending_frame.NRC = UDS_NRC_PENDING;
    pending_frame.SID_request = request_frame->SID_request;

    send_response(&pending_frame); //if send fails, the fail will result on flasher side when it does not wait for pending time

    if (request_frame->flash_addr == APP_HEADER_START_ADDR) {
        flash_status_t header_flash_status = flash_erase(APP_STAGING_HEADER_START_ADDR, APP_HEADER_SIZE, BANK2);
        if (header_flash_status != DRIVER_FLASH_OK) {
            return UDS_NRC_PROGRAM_FAIL;
        }
    } else {
        flash_status_t app_flash_status = flash_erase(APP_STAGING_START_ADDR, APP_MAX_SIZE, BANK2);
        if (app_flash_status != DRIVER_FLASH_OK) {
            return UDS_NRC_PROGRAM_FAIL;
        }
    }

    block_count = 1;
    firmware_bytes_left = request_frame->firmware_size;
    if (request_frame->flash_addr == APP_HEADER_START_ADDR) {
        downloading_header = true;
        next_write_addr = APP_STAGING_HEADER_START_ADDR;
    } else {
        downloading_app = true;
        next_write_addr = APP_STAGING_START_ADDR;
    }

    return 0;
}

static uint8_t write_block(const UDS_Request_Frame_t *request_frame) {
    bool first_block = (downloading_app) ? (next_write_addr == APP_STAGING_START_ADDR) : (next_write_addr == APP_STAGING_HEADER_START_ADDR);
    if (!first_block && (request_frame->counter == (uint8_t)(block_count - 1u))) {
        return 0; //this indicates nothing went wrong, but we skip a write because flasher is 1 block behind due to a lost reply, therefore this is a resend
    }
    if ((request_frame->counter != block_count)) { //if not one off and still not equal, flasher and bootloader are not agreeing on counter
        return UDS_NRC_WRONG_COUNTER;
    }

    uint32_t firmware_bytes_to_write = request_frame->PCI - 2u; //guaranteed to be a multiple of 8 from build_request_frame()
    if (firmware_bytes_to_write > firmware_bytes_left) { //do here instead of build_request_frame() because if resend, build will reject a valid resend
        return UDS_NRC_OUT_OF_RANGE;
    }

    uint32_t words[UDS_BLOCK_SIZE / 4];
    memcpy(words, request_frame->firmware_bytes, firmware_bytes_to_write);
    flash_status_t flash_status = flash_write(next_write_addr, words, firmware_bytes_to_write, BANK2);
    if (flash_status != DRIVER_FLASH_OK) {
         downloading_app = false;
         downloading_header = false;
        return UDS_NRC_PROGRAM_FAIL;
    }

    block_count++;
    firmware_bytes_left = firmware_bytes_left - firmware_bytes_to_write;
    next_write_addr += firmware_bytes_to_write; //when fbtw is less than 56, that means it's actually done and flasher should call exit anyway

    return 0;
}

static uint8_t finish_download(void) {
    //TODO: check that all bytes arrived, check the CRC, write the header, end the download
    if (firmware_bytes_left != 0) {
        return UDS_NRC_WRONG_ORDER;
    }
    if (downloading_app) { //can't check if app content is valid until the flasher has written the header (with all the app info)
        downloading_app = false;
        downloaded_app = true;
    } else if (downloading_header && downloaded_app) { //only check app valid if app is fully downloaded
        downloading_header = false;
        downloaded_app = false;

        app_header_t *header = (app_header_t *)APP_STAGING_HEADER_START_ADDR;
        if (is_app_content_valid(header, APP_STAGING_START_ADDR) != BL_VALIDATE_OK) {
            return UDS_NRC_PROGRAM_FAIL;
        }
        uint64_t marker = APP_HEADER_VALID_MARKER;
        uint32_t words[2];
        memcpy(words, &marker, sizeof(marker));
        if (flash_write((uint32_t)&header->valid_marker, words, sizeof(marker), BANK2) != DRIVER_FLASH_OK) {
            return UDS_NRC_PROGRAM_FAIL;
        }
        
    } else {
        return UDS_NRC_WRONG_ORDER;
    }

    return 0;
}

/*
    Does the work of a request and fills in the NRC, so the reply is only built once the result is known
*/
static void handle_request(UDS_Request_Frame_t *request_frame) {
    switch (request_frame->SID_request) {
        case UDS_SID_RESET: //the reset itself happens after the reply is sent
            break;
        case UDS_SID_SESSION:
            programming = true; //bad sub function is handled in frame builder
            break;
        case UDS_SID_DOWNLOAD:
            request_frame->NRC = start_download(request_frame);
            break;
        case UDS_SID_TRANSFER:
            request_frame->NRC = write_block(request_frame);
            break;
        case UDS_SID_EXIT:
            request_frame->NRC = finish_download();
            break;
        default:
            break;
    }
}

/*
    Waits for the reply to leave the chip, then resets. Resets anyway if it can not be sent
*/
static void reset_after_send(void) {
    uint32_t start_time = HAL_GetTick();

    while (((FDCAN1->TXBAR | FDCAN1->TXBRP) != 0u) && (HAL_GetTick() - start_time < TX_DONE_TIMEOUT_MS));

    NVIC_SystemReset();
}

/*
    Handles one message from the flasher. Call this repeatedly from the main loop
*/
Request_Status_t handle_flasher_instructions(void) {
    UDS_Request_Frame_t request_frame = {0};

    Request_Status_t request_status = build_request_frame(&request_frame);
    if (request_status != REQUEST_FRAME_OK) {
        return request_status; //nothing to reply to
    }

    if (request_frame.NRC == 0u) {
        handle_request(&request_frame);
    }

    Fdcan_Status_t send_status = send_response(&request_frame);

    if ((request_frame.SID_request == UDS_SID_RESET) && (request_frame.NRC == 0u)) {
        reset_after_send();
    }

    return (send_status == FDCAN_OK) ? REQUEST_COMPLETE : REQUEST_FAIL;
}
