#include "SID36_TransferData.h"
#include <string.h>
#include "../boot_flash.h"
#include "ifx_device_headers.h"

/*
 * =============================================================================
 * 0x36 TransferData 双缓冲流式写入设计（2026-11-09）
 * =============================================================================
 *
 * 修改前：
 *   LIN-TP先把一个最大4095字节的UDS请求完整保存到boot_tp_payload；
 *   收到最后一个连续帧后，主循环才把4093字节固件拆成64字节页写入Flash。
 *   因此最后一个连续帧到76 BS之间包含约63/64次页写和回读，响应时间较长。
 *
 * 修改后：
 *   1. LIN接收中断只负责把固件数据填入两个64字节页缓冲，不在中断中写Flash；
 *   2. 某个页缓冲填满后标记READY，主循环把它写入Flash并回读校验；
 *   3. 主循环写Buffer A期间，LIN中断继续向Buffer B填充后续数据；
 *   4. 当前0x36全部接收且相关READY页全部写完后，只返回一次76 BS。
 *
 * 这是单核MCU上的“逻辑并行”：LIN中断和主循环交替执行，不是两个CPU真正并行。
 * Flash底层仍可能短暂关闭中断，因此更快的主机发送速率必须重新做丢帧实测。
 *
 * 一个最大0x36请求的UDS长度为4095字节：
 *   SID 0x36(1) + BSC(1) + 固件数据(4093)。
 * 4093 = 63 * 64 + 61，所以普通满块结束后保留61字节；下一块前3字节
 * 补满同一Flash页。只有整个固件最后一块结束时才用0xFF填充最后不足64字节页。
 * =============================================================================
 */

/* 量产必须为0；置1后，合法0x36会强制返回NRC 0x72。 */
#define BOOT_TEST_FORCE_TRANSFER_FAILURE (0U)
/* 量产必须为0；置1后，第一块0x36完成写入后保持pending，
 * 使下一条0x36稳定返回7F 36 71。 */
#define BOOT_TEST_HOLD_TRANSFER_PENDING (0U)
/*
 * 在两个页缓冲中查找FREE缓冲。
 * 本函数可能在LIN接收中断侧调用；主循环改变READY/WRITING/FREE状态时使用
 * 短临界区，避免中断与主循环同时认领同一个缓冲。
 */
static uint8_t SID36_FindFreeBuffer(const boot_uds_download_context_t *context)
{
    uint8_t index;

    for (index = 0U; index < BOOT_UDS_PAGE_BUFFER_COUNT; ++index)
    {
        if (context->page_state[index] == BOOT_UDS_PAGE_BUFFER_FREE)
        {
            return index;
        }
    }
    return BOOT_UDS_PAGE_BUFFER_INVALID_INDEX;
}

static bool SID36_AnyPagePending(const boot_uds_download_context_t *context)
{
    uint8_t index;

    for (index = 0U; index < BOOT_UDS_PAGE_BUFFER_COUNT; ++index)
    {
        if ((context->page_state[index] == BOOT_UDS_PAGE_BUFFER_READY) ||
            (context->page_state[index] == BOOT_UDS_PAGE_BUFFER_WRITING))
        {
            return true;
        }
    }
    return false;
}

/*
 * 将一个FREE缓冲初始化为FILLING：
 * 预填0xFF是为了固件最后一页不足64字节时可以直接按整页写入；普通0x36块
 * 结束时不会使用这些0xFF，因为不足一页的数据必须保留给下一块继续补齐。
 */
static void SID36_PrepareFillingBuffer(boot_uds_download_context_t *context, uint8_t index)
{
    memset(context->page_buffer[index], 0xFF, BOOT_UDS_FLASH_PAGE_SIZE);
    context->page_fill_length[index] = 0U;
    context->page_state[index] = BOOT_UDS_PAGE_BUFFER_FILLING;
    context->page_fill_index = index;
}

/*
 * 当前页已满（或固件最后一页需要补0xFF）时进入写队列。
 * next_flash_queue_address在“入队”时前移，next_flash_write_address只在真实写入
 * 成功后前移，从而区分“已经分配地址”和“已经提交到Flash”两个状态。
 */
static void SID36_QueueFilledPage(boot_uds_download_context_t *context, uint8_t index)
{
    context->page_address[index] = context->next_flash_queue_address;
    context->next_flash_queue_address += BOOT_UDS_FLASH_PAGE_SIZE;
    context->page_state[index] = BOOT_UDS_PAGE_BUFFER_READY;
    context->page_fill_index = BOOT_UDS_PAGE_BUFFER_INVALID_INDEX;
}

/*
 * 记录当前下载失败并关闭active。失败发生后不再写新的Flash页，但仍允许LIN-TP
 * 把当前请求剩余连续帧接收/丢弃完，最后再向主机返回对应NRC，避免响应插入请求中间。
 */
static void SID36_FailTransfer(boot_uds_download_context_t *context, uint8_t nrc)
{
    context->stream_failure_nrc = nrc;
    context->active = false;
}

/*
 * 收到0x36首帧时调用，只建立本块状态，不执行Flash写入。
 *
 * 保留原版全部入口检查：长度、编程会话、0x34下载状态、忙状态、BSC、剩余长度。
 * 返回true：检查失败，response中已经生成否定响应；
 * 返回false：允许继续接收，后续首帧数据和连续帧数据交给StreamPush。
 */
bool SID36_TransferData_StreamBegin(
    boot_uds_download_context_t *context,
    uint16_t payload_length,
    uint8_t block_sequence_counter,
    bool programming_session_active,
    uint8_t response[8])
{
    uint16_t data_length;
    uint32_t remaining_length;
    uint8_t free_index;

    if ((payload_length < 3U) || (payload_length > BOOT_UDS_MAX_TRANSFER_BLOCK_LENGTH))
    {
        boot_uds_service_negative_response(BOOT_UDS_SID_TRANSFER_DATA, BOOT_UDS_NRC_REQUEST_OUT_OF_RANGE, response);
        return true;
    }
    if (!programming_session_active || !context->active)
    {
        boot_uds_service_negative_response(BOOT_UDS_SID_TRANSFER_DATA, BOOT_UDS_NRC_REQUEST_SEQUENCE_ERROR, response);
        return true;
    }
    if (context->block_write_pending || context->finalize_pending)
    {
        boot_uds_service_negative_response(BOOT_UDS_SID_TRANSFER_DATA, BOOT_UDS_NRC_TRANSFER_DATA_SUSPENDED, response);
        return true;
    }
    if (block_sequence_counter != context->next_block_sequence_counter)
    {
        boot_uds_service_negative_response(BOOT_UDS_SID_TRANSFER_DATA, BOOT_UDS_NRC_WRONG_BLOCK_SEQUENCE, response);
        return true;
    }
    if (context->received_length >= context->total_length)
    {
        boot_uds_service_negative_response(BOOT_UDS_SID_TRANSFER_DATA, BOOT_UDS_NRC_REQUEST_OUT_OF_RANGE, response);
        return true;
    }

    data_length = payload_length - 2U;
    remaining_length = context->total_length - context->received_length;
    if ((data_length > BOOT_UDS_MAX_TRANSFER_DATA_LENGTH) || ((uint32_t)data_length > remaining_length))
    {
        boot_uds_service_negative_response(BOOT_UDS_SID_TRANSFER_DATA, BOOT_UDS_NRC_REQUEST_OUT_OF_RANGE, response);
        return true;
    }

    if (context->page_fill_index == BOOT_UDS_PAGE_BUFFER_INVALID_INDEX)
    {
        if (context->next_flash_queue_address == 0UL)
        {
            context->next_flash_queue_address = context->start_address;
        }
        free_index = SID36_FindFreeBuffer(context);
        if (free_index == BOOT_UDS_PAGE_BUFFER_INVALID_INDEX)
        {
            boot_uds_service_negative_response(BOOT_UDS_SID_TRANSFER_DATA, BOOT_UDS_NRC_TRANSFER_DATA_SUSPENDED, response);
            return true;
        }
        SID36_PrepareFillingBuffer(context, free_index);
    }

    context->pending_block_sequence_counter = block_sequence_counter;
    context->stream_expected_data_length = data_length;
    context->stream_received_data_length = 0U;
    context->stream_final_block = ((context->received_length + data_length) == context->total_length);
    context->stream_failure_nrc = 0U;
    context->stream_crc32_state = context->crc32_state;
    context->stream_receive_complete = false;
    context->stream_receive_active = true;
    context->block_write_pending = true;
    return false;
}

/*
 * 将本次收到的固件字节流放入双页缓冲。
 * 首帧调用时通常传入3字节，连续帧调用时通常传入6字节；函数不依赖LIN帧边界，
 * 因此一个6字节片段可以用前3字节补满旧页、再把后3字节放进新页。
 *
 * CRC使用stream_crc32_state增量计算，只有整个0x36成功后才提交到正式crc32_state，
 * 防止失败块污染最终F002所需的传输CRC。
 */
void SID36_TransferData_StreamPush(
    boot_uds_download_context_t *context,
    const uint8_t *data,
    uint16_t length)
{
    uint16_t offset = 0U;
    uint16_t allowed_length;

    if ((!context->stream_receive_active) || (data == NULL) || (length == 0U))
    {
        return;
    }

    allowed_length = context->stream_expected_data_length - context->stream_received_data_length;
    if (length > allowed_length)
    {
        length = allowed_length;
        SID36_FailTransfer(context, BOOT_UDS_NRC_REQUEST_OUT_OF_RANGE);
    }

    context->stream_crc32_state = boot_uds_service_crc32_state_update(context->stream_crc32_state, data, length);

    /* Flash已经失败时仍消费剩余TP数据，等请求收完后再返回最终NRC。 */
    if (context->stream_failure_nrc != 0U)
    {
        context->stream_received_data_length += length;
        return;
    }

    while (offset < length)
    {
        uint8_t index = context->page_fill_index;
        uint8_t page_remaining;
        uint16_t copy_length;

        if (index == BOOT_UDS_PAGE_BUFFER_INVALID_INDEX)
        {
            index = SID36_FindFreeBuffer(context);
            if (index == BOOT_UDS_PAGE_BUFFER_INVALID_INDEX)
            {
                SID36_FailTransfer(context, BOOT_UDS_NRC_TRANSFER_DATA_SUSPENDED);
                context->stream_received_data_length += (length - offset);
                return;
            }
            SID36_PrepareFillingBuffer(context, index);
        }

        page_remaining = BOOT_UDS_FLASH_PAGE_SIZE - context->page_fill_length[index];
        copy_length = ((length - offset) < page_remaining) ? (length - offset) : page_remaining;
        memcpy(&context->page_buffer[index][context->page_fill_length[index]], &data[offset], copy_length);
        context->page_fill_length[index] += (uint8_t)copy_length;
        context->stream_received_data_length += copy_length;
        offset += copy_length;

        if (context->page_fill_length[index] == BOOT_UDS_FLASH_PAGE_SIZE)
        {
            SID36_QueueFilledPage(context, index);
        }
    }
}

/*
 * LIN-TP最后一个连续帧收齐后调用。
 * 普通块：保留不足64字节的尾部，等待下一个0x36继续填充；
 * 固件最后一块：把不足64字节的尾部按0xFF补齐并加入READY队列。
 * 本函数只标记“接收完成”，76 BS仍由后台Task在所有页完成后生成。
 */
void SID36_TransferData_StreamFinish(boot_uds_download_context_t *context)
{
    uint8_t index;

    if (!context->stream_receive_active)
    {
        return;
    }

    if (context->stream_received_data_length != context->stream_expected_data_length)
    {
        SID36_FailTransfer(context, BOOT_UDS_NRC_TRANSFER_DATA_SUSPENDED);
    }

    /* 固件最后一块结束时，将最后不足64字节的页补0xFF并加入写队列。 */
    if ((context->stream_failure_nrc == 0U) && context->stream_final_block &&
        (context->page_fill_index != BOOT_UDS_PAGE_BUFFER_INVALID_INDEX))
    {
        index = context->page_fill_index;
        if (context->page_fill_length[index] > 0U)
        {
            SID36_QueueFilledPage(context, index);
        }
    }

    context->stream_receive_active = false;
    context->stream_receive_complete = true;
}

/*
 * 连续帧序号错误、新请求打断等情况调用。
 * 新版可能已经把当前块的前几页写入Flash，不能像旧版一样只丢弃RAM缓存后续传；
 * 必须废止当前下载，主机重新执行31擦除、34和36，防止在半写镜像上继续编程。
 */
void SID36_TransferData_StreamAbort(boot_uds_download_context_t *context)
{
    if (!context->block_write_pending)
    {
        return;
    }

    /* 已经可能写入部分APP，必须终止本次下载并要求重新擦除。 */
    context->active = false;
    context->block_write_pending = false;
    context->stream_receive_active = false;
    context->stream_receive_complete = false;
    context->stream_failure_nrc = BOOT_UDS_NRC_TRANSFER_DATA_SUSPENDED;
}

/*
 * 保留统一UDS分发器和LIN单帧0x36的兼容入口。
 * 对完整payload仍复用Begin -> Push -> Finish，确保单帧和多帧使用同一套校验规则。
 */
bool SID36_TransferData_Handle(
    boot_uds_download_context_t *context,
    const uint8_t *payload,
    uint16_t payload_length,
    bool programming_session_active,
    uint8_t response[8])
{
    bool response_ready;

    if (payload == NULL)
    {
        boot_uds_service_negative_response(BOOT_UDS_SID_TRANSFER_DATA, BOOT_UDS_NRC_REQUEST_OUT_OF_RANGE, response);
        return true;
    }

    response_ready = SID36_TransferData_StreamBegin(
        context,
        payload_length,
        (payload_length > 1U) ? payload[1] : 0U,
        programming_session_active,
        response);
    if (response_ready)
    {
        return true;
    }

    SID36_TransferData_StreamPush(context, &payload[2], payload_length - 2U);
    SID36_TransferData_StreamFinish(context);
    return false;
}

/*
 * 主循环后台任务：每次调用最多提交一个READY页，避免长时间占用主循环。
 *
 * 执行顺序：
 *   1. 在短临界区内选择Flash地址最小的READY页并改为WRITING；
 *   2. 退出临界区后调用BootROM写64字节并立即回读校验；
 *   3. 成功后释放为FREE，失败则记录NRC 0x72并停止后续写入；
 *   4. 只有stream_receive_complete且无READY/WRITING页时才提交CRC、长度和BSC；
 *   5. 最终生成唯一一次76 BS。
 *
 * 注意：不能在Flash真正完成前提前返回76，否则之后发生写入失败时已经无法针对
 * 当前0x36返回7F 36 72，会造成主机与ECU对下载进度的理解不一致。
 */
bool SID36_TransferData_Task(boot_uds_download_context_t *context, uint8_t response[8])
{
    boot_flash_status_t status;
    uint8_t index;
    uint8_t selected_index = BOOT_UDS_PAGE_BUFFER_INVALID_INDEX;
    uint32_t selected_address = 0UL;
    uint8_t block_sequence_counter;
    uint8_t failure_nrc;

    if (!context->block_write_pending)
    {
        return false;
    }

#if (BOOT_TEST_FORCE_TRANSFER_FAILURE != 0U)
    SID36_FailTransfer(context, BOOT_UDS_NRC_GENERAL_PROGRAMMING_FAIL);
#endif

    /*
     * 只有当前块尚未失败时才继续写页。发生任一Flash/缓冲故障后，
     * 继续消费剩余TP帧但不再改写Flash，待请求接收结束后统一返回NRC。
     */
    if (context->stream_failure_nrc == 0U)
    {
        /* 选择地址最小的READY页，保证双缓冲始终按Flash地址顺序提交。 */
        __disable_irq();
        for (index = 0U; index < BOOT_UDS_PAGE_BUFFER_COUNT; ++index)
        {
            if ((context->page_state[index] == BOOT_UDS_PAGE_BUFFER_READY) &&
                ((selected_index == BOOT_UDS_PAGE_BUFFER_INVALID_INDEX) ||
                 (context->page_address[index] < selected_address)))
            {
                selected_index = index;
                selected_address = context->page_address[index];
            }
        }
        if (selected_index != BOOT_UDS_PAGE_BUFFER_INVALID_INDEX)
        {
            context->page_state[selected_index] = BOOT_UDS_PAGE_BUFFER_WRITING;
        }
        __enable_irq();

        if (selected_index != BOOT_UDS_PAGE_BUFFER_INVALID_INDEX)
        {
            status = boot_flash_write_page(
                selected_address,
                context->page_buffer[selected_index],
                BOOT_UDS_FLASH_PAGE_SIZE);

            __disable_irq();
            if (status == BOOT_FLASH_STATUS_OK)
            {
                context->next_flash_write_address = selected_address + BOOT_UDS_FLASH_PAGE_SIZE;
                context->page_fill_length[selected_index] = 0U;
                context->page_state[selected_index] = BOOT_UDS_PAGE_BUFFER_FREE;
            }
            else
            {
                context->page_state[selected_index] = BOOT_UDS_PAGE_BUFFER_FREE;
                SID36_FailTransfer(context, BOOT_UDS_NRC_GENERAL_PROGRAMMING_FAIL);
            }
            __enable_irq();
        }
    }

    /* 接收尚未结束时只推进页写入，不生成响应。 */
    if (!context->stream_receive_complete)
    {
        return false;
    }

    failure_nrc = context->stream_failure_nrc;
    if (failure_nrc != 0U)
    {
        context->block_write_pending = false;
        context->stream_receive_complete = false;
        context->active = false;
        boot_uds_service_negative_response(BOOT_UDS_SID_TRANSFER_DATA, failure_nrc, response);
        return true;
    }

    if (SID36_AnyPagePending(context))
    {
        return false;
    }
#if (BOOT_TEST_HOLD_TRANSFER_PENDING != 0U)
    /*
     * 测试专用：Flash页已经写完，但故意不清除block_write_pending，
     * 使后续0x36进入NRC 0x71分支。
     */
    return false;
#endif

    block_sequence_counter = context->pending_block_sequence_counter;
    context->crc32_state = context->stream_crc32_state;
    context->received_length += context->stream_expected_data_length;
    context->next_block_sequence_counter++;
    context->block_write_pending = false;
    context->stream_receive_complete = false;
    context->stream_expected_data_length = 0U;
    context->stream_received_data_length = 0U;

    boot_uds_service_response_clear(response);
    response[1] = 0x02U;
    response[2] = BOOT_UDS_SID_TRANSFER_DATA + BOOT_UDS_POSITIVE_RESPONSE_OFFSET;
    response[3] = block_sequence_counter;
    return true;
}
