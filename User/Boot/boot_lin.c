#include "boot_lin.h"
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "ifx_device_headers.h"
#include "ifx_lintrx.h"
#include "ifx_linuart.h"
#include "boot_uds.h"
#include "UDS_service/SID11_EcuReset.h"
#include "boot_swd.h"

//=============================================================================
// 二级Bootloader LIN诊断从机驱动
// 协议规范：LIN 2.0 + ISO 15765-2(LIN-TP)，承载UDS诊断固件升级
// 架构设计：中断负责实时收发，主循环处理耗时业务，双缓冲解耦异步操作
//=============================================================================

//--------------------------- 基础配置宏定义 ---------------------------
#define BOOT_LIN_NAD             (0x19U)     // 本设备诊断物理地址，与APP保持一致
#define BOOT_LIN_REQUEST_PID     (0x3CU)     // 诊断请求帧PID：主机发，从机收
#define BOOT_LIN_RESPONSE_PID    (0x7DU)     // 诊断响应帧PID：主机调度，从机回传
#define BOOT_LIN_FRAME_SIZE      (8U)        // LIN标准帧数据段固定8字节
#define BOOT_LIN_TP_MAX_PAYLOAD  (0x0FFFU)   // LIN-TP最大支持4095字节UDS载荷
/*
 * 2026-11-09流式0x36修改：
 * 0x36使用双页缓冲边接收边写，不再占用完整4095字节组包缓存。
 * 其余多帧服务中最长的是31 01 FF 00 44 Addr[4] Length[4]，共13字节，
 * 因此这里只为非0x36请求保留13字节，节省约4KB SRAM。
 * BOOT_LIN_TP_MAX_PAYLOAD仍保持0x0FFF，对外声明的0x36最大块长度没有变化。
 */
#define BOOT_LIN_TP_BUFFER_SIZE  (13U)

//--------------------------- TP层PCI帧类型（ISO15765-2） ---------------------------
#define BOOT_LIN_PCI_TYPE_MASK       (0xF0U)  // PCI类型掩码：取字节高4位
#define BOOT_LIN_PCI_SINGLE_FRAME    (0x00U)  // 单帧：短数据一帧传输，≤6字节有效载荷
#define BOOT_LIN_PCI_FIRST_FRAME     (0x10U)  // 首帧：多帧第一帧，携带总数据长度
#define BOOT_LIN_PCI_CONSECUTIVE     (0x20U)  // 连续帧：多帧后续数据，带帧序号

//=============================================================================
// 全局状态变量
//=============================================================================
// 实时收发状态（中断与主循环共享，加volatile防止编译器优化）
static volatile uint8_t boot_last_pid;          // 最新收到的帧PID，中断中更新
static volatile bool boot_response_pending;     // 响应就绪标记：有数据等待发送
static uint8_t boot_response_data[BOOT_LIN_FRAME_SIZE]; // 待发送的8字节响应帧

// 延迟响应缓冲（主循环业务→中断发送，双缓冲防覆盖）
static volatile bool boot_deferred_response_ready;     // 异步业务响应就绪标记
static uint8_t boot_deferred_response_data[BOOT_LIN_FRAME_SIZE]; // 异步响应数据缓存

// LIN-TP多帧接收状态机
static bool boot_tp_receiving;             // 是否处于多帧接收中
static uint16_t boot_tp_total_length;      // 首帧声明的总数据长度
static uint16_t boot_tp_received_length;   // 已累计接收的字节数
static uint8_t boot_tp_next_sequence;      // 下一个期待的连续帧序号
static uint8_t boot_tp_payload[BOOT_LIN_TP_BUFFER_SIZE]; // 多帧重组后的完整载荷
/*
 * true表示当前LIN-TP报文为0x36：数据不会复制到boot_tp_payload，而是每帧直接
 * 送入SID36双页缓冲。false表示31/34等短多帧服务，仍按原方式完整组包后分发。
 */
static bool boot_tp_streaming_transfer;

//=============================================================================
// 内部工具函数
//=============================================================================

/**
 * 计算LIN经典校验和
 * 规范要求：诊断帧(0x3C/0x3D)强制使用经典校验，仅对数据段计算，PID不参与
 * @param data  帧数据首地址
 * @param length 数据长度
 * @return 8位校验和结果
 */
static uint8_t boot_lin_classic_checksum(const uint8_t *data, uint8_t length)
{
    uint16_t sum = 0U;
    uint8_t index;

    // 模255累加：超过0xFF则减去0xFF，等价于对255取模
    for (index = 0U; index < length; ++index)
    {
        sum += data[index];
        if (sum > 0xFFU) sum -= 0xFFU;
    }
    return (uint8_t)(~sum); // 最终按位取反，符合LIN规范
}

/**
 * 判断是否为Flash擦除完成的周期上报响应
 * 设计目的：擦除状态响应是持续刷新的，允许被新响应覆盖，避免占用缓冲
 * @param response 8字节响应帧数据
 * @return true=擦除状态响应，可覆盖；false=普通响应，需保护
 */
static bool boot_lin_is_erase_complete_response(const uint8_t response[8])
{
    return (response[0] == BOOT_LIN_NAD) &&
           (response[1] == 0x05U) &&
           (response[2] == 0x71U) &&
           (response[3] == 0x01U) &&
           (response[4] == 0xFFU) &&
           (response[5] == 0x00U) &&
           (response[6] == 0x00U);
}

/*
 * 终止当前LIN-TP接收。
 * 对普通短服务只清接收状态；对流式0x36还要通知UDS层废止下载上下文，因为
 * 前面的64字节页可能已经写入APP，不能把下一条请求接在半写镜像后继续处理。
 */
static void boot_lin_tp_abort(void)
{
    if (boot_tp_streaming_transfer)
    {
        boot_uds_transfer_data_stream_abort();
    }
    boot_tp_receiving = false;
    boot_tp_streaming_transfer = false;
}

//=============================================================================
// 协议解析核心：请求帧解析与响应准备
//=============================================================================

/**
 * 解析收到的诊断请求帧，处理TP组包，调用UDS层生成响应
 * @param request 8字节请求帧数据
 */
static void boot_lin_prepare_response(const uint8_t *request)
{
    uint8_t pci_type;

    // NAD地址过滤：非本设备地址直接丢弃
    if (request[0] != BOOT_LIN_NAD) return;

    // 响应保护：上一帧响应未发出时，仅允许覆盖擦除状态响应
    if (boot_response_pending)
    {
        if (!boot_lin_is_erase_complete_response(boot_response_data)) return;
        boot_response_pending = false;
    }
    // 同步清理延迟缓冲中的过期擦除状态
    if (boot_deferred_response_ready &&  boot_lin_is_erase_complete_response(boot_deferred_response_data))
    {
        boot_deferred_response_ready = false;
    }

    // 提取PCI帧类型（高4位）
    pci_type = request[1] & BOOT_LIN_PCI_TYPE_MASK;

    // 1. 单帧：短数据直接处理
    if (pci_type == BOOT_LIN_PCI_SINGLE_FRAME)
    {
        boot_lin_tp_abort(); // 重置可能残留的多帧接收状态
        boot_response_pending = boot_uds_process_single_frame(request, boot_response_data);
        return;
    }

    // 2. 首帧：启动多帧接收，读取总长度
    if (pci_type == BOOT_LIN_PCI_FIRST_FRAME)
    {
        // 12位总长度：低4位+第二字节
        uint16_t total_length = ((uint16_t)(request[1] & 0x0FU) << 8U) | (uint16_t)request[2];

        boot_lin_tp_abort();
        // 长度合法性校验：≤6字节应使用单帧，超最大载荷直接丢弃
        if ((total_length <= 6U) || (total_length > BOOT_LIN_TP_MAX_PAYLOAD)) return;

        /*
         * 首帧携带5字节UDS数据。
         * 对最大0x36，5字节依次是：36、BSC、固件Data[0..2]。
         * 先用36/BSC/总长度建立块状态，再把3字节固件立即推入页缓冲；
         * 其他SID继续复制到13字节普通TP缓存，保持原来的完整组包处理方式。
         */
        boot_tp_streaming_transfer = (request[3] == 0x36U);
        if (boot_tp_streaming_transfer)
        {
            boot_response_pending = boot_uds_transfer_data_stream_begin( total_length, request[4], boot_response_data);
            if (boot_response_pending)
            {
                boot_tp_streaming_transfer = false;
                return;
            }
            boot_uds_transfer_data_stream_push(&request[5], 3U);
        }
        else
        {
            if (total_length > BOOT_LIN_TP_BUFFER_SIZE)
            {
                return;
            }
            memcpy(boot_tp_payload, &request[3], 5U);
        }
        boot_tp_total_length = total_length;
        boot_tp_received_length = 5U;
        boot_tp_next_sequence = 1U;
        boot_tp_receiving = true;
        return;
    }

    // 3. 连续帧：拼接多帧数据
    if (pci_type == BOOT_LIN_PCI_CONSECUTIVE)
    {
        uint16_t remaining;
        uint16_t copy_length;

        // 异常校验：未在接收中 / 帧序号不匹配，直接终止接收
        if ((!boot_tp_receiving) || ((request[1] & 0x0FU) != boot_tp_next_sequence))
        {
            boot_lin_tp_abort();
            return;
        }

        // 计算本次拷贝长度，最后一帧不足6字节按实际长度拷贝
        remaining = boot_tp_total_length - boot_tp_received_length;
        copy_length = (remaining < 6U) ? remaining : 6U;
        if (boot_tp_streaming_transfer)
        {
            /* 0x36连续帧每帧最多携带6字节固件，直接进入双页缓冲。 */
            boot_uds_transfer_data_stream_push(&request[2], copy_length);
        }
        else
        {
            memcpy(&boot_tp_payload[boot_tp_received_length], &request[2], copy_length);
        }

        // 更新接收长度与序号，序号模16循环（ISO 15765-2规范）
        boot_tp_received_length += copy_length;
        boot_tp_next_sequence = (boot_tp_next_sequence + 1U) & 0x0FU;

        // 收满总长度：多帧重组完成，提交UDS层处理
        if (boot_tp_received_length >= boot_tp_total_length)
        {
            boot_tp_receiving = false;
            if (boot_tp_streaming_transfer)
            {
                /*
                 * 这里只通知SID36“当前块接收完毕”；不立即构造76。
                 * 76由主循环确认所有READY页写入并回读成功后产生。
                 */
                boot_tp_streaming_transfer = false;
                boot_uds_transfer_data_stream_finish();
            }
            else
            {
                boot_response_pending = boot_uds_process_payload(
                    request[0], boot_tp_payload, boot_tp_total_length, boot_response_data);
            }
        }
    }
}

//=============================================================================
// 响应发送函数
//=============================================================================

/**
 * 触发LIN诊断响应帧发送
 * 触发时机：中断检测到主机下发0x3D响应PID时调用
 * 实现：软件计算经典校验和，填充发送寄存器，软件触发发送
 */
static void boot_lin_send_response(void)
{
    uint8_t checksum;
    checksum = boot_lin_classic_checksum(boot_response_data, BOOT_LIN_FRAME_SIZE);

    // 清空发送计数器
    LINUART->UARTCLR.bit.TCNT = 1U;

    // 填充8字节数据到发送寄存器组
    LINUART->TBANK0.bit.TDATA0 = boot_response_data[0];
    LINUART->TBANK0.bit.TDATA1 = boot_response_data[1];
    LINUART->TBANK0.bit.TDATA2 = boot_response_data[2];
    LINUART->TBANK0.bit.TDATA3 = boot_response_data[3];
    LINUART->TBANK1.bit.TDATA4 = boot_response_data[4];
    LINUART->TBANK1.bit.TDATA5 = boot_response_data[5];
    LINUART->TBANK1.bit.TDATA6 = boot_response_data[6];
    LINUART->TBANK1.bit.TDATA7 = boot_response_data[7];

    // 第9字节填充软件计算的经典校验和
    LINUART->TBANK2.bit.TDATA8 = checksum;
    // 设置发送总长度：8字节数据 + 1字节校验 = 9字节
    LINUART->UARTCTRL.bit.TCNTHD = 9U;
    // 软件触发发送
    LINUART->UARTTRG.bit.TXTRGSW = 1U;

    boot_response_pending = false;
}

//=============================================================================
// 对外接口：初始化
//=============================================================================

/**
 * LIN模块初始化
 * 流程：清理APP残留状态 → 配置收发器与LINUART外设 → 配置PID滤波 → 开启中断
 * 设计：仅开放诊断PID，其余帧硬件过滤，降低CPU占用与干扰
 */
void boot_lin_init(void)
{
    // LIN收发器配置
    const ifx_lintrx_cfg_t lintrx_cfg =
    {
        .txd_input_selection   = LINTRX_CTRL_TXDSEL_TXDE,
        .lin_bus_slope         = LINTRX_CTRL_SLOPE_NORMAL,
        .txd_timout_monitoring = false,
        .suspend_monitoring    = false,
    };

    // LINUART外设完整配置
    const ifx_linuart_cfg_t linuart_cfg =
    {
        .global_cfg =
        {
            .mode_sel       = LINUART_GLOBCFG_MODE_LINRESPONDER, // LIN从机响应模式
            .rxd_sel        = LINUART_GLOBCFG_RXDSEL_RXDB,
            .txd_sel        = LINUART_GLOBCFG_TXDSEL_TXDB,
            .tx_trig_sel    = LINUART_GLOBCFG_TXTRGSEL_SWTXTRIG, // 软件触发发送
            .rx_toggled_sel = LINUART_GLOBCFG_RXTGGLSEL_FALLING,
            .filt_dur       = LINUART_GLOBCFG_FILT_ZERO,
            .suspend_sel    = LINUART_GLOBCFG_SUSPEND_OFF,
            .recp_en        = LINUART_GLOBCTRL_RECEN_DISABLED,
            .coll_detect_en = LINUART_GLOBCTRL_COLLDETEN_DISABLED,
            .sw_rxd_val     = LINUART_GLOBCTRL_SWRXD_DOMINANT,
            .sw_txd_val     = LINUART_GLOBCTRL_SWTXD_DOMINANT,
            .auto_br_en     = LINUART_GLOBCTRL_ADJBREN_DISABLED,
            .brk_detect_en  = LINUART_GLOBCTRL_BRKDETEN_DISABLED,
            .sync_en        = LINUART_GLOBCTRL_SYNCEN_DISABLED
        },
        .baudrate_cfg =
        {
            .pre_div    = LINUART_BRCFG_PRE_ONE,
            .frac_div_p = 32U,
            .frac_div_q = 2083U // 配置标准LIN波特率10.417kbps
        },
        .uart_cfg =
        {
            .smpl_pt            = 15U,
            .over_smpl_rate     = LINUART_UARTCFG_OSR_OSR32, // 32倍过采样
            .recp_cnt_auto_wrap = LINUART_UARTCFG_RAUTWRP_AUTOWRAPPING,
            .tx_cnt_auto_wrap   = LINUART_UARTCFG_TAUTWRP_AUTOWRAPPING,
            .tx_cnt_th          = 1U,
            .rx_cnt_th          = 1U,
            .rx_busy_gate_en    = LINUART_UARTCTRL_RBSYGTEN_DISABLED,
            .recp_seq_gate_en   = LINUART_UARTCTRL_RSEQGTEN_DISABLED,
            .rx_dom_gate_en     = LINUART_UARTCTRL_RXDOMGTEN_DISABLED,
            .trig_pending_en    = LINUART_UARTCTRL_TRGPENDEN_DISABLED
        },
        .lin_cfg =
        {
            .brk_len        = 13U,
            .brk_delim      = 1U,
            .auto_chksum_en = LINUART_LINCFG_AUTCHKSEN_AUTO,
            .brk_th         = 20U,
            .brk_time_out   = 126U,
            .sync_deviation = 16U,
            .chksum_typ     = LINUART_LINCTRL_CHKSTYPE_ENHANCED
        },
        .timer_cfg =
        {
            .tick_sel             = LINUART_TIMCFG_TICKSEL_BITCLK,
            .trig_sel             = LINUART_TIMCFG_TRGSEL_EOFSYNC,
            .capture0_trig_sel    = LINUART_TIMCFG_CAP0TRGSEL_EOFPID,
            .single_shot_capture0 = LINUART_TIMCFG_SSCAP0_DISABLED,
            .capture1_trig_sel    = LINUART_TIMCFG_CAP1TRGSEL_EOFPID,
            .single_shot_capture1 = LINUART_TIMCFG_SSCAP1_DISABLED,
            .period_val           = 255U,
            .timer_en             = LINUART_TIMCTRL_TIMEN_DISABLED
        }
    };

    // 初始化UDS协议层
    boot_uds_init();

    // 初始化全局状态变量
    boot_last_pid = 0U;
    boot_response_pending = false;
    boot_deferred_response_ready = false;
    boot_tp_receiving = false;
    boot_tp_total_length = 0U;
    boot_tp_received_length = 0U;
    boot_tp_next_sequence = 1U;
    boot_tp_streaming_transfer = false;

    //--------------------------- 清理APP残留状态 ---------------------------
    // 清除LIN收发器中断与挂起
    LINTRX->IEN.reg = IFX_LINTRX_IEN_RESET;
    LINTRX->ISC.reg = IFX_LINTRX_ISC_CLR;
    NVIC_DisableIRQ(LINTRX_INP0_IRQn);
    NVIC_ClearPendingIRQ(LINTRX_INP0_IRQn);

    // 清除LINUART所有通道中断与挂起
    LINUART->IEN.reg = IFX_LINUART_IEN_RESET;
    LINUART->ISC.reg = IFX_LINUART_ISC_CLEAR;
    NVIC_DisableIRQ(LINUART_INP0_IRQn);
    NVIC_DisableIRQ(LINUART_INP1_IRQn);
    NVIC_DisableIRQ(LINUART_INP2_IRQn);
    NVIC_DisableIRQ(LINUART_INP3_IRQn);
    NVIC_ClearPendingIRQ(LINUART_INP0_IRQn);
    NVIC_ClearPendingIRQ(LINUART_INP1_IRQn);
    NVIC_ClearPendingIRQ(LINUART_INP2_IRQn);
    NVIC_ClearPendingIRQ(LINUART_INP3_IRQn);

    //--------------------------- 外设初始化 ---------------------------
    ifx_lintrx_init(LINTRX, &lintrx_cfg);
    ifx_linuart_init(LINUART, &linuart_cfg);
    ifx_lintrx_operating_mode_set(LINTRX, LINTRX_CTRL_MODE_NORMAL);

    //--------------------------- PID硬件滤波 ---------------------------
    // 仅开放诊断请求(0x3C)和诊断响应(0x3D)，其余帧硬件丢弃
    LINUART->PIDFILTER0.reg = 0xFFFFFFFFUL;
    LINUART->PIDFILTER1.reg = IFX_LINUART_PIDFILTER1_PID60_MSK |
                             IFX_LINUART_PIDFILTER1_PID61_MSK;

    // 预设接收帧长8字节，开启接收器
    ifx_linuart_rx_prepare(LINUART, IFX_LINUART_SIZE_8);
    ifx_linuart_recp_en(LINUART);

    // 强制软件触发发送、关闭硬件自动校验，校验和由软件填充第9字节
    LINUART->GLOBCFG.bit.TXTRGSEL = 0U;
    LINUART->LINCFG.bit.AUTCHKSEN = 0U;

    //--------------------------- 中断配置 ---------------------------
    // 使能三个核心中断：帧头到达、完整帧接收、发送完成
    ifx_linuart_intr_en(LINUART, IFX_LINUART_INTR_EOFCHKS);
    ifx_linuart_intr_en(LINUART, IFX_LINUART_INTR_EOFPID);
    ifx_linuart_intr_en(LINUART, IFX_LINUART_INTR_EOFTSEQ);

    // 中断路由到节点1
    LINUART->IPTR.bit.EOFCHKS = LINUART_IPTR_EOFCHKS_NODE1;
    LINUART->IPTR.bit.EOFPID  = LINUART_IPTR_EOFPID_NODE1;
    LINUART->IPTR.bit.EOFTSEQ = LINUART_IPTR_EOFTSEQ_NODE1;

    // 配置中断优先级，开启中断
    NVIC_SetPriority(LINUART_INP1_IRQn, 3U);
    NVIC_EnableIRQ(LINUART_INP1_IRQn);
}

//=============================================================================
// 对外接口：主循环任务
//=============================================================================

/**
 * LIN主循环任务，非阻塞，需在主循环高频调用
 * 功能：处理UDS异步业务（Flash擦写等耗时操作），双缓冲搬运响应数据
 */
void boot_lin_task(void)
{
    // 处理UDS异步任务，生成延迟响应
    if (!boot_deferred_response_ready)
    {
        if (boot_uds_task(boot_deferred_response_data))
        {
            boot_deferred_response_ready = true;
        }
    }

    // 临界区：将延迟响应搬到发送缓冲
    // 规则：必须等上一帧响应发送完成，才能更新发送缓冲，防止覆盖丢包
    __disable_irq();
    if (boot_deferred_response_ready && !boot_response_pending)
    {
        memcpy(boot_response_data, boot_deferred_response_data, BOOT_LIN_FRAME_SIZE);
        boot_response_pending = true;
        boot_deferred_response_ready = false;
    }
    __enable_irq();
}

//=============================================================================
// 中断服务函数
//=============================================================================

/**
 * LINUART通道1中断服务函数
 * 三个中断源按优先级处理：PID帧头优先 → 发送完成 → 完整帧接收 → PID帧头清标触发发送
 * 注意：函数名必须与启动文件中断向量表一致
 */
void LINUART_1_Handler(void)
{
    //--------------------------- 1. PID帧头事件（优先处理） ---------------------------
    // 目的：在数据段到达前完成校验模式切换，保证硬件校验正确
    if (ifx_linuart_intr_eof_pid_is_pending(LINUART, IFX_LINUART_INTR_NODE_PTR_1))
    {
        boot_last_pid = (uint8_t)LINUART->LINREC.bit.RPID;

        // 动态切换校验和类型：诊断帧用经典校验，其余用增强校验
        LINUART->LINCTRL.bit.CHKSTYPE =
            ((boot_last_pid == BOOT_LIN_REQUEST_PID) ||
             (boot_last_pid == BOOT_LIN_RESPONSE_PID))
                ? LINUART_LINCTRL_CHKSTYPE_CLASSICAL
                : LINUART_LINCTRL_CHKSTYPE_ENHANCED;

        // 接收帧开启硬件自动校验；响应帧关闭硬件校验，用软件填充第9字节
        LINUART->LINCFG.bit.AUTCHKSEN =
            (boot_last_pid == BOOT_LIN_RESPONSE_PID)
                ? LINUART_LINCFG_AUTCHKSEN_BUFFERED
                : LINUART_LINCFG_AUTCHKSEN_AUTO;
    }

    //--------------------------- 2. 发送完成事件 ---------------------------
    // 目的：确保响应帧已发出后，再执行复位等后续动作，避免主机收不到响应
    if (ifx_linuart_intr_eof_tx_seq_is_pending(LINUART, IFX_LINUART_INTR_NODE_PTR_1))
    {
        ifx_linuart_intr_status_clr(LINUART, IFX_LINUART_INTR_EOFTSEQ);

        // 发送完成回调：接口功能关闭时不保留BootROM管理代码。
#if (BOOT_FEATURE_INTERFACE_CONTROL != 0U)
        boot_interface_response_transmitted();
#endif
        // ECU复位回调始终保留。
        SID11_EcuReset_ResponseTransmitted();
    }

    //--------------------------- 3. 完整帧接收事件 ---------------------------
    // 目的：校验通过后，解析请求帧数据
    if (ifx_linuart_intr_eof_chks_is_pending(LINUART, IFX_LINUART_INTR_NODE_PTR_1))
    {
        ifx_linuart_buf_t receive_buffer;
        uint8_t request_data[BOOT_LIN_FRAME_SIZE];

        ifx_linuart_intr_status_clr(LINUART, IFX_LINUART_INTR_EOFCHKS);

        // 仅处理诊断请求PID且校验和正确的帧
        if ((boot_last_pid == BOOT_LIN_REQUEST_PID) && (LINUART->GLOBSTAT.bit.CHKSOK != 0U))
        {
            // 读取接收寄存器，拼接为连续8字节
            ifx_linuart_rx_data_read(LINUART, &receive_buffer, IFX_LINUART_SIZE_8);
            memcpy(&request_data[0], &receive_buffer.bank0, 4U);
            memcpy(&request_data[4], &receive_buffer.bank1, 4U);

            // 解析请求并准备响应
            boot_lin_prepare_response(request_data);
        }
    }

    //--------------------------- 4. PID帧头清标 + 触发响应发送 ---------------------------
    // 目的：检测到响应PID且有就绪响应时，触发软件发送
    if (ifx_linuart_intr_eof_pid_is_pending(LINUART, IFX_LINUART_INTR_NODE_PTR_1))
    {
        ifx_linuart_intr_status_clr(LINUART, IFX_LINUART_INTR_EOFPID);
        boot_last_pid = (uint8_t)LINUART->LINREC.bit.RPID;

        // 主机调度响应帧，且有就绪响应，触发发送
        if ((boot_last_pid == BOOT_LIN_RESPONSE_PID) && boot_response_pending)
        {
            boot_lin_send_response();
        }
    }
}
