#ifndef SID36_TRANSFER_DATA_H
#define SID36_TRANSFER_DATA_H

#include "boot_uds_service.h"

#define BOOT_UDS_SID_TRANSFER_DATA (0x36U)

/*
 * 多帧0x36流式生命周期：
 * StreamBegin(首帧校验) -> 多次StreamPush(首帧3字节/连续帧6字节)
 * -> StreamFinish(最后帧) -> SID36_TransferData_Task(页写完后生成76)。
 * StreamAbort用于TP序号错误或请求被打断；Handle保留单帧0x36兼容入口。
 */
bool SID36_TransferData_StreamBegin(
    boot_uds_download_context_t *context,
    uint16_t payload_length,
    uint8_t block_sequence_counter,
    bool programming_session_active,
    uint8_t response[8]);

void SID36_TransferData_StreamPush(
    boot_uds_download_context_t *context,
    const uint8_t *data,
    uint16_t length);

void SID36_TransferData_StreamFinish(boot_uds_download_context_t *context);
void SID36_TransferData_StreamAbort(boot_uds_download_context_t *context);

bool SID36_TransferData_Handle(
    boot_uds_download_context_t *context,
    const uint8_t *payload,
    uint16_t payload_length,
    bool programming_session_active,
    uint8_t response[8]);


bool SID36_TransferData_Task(
    boot_uds_download_context_t *context,
    uint8_t response[8]);

#endif /* SID36_TRANSFER_DATA_H */
