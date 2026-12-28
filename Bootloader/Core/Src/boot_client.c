#include <stdbool.h>
#include <string.h>
#include "stm32g4xx.h"
#include "boot_client.h"
#include "fdcan_driver.h"
#include "flash_driver.h"
#include "flash_layout.h"

#define TX_DONE_TIMEOUT_MS 10u

/* Must survive between messages */
static bool programming = false;
static uint8_t block_count = 0; //wraps at 256
static bool download_in_progress = false;
static uint32_t requested_download_size = 0u;
static uint32_t firmware_bytes_left = 0u;


/* UDS sends multi-byte numbers high byte first */
static uint32_t read_u32_be(const uint8_t *bytes) {
    return ((uint32_t)bytes[0] << 24u) |
            ((uint32_t)bytes[1] << 16u) |
            ((uint32_t)bytes[2] << 8u)  |
            (uint32_t)bytes[3];
}

/*
    Takes the FDCAN rx frame and fills it into the format of a UDS request frame.
    REQUEST_FAIL or REQUEST_FRAME_INVALID = the SID can not be trusted, so do not reply.
    REQUEST_FRAME_OK = reply. NRC > 0 if the SID is unknown or the length is wrong for that SID.
*/
static Request_Status_t build_request_frame(UDS_Request_Frame_t *request_frame) {
    Fdcan_Frame_t rx_frame = {0};

    if(FDCAN_ReadRxMessage(&rx_frame) != FDCAN_OK){
        return REQUEST_FAIL;
    }

    if(rx_frame.id != UDS_ID_REQUEST) {
        return REQUEST_FRAME_INVALID;
    }

    uint32_t pci_offset = 0u;

    if(rx_frame.data[0] == 0u) {
        request_frame->PCI = rx_frame.data[1]; //long frame
        pci_offset = 1u;
    } else {
        request_frame->PCI = rx_frame.data[0];
        if(request_frame->PCI > 7u) { //short frame holds 7 bytes max
            return REQUEST_FRAME_INVALID;
        }
    }

    //length must be real and fit inside the bytes that actually arrived
    if((request_frame->PCI == 0u) || (1u + pci_offset + request_frame->PCI > rx_frame.len)) {
        return REQUEST_FRAME_INVALID;
    }

    const uint8_t *uds = &rx_frame.data[1u + pci_offset]; //uds[0] = SID for both short and long frames
    bool length_ok = false;

    request_frame->SID_request = uds[0];

    switch(request_frame->SID_request){
        case UDS_SID_RESET : //fall into session (same format)
        case UDS_SID_SESSION :
            length_ok = (request_frame->PCI == 2u);
            request_frame->sub_function = uds[1];
            break;

        case UDS_SID_DOWNLOAD :
            length_ok = (request_frame->PCI == 11u);
            request_frame->data_format = uds[1];
            request_frame->size_addr_format = uds[2];
            request_frame->flash_addr = read_u32_be(&uds[3]);
            request_frame->firmware_size = read_u32_be(&uds[7]);
            break;

        case UDS_SID_TRANSFER :
            //SID + counter + 1 to 56 firmware bytes
            length_ok = (request_frame->PCI > 2u) && (request_frame->PCI <= UDS_BLOCK_SIZE + 2u);
            if(length_ok) {
                request_frame->counter = uds[1];
                memcpy(request_frame->firmware_bytes, &uds[2], request_frame->PCI - 2u);
            }
            break;

        case UDS_SID_EXIT :
            length_ok = (request_frame->PCI == 1u);
            break;

        default :
            request_frame->NRC = UDS_NRC_UNKNOWN_SERVICE;
            return REQUEST_FRAME_OK;
    }

    if(!length_ok) {
        request_frame->NRC = UDS_NRC_BAD_LENGTH;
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

    if(request_frame->NRC != 0u) {
        tx_frame.data[0] = 0x03u;
        tx_frame.data[1] = UDS_NEGATIVE;
        tx_frame.data[2] = request_frame->SID_request;
        tx_frame.data[3] = request_frame->NRC;
        return FDCAN_SendTxMessage(&tx_frame);
    }

    tx_frame.data[1] = request_frame->SID_request + UDS_POSITIVE_OFFSET;

    switch(request_frame->SID_request) {
        case UDS_SID_RESET :
            tx_frame.data[0] = 0x02u;
            tx_frame.data[2] = request_frame->sub_function;
            break;
        case UDS_SID_SESSION :
            tx_frame.data[0] = 0x06u;
            tx_frame.data[2] = request_frame->sub_function;
            tx_frame.data[3] = 0x00u; //0x0032 = 50ms
            tx_frame.data[4] = 0x32u;
            tx_frame.data[5] = 0x01u; //0x01F4 * 10ms = 5s
            tx_frame.data[6] = 0xF4u;
            break;
        case UDS_SID_DOWNLOAD :
            tx_frame.data[0] = 0x03u;
            tx_frame.data[2] = 0x10u; //next field "Max length" is 1 byte long
            tx_frame.data[3] = UDS_BLOCK_SIZE + 2u; //58 = 1 byte SID, 1 byte counter, 56 firmware bytes
            break;
        case UDS_SID_TRANSFER :
            tx_frame.data[0] = 0x02u;
            tx_frame.data[2] = request_frame->counter;
            break;
        case UDS_SID_EXIT :
            tx_frame.data[0] = 0x01u;
            break;
        default :
            break;
    }

    return FDCAN_SendTxMessage(&tx_frame);
}

/*
    The three functions below return the NRC, 0 = success.
    They return an error until they are written, so the flasher is never told that unfinished work succeeded.
*/
static uint8_t start_download(const UDS_Request_Frame_t *request_frame) {
    //TODO: check the request, send pending, erase the header then the app, save the state for write_block
    download_in_progress = false; //in case another download (0x34) comes in, we must replace 
    if(!programming){
        return UDS_NRC_WRONG_SESSION;
    }
    if((request_frame->data_format != 0x00u) || (request_frame->size_addr_format != 0x44u) ||
        (request_frame->flash_addr != APP_START_ADDR) || request_frame->firmware_size > APP_MAX_SIZE){ 
            /*flasher wants to write app start addr, but bootloader writes to staging addr first, then copoies valid app over*/
        return UDS_NRC_OUT_OF_RANGE;
    }

    UDS_Request_Frame_t pending_frame = {0};
    pending_frame.NRC = UDS_NRC_PENDING;
    pending_frame.SID_request = request_frame->SID_request; 

    Fdcan_Status_t tx_status = send_response(&pending_frame); //if send fails, the fail will result on flasher side when it does not wait for pending time

    flash_status_t flash_status = flash_erase(APP_STAGING_HEADER_START_ADDR, APP_HEADER_SIZE, BANK2);
    if(flash_status != DRIVER_FLASH_OK){
        return UDS_NRC_PROGRAM_FAIL;
    }

    flash_status = flash_erase(APP_STAGING_START_ADDR, APP_MAX_SIZE, BANK2);
    if(flash_status != DRIVER_FLASH_OK){
        return UDS_NRC_PROGRAM_FAIL;
    }

    block_count = 1;
    download_in_progress = true;
    firmware_bytes_left = request_frame->firmware_size;

    return 0;
}

static uint8_t write_block(const UDS_Request_Frame_t *request_frame) {
    (void)request_frame;
    //TODO: check the counter and length, write the block to flash, update the state
    return UDS_NRC_PROGRAM_FAIL;
}

static uint8_t finish_download(void) {
    //TODO: check that all bytes arrived, check the CRC, write the header, end the download
    return UDS_NRC_PROGRAM_FAIL;
}

/*
    Does the work of a request and fills in the NRC, so the reply is only built once the result is known
*/
static void handle_request(UDS_Request_Frame_t *request_frame) {
    switch(request_frame->SID_request){
        case UDS_SID_RESET : //the reset itself happens after the reply is sent
            if(request_frame->sub_function != UDS_RESET_HARD) {
                request_frame->NRC = UDS_NRC_BAD_SUBFUNCTION;
            }
            break;
        case UDS_SID_SESSION :
            if(request_frame->sub_function == UDS_SESSION_PROGRAMMING) {
                programming = true;
            } else {
                request_frame->NRC = UDS_NRC_BAD_SUBFUNCTION;
            }
            break;
        case UDS_SID_DOWNLOAD :
            request_frame->NRC = start_download(request_frame);
            break;
        case UDS_SID_TRANSFER :
            request_frame->NRC = write_block(request_frame);
            break;
        case UDS_SID_EXIT :
            request_frame->NRC = finish_download();
            break;
        default :
            break;
    }
}

/*
    Waits for the reply to leave the chip, then resets. Resets anyway if it can not be sent
*/
static void reset_after_send(void) {
    uint32_t start_time = HAL_GetTick();

    while(((FDCAN1->TXBAR | FDCAN1->TXBRP) != 0u) && (HAL_GetTick() - start_time < TX_DONE_TIMEOUT_MS));

    NVIC_SystemReset();
}

/*
    Handles one message from the flasher. Call this repeatedly from the main loop
*/
Request_Status_t handle_flasher_instructions(void) {
    UDS_Request_Frame_t request_frame = {0};

    Request_Status_t request_status = build_request_frame(&request_frame);
    if(request_status != REQUEST_FRAME_OK) {
        return request_status; //nothing to reply to
    }

    if(request_frame.NRC == 0u) {
        handle_request(&request_frame);
    }

    Fdcan_Status_t send_status = send_response(&request_frame);

    if((request_frame.SID_request == UDS_SID_RESET) && (request_frame.NRC == 0u)) {
        reset_after_send();
    }

    return (send_status == FDCAN_OK) ? REQUEST_COMPLETE : REQUEST_FAIL;
}