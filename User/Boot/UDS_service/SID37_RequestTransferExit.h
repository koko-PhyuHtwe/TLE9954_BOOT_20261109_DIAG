#ifndef SID37_REQUEST_TRANSFER_EXIT_H
#define SID37_REQUEST_TRANSFER_EXIT_H

#include "boot_uds_service.h"

#define BOOT_UDS_SID_REQUEST_TRANSFER_EXIT (0x37U)

bool SID37_RequestTransferExit_Handle(
    boot_uds_download_context_t *context,
    const uint8_t *payload,
    uint16_t payload_length,
    bool programming_session_active,
    uint8_t response[8]);

bool SID37_RequestTransferExit_Task(
    boot_uds_download_context_t *context,
    uint8_t response[8]);

#endif /* SID37_REQUEST_TRANSFER_EXIT_H */
