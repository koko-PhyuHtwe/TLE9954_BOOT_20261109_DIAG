#ifndef BOOT_UDS_H
#define BOOT_UDS_H

#include <stdbool.h>
#include <stdint.h>
#include "UDS_service/boot_uds_service.h"

/* 初始化BOOT诊断会话状态 */
void boot_uds_init(void);

/*
 * 处理一帧LIN单帧诊断请求。
 *
 * request：接收到的8字节0x3C数据
 * response：准备通过0x3D发送的8字节数据
 *
 * 返回true：需要发送响应
 * 返回false：忽略该请求
 */
bool boot_uds_process_single_frame( const uint8_t request[8], uint8_t response[8]);

/* 处理已经由LIN传输层完成重组的UDS负载。 */
bool boot_uds_process_payload(
    uint8_t nad,
    const uint8_t *payload,
    uint16_t payload_length,
    uint8_t response[8]);

/* 0x36专用流式入口：LIN-TP每收到一部分固件数据就送入双页缓冲。 */
bool boot_uds_transfer_data_stream_begin(
    uint16_t payload_length,
    uint8_t block_sequence_counter,
    uint8_t response[8]);
void boot_uds_transfer_data_stream_push(const uint8_t *data, uint16_t length);
void boot_uds_transfer_data_stream_finish(void);
void boot_uds_transfer_data_stream_abort(void);


bool boot_uds_task(uint8_t response[8]);

void boot_uds_download_context_get(boot_uds_download_context_t *context);
    
#endif /* BOOT_UDS_H */
