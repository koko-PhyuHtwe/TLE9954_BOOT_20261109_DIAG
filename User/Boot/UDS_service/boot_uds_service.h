#ifndef BOOT_UDS_SERVICE_H
#define BOOT_UDS_SERVICE_H

#include <stdbool.h>
#include <stdint.h>
//设备物理地址
#define BOOT_UDS_NAD                          (0x19U)

#define BOOT_UDS_POSITIVE_RESPONSE_OFFSET     (0x40U)
#define BOOT_UDS_MAX_TRANSFER_BLOCK_LENGTH    (0x0FFFU)  // 单个0x36请求的最大UDS总长度：SID + BS + 固件数据 
#define BOOT_UDS_MAX_TRANSFER_DATA_LENGTH     (BOOT_UDS_MAX_TRANSFER_BLOCK_LENGTH - 2U)  //单个0x36最多携带4093字节固件
#define BOOT_UDS_FLASH_PAGE_SIZE              (64U)  //TLE9954 NVM页大小
#define BOOT_UDS_PAGE_BUFFER_COUNT             (2U)   //0x36边接收边写使用的双页缓冲
#define BOOT_UDS_PAGE_BUFFER_INVALID_INDEX     (0xFFU)

#define BOOT_UDS_PAGE_BUFFER_FREE              (0U)
#define BOOT_UDS_PAGE_BUFFER_FILLING           (1U)
#define BOOT_UDS_PAGE_BUFFER_READY             (2U)
#define BOOT_UDS_PAGE_BUFFER_WRITING           (3U)

#define BOOT_UDS_NRC_INCORRECT_LENGTH             (0x13U)    //报文长度错误 / 格式非法
#define BOOT_UDS_NRC_REQUEST_SEQUENCE_ERROR       (0x24U)    //请求时序错误（刷写流程乱序）
#define BOOT_UDS_NRC_CONDITIONS_NOT_CORRECT       (0x22U)    // 条件不满足（最常用）
#define BOOT_UDS_NRC_REQUEST_OUT_OF_RANGE         (0x31U)    //请求参数超出范围
#define BOOT_UDS_NRC_UPLOAD_DOWNLOAD_NOT_ACCEPTED (0x70U)    //不允许上传 / 下载（刷写禁止）
#define BOOT_UDS_NRC_TRANSFER_DATA_SUSPENDED      (0x71U)    //数据传输中止
#define BOOT_UDS_NRC_GENERAL_PROGRAMMING_FAIL     (0x72U)    //编程失败（Flash 擦写异常）
#define BOOT_UDS_NRC_WRONG_BLOCK_SEQUENCE         (0x73U)    //块序号错误（36 传输块）
#define BOOT_UDS_NRC_SUBFUNCTION_SESSION      BOOT_UDS_NRC_CONDITIONS_NOT_CORRECT

typedef struct
{
    bool active;
    bool transfer_complete;
     /*
     * true：31 01 F0 02已经完成CRC32、启动向量和元数据检查。
     * 只有该标志为true，后续11 01才允许复位。
     */
    bool integrity_check_passed;

    uint32_t start_address;
    uint32_t total_length;
    uint32_t received_length;
    uint8_t next_block_sequence_counter;
    uint32_t crc32_state;
    uint32_t completed_crc32;

    /*
     * 当前0x36流式接收/后台写入状态：
     * block_write_pending从首帧校验通过一直保持到76/否定响应生成；
     * stream_receive_active表示LIN-TP仍在接收连续帧；
     * stream_receive_complete表示最后一帧已到，后台可以在页写完后收尾；
     * stream_crc32_state是当前块临时CRC，块成功后才提交到crc32_state。
     */
    bool block_write_pending;
    uint8_t pending_block_sequence_counter;
    volatile bool stream_receive_active;
    volatile bool stream_receive_complete;
    uint16_t stream_expected_data_length;
    volatile uint16_t stream_received_data_length;
    bool stream_final_block;
    volatile uint8_t stream_failure_nrc;
    uint32_t stream_crc32_state;

    /*
     * 两个64字节页缓冲组成流水线：LIN中断填充一个缓冲，主循环写另一个缓冲。
     * page_state状态变化：FREE -> FILLING -> READY -> WRITING -> FREE。
     * page_fill_index指向LIN中断当前正在填充的页；0xFF表示暂时没有可填充页。
     * page_address在页进入READY时固定，保证A/B交替时仍严格按Flash地址顺序写入。
     * 不足一页的数据允许跨越两个0x36块，只有整个固件最后一页才补0xFF。
     */
    uint32_t next_flash_write_address;
    uint32_t next_flash_queue_address;
    volatile uint8_t page_fill_index;
    volatile uint8_t page_state[BOOT_UDS_PAGE_BUFFER_COUNT];
    volatile uint8_t page_fill_length[BOOT_UDS_PAGE_BUFFER_COUNT];
    uint32_t page_address[BOOT_UDS_PAGE_BUFFER_COUNT];
    uint8_t page_buffer[BOOT_UDS_PAGE_BUFFER_COUNT][BOOT_UDS_FLASH_PAGE_SIZE];
    
    /*
     * 现在用于表示31 01 F0 02完整性检查正在后台执行。
     */
    bool finalize_pending;

    /*
     * 暂时保留，避免其他旧代码引用造成编译错误。
     * 新的37/F002流程不再使用上位机下发CRC32。
     */
    uint32_t requested_crc32;

} boot_uds_download_context_t;

void boot_uds_download_context_reset(boot_uds_download_context_t *context);
void boot_uds_service_response_clear(uint8_t response[8]);
void boot_uds_service_negative_response(uint8_t sid, uint8_t nrc, uint8_t response[8]);
uint32_t boot_uds_service_read_u32_be(const uint8_t *data);
void boot_uds_service_write_u32_be(uint8_t *data, uint32_t value);
void boot_uds_service_crc32_update(
    boot_uds_download_context_t *context,
    const uint8_t *data,
    uint16_t length);
uint32_t boot_uds_service_crc32_state_update(
    uint32_t crc_state,
    const uint8_t *data,
    uint16_t length);
uint32_t boot_uds_service_crc32_result(const boot_uds_download_context_t *context);

#endif /* BOOT_UDS_SERVICE_H */
