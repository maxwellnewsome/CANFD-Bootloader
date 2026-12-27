#include <stdio.h>
#include "boot_client.h"
#include "fdcan_driver.h"

static Request_Status_t build_request_frame(UDS_Request_Frame_t *request_frame, const Fdcan_Frame_t *rx_frame) {
    Fdcan_Frame_t *rx_frame = {0};

    Fdcan_Status_t status = FDCAN_ReadRxMessage(rx_frame);
    if(status != FDCAN_OK){
        return REQUEST_FAIL;
    }

    uint32_t pci_offset = 0;

    if(rx_frame->data[0] == 0u) {
        request_frame->PCI = rx_frame->data[1]; //long frame
        pci_offset = 1u;
    } else {
        request_frame->PCI = rx_frame->data[0];
    } 

    if((request_frame->PCI == 0) || (request_frame->PCI % 8 != 0)) {
        return REQUEST_FRAME_INVALID;
    }

    request_frame->SID_request = rx_frame->data[1u + pci_offset];

    switch(request_frame->SID_request){
        case UDS_SID_RESET : //fall into reset (same format)

        case UDS_SID_SESSION : 
            request_frame->sub_function = rx_frame->data[2u];
            for(uint32_t i = 3u; i < 8u; i++){
                request_frame->firmware_bytes[i] = 0xCC;
            }
            break;

        case UDS_SID_DOWNLOAD : 
            request_frame->data_format =  rx_frame->data[2u + pci_offset];
            request_frame->size_addr_format = rx_frame->data[3u + pci_offset];
            request_frame->flash_addr = (rx_frame->data[4u + pci_offset] << 24u)     |
                                            (rx_frame->data[5u + pci_offset] << 16u) |
                                            (rx_frame->data[6u + pci_offset] << 8u)  |
                                            (rx_frame->data[7u + pci_offset] << 0u);
            request_frame->firmware_size = (rx_frame->data[8u + pci_offset] << 24u)  |
                                            (rx_frame->data[9u + pci_offset] << 16u) |
                                            (rx_frame->data[10u + pci_offset] << 8u) |
                                            (rx_frame->data[11u + pci_offset] << 0u);
            break;

        case UDS_SID_TRANSFER :
            request_frame->counter = rx_frame->data[2u + pci_offset];
            for(int i = 3u + pci_offset; i < 59 + pci_offset; i++){
                request_frame->firmware_bytes[i - (3u + pci_offset)] = rx_frame->data[i];
            }
            break;

        case UDS_SID_EXIT :
            break;
        default :
            request_frame->NRC = UDS_NRC_UNKNOWN_SERVICE;
            return REQUEST_FRAME_INVALID;
    }

    return REQUEST_FRAME_OK;
}

static void build_response_frame(UDS_Request_Frame_t *request_frame, UDS_Response_Frame_t *response_frame){
    if(request_frame->NRC != 0x0u) {
        response_frame->SID_response = request_frame->SID_request + 40u;

        switch(request_frame->SID_request) {
        case UDS_SID_RESET :
            response_frame->PCI = 0x02u;
            response_frame->sub_function = request_frame->sub_function;
            break;
        case UDS_SID_SESSION : 
            response_frame->PCI = 0x01u;
            response_frame->sub_function = request_frame->sub_function;
            response_frame->normal_time = 0x0032u; //50ms
            response_frame->pending_time = 0x01F4u; //5s
            break;
        case UDS_SID_DOWNLOAD : 
            response_frame->PCI = 0x03u;
            response_frame->size_format = 0x10u; //next field "Max length" is 1 byte long
            response_frame->max_length = 0x3Au; //58 = 1 byte SID, 1 byte counter, 56 firmware bytes
            break;
        case UDS_SID_TRANSFER :
            response_frame->PCI = 0x02u;
            response_frame->counter = request_frame->counter;
            break;
        case UDS_SID_EXIT :
            response_frame->PCI = 0x06u;
            response_frame->sub_function = request_frame->sub_function;
            break;
        }
    } else {
        response_frame->SID_response = request_frame->SID_request; //overwrite the + 40 from above
        response_frame->PCI = 0x03;
        response_frame->NRC = request_frame->NRC;
    }
}

Request_Status_t void build_tx_frame(const UDS_Response_Frame_t *response_frame) {
    Fdcan_Frame_t *tx_frame = {0};
    Fdcan_Status_t status = (&tx_frame);

    if(status != FDCAN_OK){
        return REQUEST_FAIL;
    }

    tx_frame->id = UDS_ID_RESPONSE;
    tx_frame->len = 8u;
    memset(&tx_frame->data, 0xCCu, 8u); //pad beforehand

    tx_frame->data[0] = response_frame->PCI;
    tx_frame->data[1] = response_frame->SID_response;
    
    if(response_frame->NRC != 0x0u){
        switch(response_frame->SID_response){
        case UDS_SID_RESET :
            tx_frame->data[2] = response_frame->sub_function;
            break;
        case UDS_SID_SESSION : 
            tx_frame->data[2] = response_frame->sub_function;
            tx_frame->data[3] = response_frame->normal_time >> 8u;
            tx_frame->data[4] = response_frame->normal_time;
            tx_frame->data[5] = response_frame->pending_time >> 8u;
            tx_frame->data[6] = response_frame->pending_time;
            break;
        case UDS_SID_DOWNLOAD : 
            tx_frame->data[2] = response_frame->size_format;
            tx_frame->data[3] = response_frame->max_length;
            break;
        case UDS_SID_TRANSFER :
            tx_frame->data[2] =  response_frame->counter;
            break;
        case UDS_SID_EXIT :
            break;
        default :
            break;       
        }
    } else {
        tx_frame->data[1] = UDS_NEGATIVE;
        tx_frame->data[2] = response_frame->SID_response;
        tx_frame->data[3] = response_frame->NRC;
    }
}

/*
    builds the tx response message, completes requests, and sends response message
*/

static void handle_request(const Fdcan_Frame_t *tx_frame, const UDS_Request_Frame_t *request_frame) {
    Fdcan_Frame_t *tx_frame = build_tx_frame(response_frame);
    if(request_frame->NRC > 0){
        FDCAN_SendTxMessage(tx_frame); //nothing to do (error)
    }

    switch(request_frame->SID_request){
        case UDS_SID_RESET : 

            NVIC_SystemReset();
            break;
        case UDS_SID_SESSION : 
            break;
        case UDS_SID_DOWNLOAD : 
            break;
        case UDS_SID_TRANSFER :
            break;
        case UDS_SID_EXIT :
            break;
    }
}

Request_Status_t handle_flasher_instructions() {
    UDS_Response_Frame_t *response_frame = {0};
    UDS_Request_Frame_t *request_frame = {0};
    Fdcan_Frame_t *rx_frame = {0};

    Request_Status_t request_status = build_request_frame(request_frame, rx_frame);
    if(request_status != REQUEST_FRAME_OK) {
        return request_status;
    }

    build_response_frame(request_frame, response_frame);



    return request_status;
}

