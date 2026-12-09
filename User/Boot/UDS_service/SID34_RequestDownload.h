#ifndef SID34_REQUEST_DOWNLOAD_H
#define SID34_REQUEST_DOWNLOAD_H

#include "boot_uds_service.h"

#define BOOT_UDS_SID_REQUEST_DOWNLOAD (0x34U)

void SID34_RequestDownload_Handle(
    boot_uds_download_context_t *context,
    const uint8_t *payload,
    uint16_t payload_length,
    bool programming_session_active,
    bool erase_precheck_complete,
    uint8_t response[8]);

#endif /* SID34_REQUEST_DOWNLOAD_H */
