#include "SID37_RequestTransferExit.h"
#include <stdint.h>
#include <string.h>
/*
 * 甲方规定：RequestTransferExit请求格式固定为 37
 * 响应：77
 * 0x37不携带CRC32，不写入APP有效标志
 * CRC校验、向量表、APP有效标志统一放到 31 01 F0 02 处理
 */
#define SID37_REQUEST_LENGTH (1U)

// 构造0x37肯定响应
// UDS有效数据：77；LIN响应帧：19 01 77 AA AA AA AA AA
static void SID37_BuildPositiveResponse(uint8_t response[8])
{
    boot_uds_service_response_clear(response);
    response[1] = 0x01U;
    response[2] = BOOT_UDS_SID_REQUEST_TRANSFER_EXIT + BOOT_UDS_POSITIVE_RESPONSE_OFFSET;
}

/*
 * RequestTransferExit服务处理
 * context：下载上下文
 * payload：剥离LIN NAD、PCI后的UDS载荷，合法仅为0x37
 * 返回true：已生成应答，可发送
 * 返回false：无应答（本版本0x37不会返回false）
 */
bool SID37_RequestTransferExit_Handle(
    boot_uds_download_context_t *context,
    const uint8_t *payload,
    uint16_t payload_length,
    bool programming_session_active,
    uint8_t response[8])
{
    // 请求仅允许单字节SID，带其他参数直接判定长度错误
    if ((payload == NULL) || (payload_length != SID37_REQUEST_LENGTH))
    {
        boot_uds_service_negative_response(BOOT_UDS_SID_REQUEST_TRANSFER_EXIT, BOOT_UDS_NRC_INCORRECT_LENGTH, response);
        return true;
    }

    // 未处于编程会话，时序错误；甲方白名单无0x22，返回0x24
    if (!programming_session_active)
    {
        boot_uds_service_negative_response(BOOT_UDS_SID_REQUEST_TRANSFER_EXIT, BOOT_UDS_NRC_REQUEST_SEQUENCE_ERROR, response);
        return true;
    }

    // 支持重复下发0x37，已经完成传输直接回肯定响应，不改动状态
    if (context->transfer_complete)
    {
        SID37_BuildPositiveResponse(response);
        return true;
    }

    // 前置条件校验：已开启下载、无Flash写入任务、无收尾任务、接收长度等于总长度
    if ((!context->active) || context->block_write_pending || context->finalize_pending || (context->received_length != context->total_length))
    {
        boot_uds_service_negative_response(BOOT_UDS_SID_REQUEST_TRANSFER_EXIT, BOOT_UDS_NRC_REQUEST_SEQUENCE_ERROR, response);
        return true;
    }

    // 缓存传输阶段累加得到的CRC32，仅保存期望值，Flash重算校验放在F002
    context->completed_crc32 = boot_uds_service_crc32_result(context);

    // 关闭下载会话，标记传输完成；仅代表0x34/0x36流程走完，不等于APP校验通过
    context->active = false;
    context->transfer_complete = true;

    SID37_BuildPositiveResponse(response);
    return true;
}

/*
 * 本版本0x37无耗时Flash操作，不需要异步后台任务
 * 保留函数仅为兼容boot_uds_task原有调用，F002稳定后可移除该调用
 */
bool SID37_RequestTransferExit_Task( boot_uds_download_context_t *context,uint8_t response[8])
{
    (void)context;
    (void)response;
    return false;
}
