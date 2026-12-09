#include "SID34_RequestDownload.h"
#include "../boot_flash.h"

// 0x34请求下载：数据格式，00=无加密无压缩
#define SID34_DATA_FORMAT_PLAIN        (0x00U)
// 地址长度标识：4字节地址 + 4字节长度，固定0x44
#define SID34_ADDRESS_LENGTH_FORMAT_44 (0x44U)
// RequestDownload服务payload固定长度：SID(1)+格式(1)+地址长度标识(1)+地址(4)+长度(4) = 11字节
#define SID34_REQUEST_LENGTH           (11U)

void SID34_RequestDownload_Handle(
    boot_uds_download_context_t *context,
    const uint8_t *payload,
    uint16_t payload_length,
    bool programming_session_active,
    bool erase_precheck_complete,
    uint8_t response[8])
{
    uint32_t start_address;
    uint32_t total_length;

    /*
     * 甲方0x34允许NRC：0x22 / 0x31 / 0x33 / 0x70 / 0xFF
     * 当前无0x27安全认证，暂不返回0x33
     * 0xFF由上位机超时判定，ECU不主动回复
     * 报文格式：34 00 44 Addr(4B) Length(4B)，总长度11字节
     * 甲方白名单无0x13，长度/格式错误统一返回0x31
     */

    // 校验报文长度
    if (payload_length != SID34_REQUEST_LENGTH)
    {
        boot_uds_service_negative_response(BOOT_UDS_SID_REQUEST_DOWNLOAD, BOOT_UDS_NRC_REQUEST_OUT_OF_RANGE, response);
        return;
    }

    // 必须处于编程会话
    if (!programming_session_active)
    {
        boot_uds_service_negative_response(BOOT_UDS_SID_REQUEST_DOWNLOAD, BOOT_UDS_NRC_CONDITIONS_NOT_CORRECT, response);
        return;
    }

    // APP分区擦除预检查必须完成
    if (!erase_precheck_complete)
    {
        boot_uds_service_negative_response(BOOT_UDS_SID_REQUEST_DOWNLOAD, BOOT_UDS_NRC_CONDITIONS_NOT_CORRECT, response);
        return;
    }

    // 已有下载任务正在进行，禁止重复下发34
    if (context->active || context->transfer_complete ||context->block_write_pending || context->finalize_pending)
    {
        boot_uds_service_negative_response(BOOT_UDS_SID_REQUEST_DOWNLOAD, BOOT_UDS_NRC_UPLOAD_DOWNLOAD_NOT_ACCEPTED, response);
        return;
    }

    // 校验DataFormatIdentifier=0x00、AddressAndLengthFormatIdentifier=0x44
    if ((payload[1] != SID34_DATA_FORMAT_PLAIN) || (payload[2] != SID34_ADDRESS_LENGTH_FORMAT_44))
    {
        boot_uds_service_negative_response(BOOT_UDS_SID_REQUEST_DOWNLOAD, BOOT_UDS_NRC_REQUEST_OUT_OF_RANGE, response);
        return;
    }

    // 解析起始地址、总长度（大端）
    start_address = boot_uds_service_read_u32_be(&payload[3]);
    total_length  = boot_uds_service_read_u32_be(&payload[7]);

    // 地址必须是APP起始地址，且整个区间落在APP分区内
    if ((start_address != BOOT_FLASH_APP_START_ADDRESS) || !boot_flash_app_range_is_valid(start_address, total_length))
    {
        boot_uds_service_negative_response(BOOT_UDS_SID_REQUEST_DOWNLOAD, BOOT_UDS_NRC_REQUEST_OUT_OF_RANGE, response);
        return;
    }

    // 全部校验通过，初始化下载上下文
    boot_uds_download_context_reset(context);
    context->active                     = true;
    context->start_address              = start_address;
    context->total_length               = total_length;
    context->next_block_sequence_counter = 1U;
    context->next_flash_write_address   = start_address;

    // 肯定响应：74 20 0F FF，maxNumberOfBlockLength = 0x0FFF
    boot_uds_service_response_clear(response);
    response[1] = 0x04U;
    response[2] = BOOT_UDS_SID_REQUEST_DOWNLOAD + BOOT_UDS_POSITIVE_RESPONSE_OFFSET;
    response[3] = 0x20U;
    response[4] = 0x0FU;
    response[5] = 0xFFU;
}
