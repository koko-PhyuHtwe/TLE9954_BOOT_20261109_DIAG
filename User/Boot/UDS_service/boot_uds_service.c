#include "boot_uds_service.h"
#include <string.h>

/*
 * 甲方刷写协议按SID限定NRC白名单。0xFF由上位机在无响应时归类，
 * ECU不主动发送。这里是最后一道保护，避免旧分支将白名单外NRC发到总线。
 */
static uint8_t boot_uds_service_normalize_nrc(uint8_t sid, uint8_t nrc)
{
    switch (sid)
    {
        case 0x10U:
            if ((nrc == 0x12U) || (nrc == 0x13U) || (nrc == 0x22U))
            {
                return nrc;
            }
            return 0x22U;

        case 0x31U:
            if ((nrc == 0x01U) || (nrc == 0x12U) || (nrc == 0x13U) ||
                (nrc == 0x22U) || (nrc == 0x24U) || (nrc == 0x31U) ||
                (nrc == 0x33U) || (nrc == 0x72U))
            {
                return nrc;
            }
            return 0x31U;

        case 0x34U:
            if ((nrc == 0x22U) || (nrc == 0x31U) ||
                (nrc == 0x33U) || (nrc == 0x70U))
            {
                return nrc;
            }
            return (nrc == 0x13U) ? 0x31U : 0x22U;

        case 0x36U:
            if ((nrc == 0x24U) || (nrc == 0x31U) || (nrc == 0x71U) ||
                (nrc == 0x72U) || (nrc == 0x73U))
            {
                return nrc;
            }
            return (nrc == 0x13U) ? 0x31U : 0x24U;

        case 0x37U:
            if ((nrc == 0x13U) || (nrc == 0x24U) || (nrc == 0x31U) ||
                (nrc == 0x33U) || (nrc == 0x72U))
            {
                return nrc;
            }
            return 0x24U;

        case 0x11U:
            if ((nrc == 0x12U) || (nrc == 0x13U) ||
                (nrc == 0x22U) || (nrc == 0x7FU))
            {
                return nrc;
            }
            return 0x22U;

        default:
            return nrc;
    }
}

// 重置下载上下文，CRC32初始值设为0xFFFFFFFF
void boot_uds_download_context_reset(boot_uds_download_context_t *context)
{
     if (context != NULL)
    {
        memset(context, 0, sizeof(*context));
        /* 页缓存未填充部分保持0xFF，只有固件最后一页会使用这些填充值。 */
        memset(context->page_buffer, 0xFF, sizeof(context->page_buffer));
        context->page_fill_index = BOOT_UDS_PAGE_BUFFER_INVALID_INDEX;
        context->crc32_state = 0xFFFFFFFFUL;
    }
}

// 清空8字节LIN诊断响应帧，填充0xAA，预设NAD
void boot_uds_service_response_clear(uint8_t response[8])
{
    memset(response, 0xAA, 8U);
    response[0] = BOOT_UDS_NAD;
}

// 构造UDS否定响应报文
// 报文格式：NAD PCI=0x03 0x7F SID NRC AA AA
void boot_uds_service_negative_response(uint8_t sid, uint8_t nrc, uint8_t response[8])
{
    nrc = boot_uds_service_normalize_nrc(sid, nrc);
    boot_uds_service_response_clear(response);
    response[1] = 0x03U;
    response[2] = 0x7FU;
    response[3] = sid;
    response[4] = nrc;
}

// 从字节数组读取大端4字节uint32
uint32_t boot_uds_service_read_u32_be(const uint8_t *data)
{
    return ((uint32_t)data[0] << 24U) |
           ((uint32_t)data[1] << 16U) |
           ((uint32_t)data[2] << 8U) |
           (uint32_t)data[3];
}

// 将uint32以大端格式写入4字节数组
void boot_uds_service_write_u32_be(uint8_t *data, uint32_t value)
{
    data[0] = (uint8_t)(value >> 24U);
    data[1] = (uint8_t)(value >> 16U);
    data[2] = (uint8_t)(value >> 8U);
    data[3] = (uint8_t)value;
}

// 更新CRC32(ISO标准多项式0xEDB88320)，传入下载上下文和待计算数据块
/*
 * 在指定CRC中间状态上继续计算。
 * 新版0x36在LIN帧到达时把3/6字节数据增量加入stream_crc32_state；只有块写入
 * 全部成功后才把这个状态提交到context->crc32_state。这样既缩短块末尾处理时间，
 * 又避免失败块污染后续F002使用的传输CRC。
 */
uint32_t boot_uds_service_crc32_state_update(uint32_t crc_state, const uint8_t *data, uint16_t length)
{
    uint16_t index;
    uint8_t bit;
    uint32_t crc = crc_state;
    for (index = 0U; index < length; ++index)
    {
        crc ^= (uint32_t)data[index];
        for (bit = 0U; bit < 8U; ++bit)
        {
            if ((crc & 1UL) != 0UL)
            {
                crc = (crc >> 1U) ^ 0xEDB88320UL;
            }
            else
            {
                crc >>= 1U;
            }
        }
    }
    return crc;
}

void boot_uds_service_crc32_update(boot_uds_download_context_t *context, const uint8_t *data, uint16_t length)
{
    context->crc32_state = boot_uds_service_crc32_state_update(context->crc32_state, data, length);
}

// 获取最终CRC32结果（末尾异或0xFFFFFFFF）
uint32_t boot_uds_service_crc32_result(const boot_uds_download_context_t *context)
{
    return context->crc32_state ^ 0xFFFFFFFFUL;
}

