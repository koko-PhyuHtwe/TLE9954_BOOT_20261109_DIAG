/* ============================================================================
 * boot_uds.c  BOOT 层 UDS 诊断服务实现（LIN 单帧 + 长载荷统一入口）
 *
 * 处理链路：LIN 收发 -> boot_uds_process_xxx() -> 各 SID 处理函数
 *           -> 异步任务 boot_uds_task()（主循环周期调用）-> 生成最终响应
 *
 * 约定：
 *   1. 耗时 Flash 操作（擦除、页写入、CRC 扫描）一律不进中断，由主循环分步执行，
 *      中断侧只置标志、暂存数据。
 *   2. 需要异步执行的请求返回 false（暂不响应），任务完成后 boot_uds_task() 返回 true，
 *      由 LIN 层发出最终响应。
 *   3. 响应缓冲区固定 8 字节，未用字节填 0xAA，response[0] 固定为 NAD。
 *
 * 说明：仅整理注释与格式，未改动任何代码逻辑。
 * ========================================================================== */

#include "boot_uds.h"
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "boot_flash.h"
#include "boot_uds_service.h"
#include "UDS_service/SID11_EcuReset.h"
#include "UDS_service/SID34_RequestDownload.h"
#include "UDS_service/SID36_TransferData.h"
#include "UDS_service/SID37_RequestTransferExit.h"
#include "boot_swd.h"

/* ---------------- 测试开关（量产固件必须为 0） ---------------- */
#define BOOT_TEST_FORCE_ERASE_FAILURE  0U           // 非0：不调真实擦除，直接模拟擦除失败
#define BOOT_TEST_FORCE_INTEGRITY_FAILURE_MODE  0U  // 0：正常检查；1：强制CRC32失败；2：强制启动向量失败

#if (BOOT_TEST_FORCE_INTEGRITY_FAILURE_MODE > 2U)
#error "Invalid BOOT_TEST_FORCE_INTEGRITY_FAILURE_MODE"
#endif

/* ---------------- UDS 服务标识与通用子功能 ---------------- */
#define BOOT_UDS_SID_SESSION_CONTROL  0x10U  // 会话控制服务
#define BOOT_UDS_SID_ROUTINE_CONTROL  0x31U  // 例程控制服务
#define BOOT_UDS_PROGRAMMING_SESSION  0x02U  // 编程会话子功能
#define BOOT_UDS_START_ROUTINE        0x01U  // 启动例程子功能

/* 自定义例程ID：APP区域擦除例程（高字节、低字节） */
#define BOOT_UDS_ROUTINE_ERASE_APP_HIGH      (0xFFU)
#define BOOT_UDS_ROUTINE_ERASE_APP_LOW       (0x00U)

/* SWD/BSL 接口例程只在统一功能开关开启时才编入最终固件 */
#if (BOOT_FEATURE_INTERFACE_CONTROL != 0U)
/* SWD 控制例程ID：F1A0 */
#define BOOT_UDS_ROUTINE_SWD_HIGH            (0xF1U)
#define BOOT_UDS_ROUTINE_SWD_LOW             (0xA0U)

/* BootROM BSL 控制例程ID：F1A1，与 SWD 例程分离，避免误操作接口 */
#define BOOT_UDS_ROUTINE_BSL_HIGH            (0xF1U)
#define BOOT_UDS_ROUTINE_BSL_LOW             (0xA1U)
#endif

/* CheckProgrammingIntegrity 例程：31 01 F0 02 */
#define BOOT_UDS_ROUTINE_INTEGRITY_HIGH (0xF0U)
#define BOOT_UDS_ROUTINE_INTEGRITY_LOW  (0x02U)

/* F002 结果码：00 通过（CRC32 与启动向量均正常），01 失败 */
#define BOOT_UDS_INTEGRITY_RESULT_PASS   (0x00U)
#define BOOT_UDS_INTEGRITY_RESULT_FAIL   (0x01U)

/* BSL/SWD 在 UDS 层共用动作值，底层再翻译成 BootROM 操作码 */
#if (BOOT_FEATURE_INTERFACE_CONTROL != 0U)
#define BOOT_UDS_INTERFACE_DISABLE           (0x01U)
#define BOOT_UDS_INTERFACE_ENABLE            (0x02U)
#endif

/* UDS 否定响应码 NRC */
#define BOOT_UDS_NRC_SERVICE_NOT_SUPPORTED     (0x11U)
#define BOOT_UDS_NRC_SUBFUNCTION_NOT_SUPPORTED (0x12U)

/* ---------------- APP Flash 分区参数（结束地址为开区间） ---------------- */
#define BOOT_APP_START_ADDRESS               (0x12003000UL)
#define BOOT_APP_END_ADDRESS                 (0x12010800UL)
#define BOOT_FLASH_SECTOR_SIZE               (0x800UL)

#define BOOT_UDS_ERASE_REQUEST_LENGTH       (13U)    // 31 01 FF 00 44 A[4] L[4]
#define BOOT_UDS_ADDRESS_LENGTH_FORMAT      (0x44U)  // 4字节地址 + 4字节长度
#define BOOT_APP_LENGTH                     (BOOT_APP_END_ADDRESS - BOOT_APP_START_ADDRESS)

/* ---------------- 模块内部状态 ---------------- */
static bool boot_programming_session_active;              // 编程会话标记，上电默认关闭
static volatile bool boot_erase_requested;                // 擦除请求，中断置位、主循环执行
static bool boot_erase_started;                           // 擦除已启动，区分首步与分步推进
static bool boot_erase_precheck_complete;                 // APP擦除（预检查+执行）完成标志
static boot_uds_download_context_t boot_download_context; // 下载上下文：地址、长度、块序号、CRC

/* ---------------- 响应缓冲区工具 ---------------- */

/* 清空响应缓冲区：整帧填 0xAA，并预设 NAD。
 * response：8 字节输出缓冲区
 */
static void boot_uds_response_clear(uint8_t response[8])
{
    memset(response, 0xAA, 8U);      // 无效数据占位
    response[0] = BOOT_UDS_NAD;      // 首字节固定为节点地址
}

/* 构造 UDS 否定响应，报文格式：NAD PCI(0x03) 7F SID NRC AA AA
 * request_sid：原始请求 SID
 * nrc：否定响应码
 * response：8 字节输出缓冲区
 */
static void boot_uds_build_negative_response(uint8_t request_sid, uint8_t nrc, uint8_t response[8])
{
    boot_uds_service_negative_response(request_sid, nrc, response);
}

/* 校验 APP 分区区间合法性：起止地址均需扇区对齐，且固定 27 个扇区（54KB）。
 * 返回 true 表示区间合法
 */
static bool boot_uds_app_range_is_valid(void)
{
    uint32_t app_size;

    if (BOOT_APP_START_ADDRESS >= BOOT_APP_END_ADDRESS)            // 区间反向，非法
    {
        return false;
    }
    if ((BOOT_APP_START_ADDRESS % BOOT_FLASH_SECTOR_SIZE) != 0UL)  // 起始地址未按扇区对齐
    {
        return false;
    }
    if ((BOOT_APP_END_ADDRESS % BOOT_FLASH_SECTOR_SIZE) != 0UL)    // 结束地址未按扇区对齐
    {
        return false;
    }

    app_size = BOOT_APP_END_ADDRESS - BOOT_APP_START_ADDRESS;
    /* 必须正好 27 个扇区，每扇区 2KB，合计 54KB */
    if (app_size != (27UL * BOOT_FLASH_SECTOR_SIZE))
    {
        return false;
    }

    return true;
}

/* ---------------- 具体服务处理 ---------------- */

/* 统一分发器在例程控制实现之前定义，因此先声明 0x31 处理函数。 */
static bool boot_uds_handle_routine_control(const uint8_t *payload,
                                            uint16_t payload_length,
                                            uint8_t response[8]);

/* RequestDownload 服务 0x34：仅建立下载上下文，不擦除、不写 Flash。
 * payload 格式：34 00 44 Addr[4] Len[4]，由 SID34 模块统一校验并填充上下文
 */
static void boot_uds_handle_request_download(const uint8_t *payload, uint16_t payload_length, uint8_t response[8])
{
    SID34_RequestDownload_Handle(&boot_download_context, payload, payload_length,  boot_programming_session_active, boot_erase_precheck_complete, response);
}

/* TransferData 服务 0x36：异步完成真实 Flash 页写入与读回校验。
 * payload 格式：36 BlockSequenceCounter Data[1..64]
 * 中断侧只暂存数据、不立即响应；主循环写完 Flash 后只回 0x76 最终响应
 * 返回 true 表示已生成响应，false 表示需继续等待任务
 */
static bool boot_uds_handle_transfer_data(const uint8_t *payload, uint16_t payload_length, uint8_t response[8])
{
    return SID36_TransferData_Handle(&boot_download_context, payload, payload_length, boot_programming_session_active, response);
}

/* RequestTransferExit 服务 0x37：严格按甲方协议，收到 37 直接回 77。
 * CRC32、启动向量、APP有效标志全部交给后续 31 01 F0 02 处理
 * 返回 true 表示已生成响应
 */
static bool boot_uds_handle_request_transfer_exit(const uint8_t *payload, uint16_t payload_length, uint8_t response[8])
{
    return SID37_RequestTransferExit_Handle(&boot_download_context, payload, payload_length,
                                            boot_programming_session_active, response);
}

/* 诊断会话控制 0x10：进入编程会话，并重置下载上下文与擦除状态。
 * payload：UDS 有效载荷（10 02）
 * payload_length：UDS 有效载荷长度
 * response：8 字节响应帧
 */
static void boot_uds_handle_session_control(const uint8_t *payload, uint16_t payload_length, uint8_t response[8])
{
    /* 请求必须为：10 02 */
    if (payload_length != 0x02U)
    {
        boot_uds_build_negative_response(BOOT_UDS_SID_SESSION_CONTROL, BOOT_UDS_NRC_INCORRECT_LENGTH, response);          //长度不对直接返回 NRC 0x13（报文长度错误）
        return;
    }
    if (payload[1] != BOOT_UDS_PROGRAMMING_SESSION)      // 只支持编程会话 0x02
    {
        boot_uds_build_negative_response(BOOT_UDS_SID_SESSION_CONTROL, BOOT_UDS_NRC_SUBFUNCTION_NOT_SUPPORTED, response);  //子功能不匹配返回 NRC 0x12（子功能不支持）
        return;
    }
    
    // 时序 状态校验（升级中途禁止重建会话）最关键的安全防护，连续 4 个判断，只要任意一个条件成立，就拒绝重建会话，返回NRC 0x22（条件不正确）
    // 升级中途如果重置会话，会清空下载上下文和擦除状态，导致 Flash 写入到一半、校验到一半被打断，轻则升级失败，重则 APP 区被刷坏导致变砖。
    /* 擦除、下载、块写入、提交过程中禁止重建会话，返回 7F 10 22 */
    if (boot_erase_requested)
    {
        boot_uds_build_negative_response(BOOT_UDS_SID_SESSION_CONTROL, BOOT_UDS_NRC_CONDITIONS_NOT_CORRECT, response);   
        return;
    }
    if (boot_download_context.active)                    // 下载会话未结束（37 未到）
    {
        boot_uds_build_negative_response(BOOT_UDS_SID_SESSION_CONTROL, BOOT_UDS_NRC_CONDITIONS_NOT_CORRECT, response);
        return;
    }
    if (boot_download_context.block_write_pending)       // 36 的 Flash 写入尚未完成
    {
        boot_uds_build_negative_response(BOOT_UDS_SID_SESSION_CONTROL, BOOT_UDS_NRC_CONDITIONS_NOT_CORRECT, response);
        return;
    }
    if (boot_download_context.finalize_pending)          // F002 完整性检查尚未完成
    {
        boot_uds_build_negative_response(BOOT_UDS_SID_SESSION_CONTROL, BOOT_UDS_NRC_CONDITIONS_NOT_CORRECT, response);
        return;
    }

    boot_programming_session_active = true;              // 进入编程会话
    boot_erase_precheck_complete = false;                // 擦除状态清零，需重新走 FF00
    boot_uds_download_context_reset(&boot_download_context);

   
    
    //肯定响应 SID = 原 SID + 0x40，所以 0x10 变成 0x50；后面附带 P2 和 P2* 两个超时参数，告诉上位机：正常请求 50ms 内回复，特殊情况最长 400ms 回复。
    /* 肯定响应：50 02 00 32 01 90（P2=0x0032，P2*=0x0190） */
    boot_uds_response_clear(response);
    response[1] = 0x06U;
    response[2] = BOOT_UDS_SID_SESSION_CONTROL + BOOT_UDS_POSITIVE_RESPONSE_OFFSET;
    response[3] = BOOT_UDS_PROGRAMMING_SESSION;
    response[4] = 0x00U;
    response[5] = 0x32U;
    response[6] = 0x01U;
    response[7] = 0x90U;
}

/*
 * UDS 服务统一分发器。
 * 两个对外入口只负责各自的 LIN/LIN-TP 前置校验，所有 SID 均在此处路由，
 * 避免单帧与多帧维护两套服务表而产生行为差异。
 */
static bool boot_uds_dispatch_payload(const uint8_t *payload, uint16_t payload_length, uint8_t response[8])
{
    uint8_t request_sid = payload[0];

    switch (request_sid)
    {
        case BOOT_UDS_SID_ECU_RESET:
            /* 0x11：仅编程会话内且 F002 已通过时才允许复位 */
            SID11_EcuReset_Handle(payload, payload_length, boot_programming_session_active, boot_download_context.integrity_check_passed, response);
            return true;

        case BOOT_UDS_SID_SESSION_CONTROL:
            boot_uds_handle_session_control(payload, payload_length, response);
            return true;

        case BOOT_UDS_SID_ROUTINE_CONTROL:
            return boot_uds_handle_routine_control(payload, payload_length, response);

        case BOOT_UDS_SID_REQUEST_DOWNLOAD:
            boot_uds_handle_request_download(payload, payload_length, response);
            return true;

        case BOOT_UDS_SID_TRANSFER_DATA:
            return boot_uds_handle_transfer_data(payload, payload_length, response);

        case BOOT_UDS_SID_REQUEST_TRANSFER_EXIT:
            return boot_uds_handle_request_transfer_exit(payload, payload_length, response);

        default:
            /* 未支持的SID统一返回NRC 0x11，与承载方式和载荷长度无关。 */
            boot_uds_build_negative_response(request_sid, BOOT_UDS_NRC_SERVICE_NOT_SUPPORTED, response);
            return true;
    }
}

/* 构造 F002 最终响应：通过 71 01 F0 02 00，失败 71 01 F0 02 01
 * result：完整性检查结果码
 * response：8 字节输出缓冲区
 */
static void boot_uds_build_integrity_response(uint8_t result, uint8_t response[8])
{
    boot_uds_response_clear(response);

    response[1] = 0x05U;    // PCI：5 字节有效数据
    response[2] = BOOT_UDS_SID_ROUTINE_CONTROL + BOOT_UDS_POSITIVE_RESPONSE_OFFSET;
    response[3] = BOOT_UDS_START_ROUTINE;
    response[4] = BOOT_UDS_ROUTINE_INTEGRITY_HIGH;
    response[5] = BOOT_UDS_ROUTINE_INTEGRITY_LOW;
    response[6] = result;
}

/* CheckProgrammingIntegrity 例程（31 01 F0 02）：
 * 本函数只做请求合法性/时序判断，然后启动后台任务；
 * CRC32 扫描、启动向量检查、元数据写入均由主循环执行
 * 返回 true 表示已生成立即响应，false 表示需要异步执行
 */
static bool boot_uds_handle_integrity_check(const uint8_t *payload, uint16_t payload_length, uint8_t response[8])
{
    /* 固定请求长度：SID + StartRoutine + RID_H + RID_L = 4 字节 */
    if (payload == NULL)
    {
        boot_uds_build_negative_response(BOOT_UDS_SID_ROUTINE_CONTROL, BOOT_UDS_NRC_INCORRECT_LENGTH, response);
        return true;
    }
    if (payload_length != 4U)
    {
        boot_uds_build_negative_response(BOOT_UDS_SID_ROUTINE_CONTROL, BOOT_UDS_NRC_INCORRECT_LENGTH, response);
        return true;
    }

    /* 当前只支持 StartRoutine 0x01；甲方 F002 白名单含 0x12，故错子功能回 0x12 */
    if (payload[1] != BOOT_UDS_START_ROUTINE)
    {
        boot_uds_build_negative_response(BOOT_UDS_SID_ROUTINE_CONTROL, BOOT_UDS_NRC_SUBFUNCTION_NOT_SUPPORTED, response);
        return true;
    }

    /* 必须处于 BOOT 编程会话；甲方白名单无 0x22，故归类为请求顺序错误 0x24 */
    if (!boot_programming_session_active)
    {
        boot_uds_build_negative_response(BOOT_UDS_SID_ROUTINE_CONTROL, BOOT_UDS_NRC_REQUEST_SEQUENCE_ERROR, response);
        return true;
    }

    /*
     * F002 必须位于 37 之后，以下任一条件成立都视为请求顺序错误：
     * 1. 擦除任务仍在执行；
     * 2. 下载状态仍 active，说明 37 尚未完成；
     * 3. 0x36 的 Flash 写入尚未完成；
     * 4. transfer_complete 为 false，说明没有成功执行 37。
     */
    // 升级进行中禁止重建会话：擦除中/下载中/写入中/校验中
    if (boot_erase_requested ||
        boot_download_context.active ||
        boot_download_context.block_write_pending ||
        boot_download_context.finalize_pending)
    {
        boot_uds_build_negative_response(BOOT_UDS_SID_SESSION_CONTROL, BOOT_UDS_NRC_CONDITIONS_NOT_CORRECT, response);
        return true;
    }


    /* 完整性检查正在运行，拒绝重复启动 */
    if (boot_download_context.finalize_pending)
    {
        boot_uds_build_negative_response(BOOT_UDS_SID_ROUTINE_CONTROL, BOOT_UDS_NRC_REQUEST_SEQUENCE_ERROR, response);
        return true;
    }

    /* F002 此前已通过：允许上位机重复请求，直接再回通过，不重复擦写元数据 */
    if (boot_download_context.integrity_check_passed)
    {
        boot_uds_build_integrity_response(BOOT_UDS_INTEGRITY_RESULT_PASS, response);
        return true;
    }

    /* 启动后台完整性检查：本次不响应，由主循环完成后回最终结果 */
    boot_download_context.integrity_check_passed = false;
    boot_download_context.finalize_pending = true;

    return false;
}

/* RoutineControl 0x31 统一处理入口。
 * payload 为去掉 LIN NAD 与 PCI 后的有效负载：
 *   擦除请求    ：31 01 FF 00 44 Addr[4] Len[4]
 *   接口管理请求：31 01 F1 A0 action / 31 01 F1 A1 action
 *   完整性检查  ：31 01 F0 02
 * 返回 true 表示已生成响应，false 表示异步任务后续响应
 */
static bool boot_uds_handle_routine_control(const uint8_t *payload, uint16_t payload_length, uint8_t response[8])
{
#if (BOOT_FEATURE_INTERFACE_CONTROL != 0U)
    bool is_swd_routine;        // 命中 F1A0
    bool is_bsl_routine;        // 命中 F1A1
    bool is_interface_routine;  // 命中任一接口例程
    uint8_t interface_id;       // 目标接口：SWD / BSL
    uint8_t interface_action;   // 目标动作：使能 / 禁用
#endif
    uint32_t erase_address;     // 请求擦除的起始地址
    uint32_t erase_length;      // 请求擦除的长度

    /* 最小长度：SID + SubFunction + RID_H + RID_L = 4 字节 */
    if (payload == NULL)
    {
        boot_uds_build_negative_response(BOOT_UDS_SID_ROUTINE_CONTROL, BOOT_UDS_NRC_INCORRECT_LENGTH, response);    //长度不对直接返回 NRC 0x13（报文长度错误）
        return true;
    }
    if (payload_length < 4U)
    {
        boot_uds_build_negative_response(BOOT_UDS_SID_ROUTINE_CONTROL, BOOT_UDS_NRC_INCORRECT_LENGTH, response);    //长度不对直接返回 NRC 0x13（报文长度错误）
        return true;
    }

    /* 校验调用来源，仅允许 SID=0x31 */
    if (payload[0] != BOOT_UDS_SID_ROUTINE_CONTROL)
    {
        boot_uds_build_negative_response(BOOT_UDS_SID_ROUTINE_CONTROL, BOOT_UDS_NRC_REQUEST_OUT_OF_RANGE, response);  //请求参数超出范围  NRC 0x31
        return true;
    }

    /*
     * F002 使用独立处理逻辑，必须放在通用“编程会话检查”和“StartRoutine 检查”之前，
     * 这样 F002 才能按甲方白名单分别返回 0x12 与 0x24。
     */
    if ((payload[2] == BOOT_UDS_ROUTINE_INTEGRITY_HIGH) && (payload[3] == BOOT_UDS_ROUTINE_INTEGRITY_LOW))
    {
        return boot_uds_handle_integrity_check(payload, payload_length, response);
    }

    /* 0x31 仅编程会话可用 */
    if (!boot_programming_session_active)
    {
        boot_uds_build_negative_response(BOOT_UDS_SID_ROUTINE_CONTROL, BOOT_UDS_NRC_CONDITIONS_NOT_CORRECT, response);  // 条件不满足（NRC 0x22）
        return true;
    }
    /* 当前仅支持 StartRoutine(0x01) */
    if (payload[1] != BOOT_UDS_START_ROUTINE)  
    {
        boot_uds_build_negative_response(BOOT_UDS_SID_ROUTINE_CONTROL, BOOT_UDS_NRC_REQUEST_OUT_OF_RANGE, response);   //请求参数超出范围（NRC 0x31）
        return true;
    }

    /* 判断 RID 是否为 F1A0(SWD) / F1A1(BSL)；总开关关闭时整段不编译 */
#if (BOOT_FEATURE_INTERFACE_CONTROL != 0U)
    is_swd_routine = ((payload[2] == BOOT_UDS_ROUTINE_SWD_HIGH) && (payload[3] == BOOT_UDS_ROUTINE_SWD_LOW));
    is_bsl_routine = ((payload[2] == BOOT_UDS_ROUTINE_BSL_HIGH) && (payload[3] == BOOT_UDS_ROUTINE_BSL_LOW));
    is_interface_routine = is_swd_routine || is_bsl_routine;

    if (is_interface_routine)
    {
        /* F1A0 / F1A1 帧长固定 5 字节：31 01 F1 A0 action */
        if (payload_length != 5U)
        {
            boot_uds_build_negative_response(BOOT_UDS_SID_ROUTINE_CONTROL, BOOT_UDS_NRC_INCORRECT_LENGTH, response);
            return true;
        }
        /* Flash 操作进行期间禁止修改调试接口 */
        if (boot_erase_requested)
        {
            boot_uds_build_negative_response(BOOT_UDS_SID_ROUTINE_CONTROL, BOOT_UDS_NRC_CONDITIONS_NOT_CORRECT, response);
            return true;
        }
        if (boot_download_context.active)
        {
            boot_uds_build_negative_response(BOOT_UDS_SID_ROUTINE_CONTROL, BOOT_UDS_NRC_CONDITIONS_NOT_CORRECT, response);
            return true;
        }
        if (boot_download_context.block_write_pending)
        {
            boot_uds_build_negative_response(BOOT_UDS_SID_ROUTINE_CONTROL, BOOT_UDS_NRC_CONDITIONS_NOT_CORRECT, response);
            return true;
        }
        if (boot_download_context.finalize_pending)
        {
            boot_uds_build_negative_response(BOOT_UDS_SID_ROUTINE_CONTROL, BOOT_UDS_NRC_CONDITIONS_NOT_CORRECT, response);
            return true;
        }

        interface_id = is_swd_routine ? BOOT_INTERFACE_SWD : BOOT_INTERFACE_BSL;   // 解析目标接口
        /* 解析动作值：01 禁用，02 使能，其余视为越界 */
        if (payload[4] == BOOT_UDS_INTERFACE_DISABLE)
        {
            interface_action = BOOT_INTERFACE_ACTION_DISABLE;
        }
        else if (payload[4] == BOOT_UDS_INTERFACE_ENABLE)
        {
            interface_action = BOOT_INTERFACE_ACTION_ENABLE;
        }
        else
        {
            boot_uds_build_negative_response(BOOT_UDS_SID_ROUTINE_CONTROL, BOOT_UDS_NRC_REQUEST_OUT_OF_RANGE, response);
            return true;
        }

        /* 预装载接口配置，等肯定响应发完再复位执行，避免复位打断响应 */
        if (!boot_interface_arm(interface_id, interface_action))
        {
            boot_uds_build_negative_response(BOOT_UDS_SID_ROUTINE_CONTROL, BOOT_UDS_NRC_CONDITIONS_NOT_CORRECT, response);
            return true;
        }

        /* 肯定响应：71 01 RID_H RID_L action */
        boot_uds_response_clear(response);
        response[1] = 0x05U;
        response[2] = BOOT_UDS_SID_ROUTINE_CONTROL + BOOT_UDS_POSITIVE_RESPONSE_OFFSET;
        response[3] = BOOT_UDS_START_ROUTINE;
        response[4] = payload[2];
        response[5] = payload[3];
        response[6] = payload[4];
        return true;
    }
#endif /* BOOT_FEATURE_INTERFACE_CONTROL */

    /* APP 擦除例程 RID=FF00，其余 RID 一律越界 */
    if ((payload[2] != BOOT_UDS_ROUTINE_ERASE_APP_HIGH) || (payload[3] != BOOT_UDS_ROUTINE_ERASE_APP_LOW))
    {
        boot_uds_build_negative_response(BOOT_UDS_SID_ROUTINE_CONTROL, BOOT_UDS_NRC_REQUEST_OUT_OF_RANGE, response);    //请求参数超出范围（NRC 0x31）
        return true;
    }
    /* FF00 固定帧长校验 */
    if (payload_length != BOOT_UDS_ERASE_REQUEST_LENGTH)
    {
        boot_uds_build_negative_response(BOOT_UDS_SID_ROUTINE_CONTROL, BOOT_UDS_NRC_INCORRECT_LENGTH, response);       //报文长度错误 / 格式非法
        return true;
    }
    /* 地址格式必须为 0x44：4 字节地址 + 4 字节长度 */
    if (payload[4] != BOOT_UDS_ADDRESS_LENGTH_FORMAT)
    {
        boot_uds_build_negative_response(BOOT_UDS_SID_ROUTINE_CONTROL, BOOT_UDS_NRC_REQUEST_OUT_OF_RANGE, response);   //请求参数超出范围（0x31）
        return true;
    }

    /* 大端解析擦除地址与擦除长度 */
    erase_address = boot_uds_service_read_u32_be(&payload[5]);
    erase_length  = boot_uds_service_read_u32_be(&payload[9]);

    /* 只允许擦除完整 APP 分区，地址不符即越界 */
    if (erase_address != BOOT_APP_START_ADDRESS)
    {
        boot_uds_build_negative_response(BOOT_UDS_SID_ROUTINE_CONTROL, BOOT_UDS_NRC_REQUEST_OUT_OF_RANGE, response);
        return true;
    }
    /* 长度必须等于 APP 分区大小，否则越界 */
    if (erase_length != BOOT_APP_LENGTH)
    {
        boot_uds_build_negative_response(BOOT_UDS_SID_ROUTINE_CONTROL, BOOT_UDS_NRC_REQUEST_OUT_OF_RANGE, response);
        return true;
    }
    /* APP 分区自身合法性（对齐 + 扇区数）校验 */
    if (!boot_uds_app_range_is_valid())
    {
        boot_uds_build_negative_response(BOOT_UDS_SID_ROUTINE_CONTROL, BOOT_UDS_NRC_CONDITIONS_NOT_CORRECT, response);
        return true;
    }
    /* 禁止重复发起擦除 */
    if (boot_erase_requested)
    {
        boot_uds_build_negative_response(BOOT_UDS_SID_ROUTINE_CONTROL, BOOT_UDS_NRC_REQUEST_SEQUENCE_ERROR, response);
        return true;
    }

    /* 置擦除标志并清相关状态，实际擦除交给主任务分步执行 */
    boot_erase_requested = true;
    boot_erase_started = false;
    boot_erase_precheck_complete = false;
    boot_uds_download_context_reset(&boot_download_context);

    /* 严格按甲方协议：擦除请求接收后不回中间响应，任务完成后只发 71 或 7F 31 72 */
    return false;
}

/* ---------------- 对外接口：初始化、帧分发、异步任务、状态读取 ---------------- */

/* UDS 模块初始化：复位全部 UDS 状态，并初始化 Flash 底层。
 * 上电/复位后必须调用一次
 */
void boot_uds_init(void)
{
    boot_programming_session_active = false;
    boot_erase_requested = false;
    boot_erase_started = false;
    boot_erase_precheck_complete = false;

    boot_uds_download_context_reset(&boot_download_context);

    SID11_EcuReset_Init();

    boot_flash_init();
}

/* 处理 8 字节 LIN 单帧 UDS 请求（NAD + PCI + 最多 6 字节 UDS 数据）。
 * request：8 字节请求帧
 * response：8 字节响应帧
 * 返回 true 表示本节点报文且已生成响应；false 表示 NAD 不匹配，无需回复
 */
bool boot_uds_process_single_frame(const uint8_t request[8], uint8_t response[8])
{
    /* NAD 不匹配直接丢弃，不发否定响应 */
    if (request[0] != BOOT_UDS_NAD)
    {
        return false;
    }
    /* 当前入口只处理 LIN 单帧，PCI 高 4 bit 必须为 0 */
    if ((request[1] & 0xF0U) != 0U)
    {
        boot_uds_build_negative_response(request[2], BOOT_UDS_NRC_INCORRECT_LENGTH, response);
        return true;
    }

    /*
     * LIN 单帧最多携带 6 字节 UDS 数据。
     * 长度为 0 或大于 6 都属于非法单帧，必须在访问 payload 前拒绝，
     * 防止后续处理函数越过 request[8] 读取数据。
     */
    if ((request[1] == 0U) || (request[1] > 6U))
    {
        boot_uds_build_negative_response(request[2], BOOT_UDS_NRC_INCORRECT_LENGTH, response);
        return true;
    }

    return boot_uds_dispatch_payload(&request[2], request[1], response);
}

/* UDS 载荷统一入口，对接 LIN 层。
 * nad：LIN 节点地址
 * payload：UDS 有效载荷（SID + 参数）
 * payload_length：载荷字节长度
 * response：8 字节输出响应帧
 * 功能：完成 LIN-TP 入口校验后，直接进入统一 UDS 服务分发器
 */
bool boot_uds_process_payload(uint8_t nad, const uint8_t *payload, uint16_t payload_length, uint8_t response[8])
{
    if (nad != BOOT_UDS_NAD)                            // 非本节点报文，不回
    {
        return false;
    }
    if (payload == NULL)
    {
        return false;
    }
    if (payload_length == 0U)
    {
        return false;
    }
    return boot_uds_dispatch_payload(payload, payload_length, response);
}

bool boot_uds_transfer_data_stream_begin(
    uint16_t payload_length,
    uint8_t block_sequence_counter,
    uint8_t response[8])
{
    /*
     * boot_download_context是本文件私有静态对象。LIN层通过本组桥接函数访问，
     * 不直接暴露上下文指针，避免通信驱动绕过UDS状态机修改下载状态。
     */
    return SID36_TransferData_StreamBegin(
        &boot_download_context,
        payload_length,
        block_sequence_counter,
        boot_programming_session_active,
        response);
}

void boot_uds_transfer_data_stream_push(const uint8_t *data, uint16_t length)
{
    /* 调用环境为LIN接收中断：只允许短数据复制、状态切换和增量CRC，禁止写Flash。 */
    SID36_TransferData_StreamPush(&boot_download_context, data, length);
}

void boot_uds_transfer_data_stream_finish(void)
{
    /* 最后一帧到达：标记接收完成，真实页写和76响应仍由boot_uds_task推进。 */
    SID36_TransferData_StreamFinish(&boot_download_context);
}

void boot_uds_transfer_data_stream_abort(void)
{
    /* TP序号错误或被新请求打断时废止可能已经部分写入的下载。 */
    SID36_TransferData_StreamAbort(&boot_download_context);
}

/* F002 后台完整性检查任务，由 boot_uds_task() 周期性调用。
 * 检查顺序：下载完成性 -> 区间合法性 -> Flash 重算 CRC32 -> 与传输期累计 CRC32 比对
 *            -> 启动向量检查 -> 写 APP 有效元数据 -> 回最终结果
 * 返回 true 表示已生成最终响应；false 表示没有待执行任务
 */
static bool boot_uds_integrity_check_task(uint8_t response[8])
{
    uint32_t flash_crc32;       // 从 Flash 重新计算的 CRC32
    bool vector_is_valid;       // APP 启动向量是否合法
    boot_flash_status_t flash_status;

    /* 没有待执行的 F002 任务 */
    if (!boot_download_context.finalize_pending) return false;

    /*
     * 校验开始时只清除“校验通过”状态，finalize_pending 保持 true，
     * 用于拦截新会话、新下载和重复校验请求。
     */
    boot_download_context.integrity_check_passed = false;

    /* 防御检查：必须已经执行完 0x37 */
    if (!boot_download_context.transfer_complete)
    {
        boot_uds_build_negative_response(BOOT_UDS_SID_ROUTINE_CONTROL, BOOT_UDS_NRC_REQUEST_SEQUENCE_ERROR, response);
        boot_download_context.finalize_pending = false;
        return true;
    }

    /* 下载区间必须完整落在 APP 分区内 */
    if (!boot_flash_app_range_is_valid(BOOT_FLASH_APP_START_ADDRESS, boot_download_context.total_length))
    {
        boot_uds_build_integrity_response(BOOT_UDS_INTEGRITY_RESULT_FAIL, response);
        boot_download_context.finalize_pending = false;
        return true;
    }

    /* 读取 Flash 重新计算 CRC32 */
    flash_crc32 = boot_flash_crc32(BOOT_FLASH_APP_START_ADDRESS, boot_download_context.total_length);
    /* 校验 APP 向量表（MSP + ResetHandler） */
    vector_is_valid = boot_flash_app_vector_is_valid();

    #if (BOOT_TEST_FORCE_INTEGRITY_FAILURE_MODE == 1U)
        /*
         * 故障注入：翻转 CRC 最低位。
         * 不修改真实 Flash，只让本次 F002 比较必定失败。
         */
        flash_crc32 ^= 0x00000001UL;
    #elif (BOOT_TEST_FORCE_INTEGRITY_FAILURE_MODE == 2U)
        /*
         * 故障注入：强制判定启动向量非法。
         * 不修改真实 APP 向量表。
         */
        vector_is_valid = false;
    #endif

    /* CRC 不匹配 */
    if (flash_crc32 != boot_download_context.completed_crc32)
    {
        boot_uds_build_integrity_response(BOOT_UDS_INTEGRITY_RESULT_FAIL, response);
        boot_download_context.finalize_pending = false;
        return true;
    }

    /* 向量表非法 */
    if (!vector_is_valid)
    {
        boot_uds_build_integrity_response(BOOT_UDS_INTEGRITY_RESULT_FAIL, response);
        boot_download_context.finalize_pending = false;
        return true;
    }

    /* 全部检查通过，写入 APP 有效元数据（长度 + CRC32 + 有效标志） */
    flash_status = boot_flash_finalize_app(boot_download_context.total_length, boot_download_context.completed_crc32);
    if (flash_status != BOOT_FLASH_STATUS_OK)
    {
        boot_uds_build_negative_response(BOOT_UDS_SID_ROUTINE_CONTROL, BOOT_UDS_NRC_GENERAL_PROGRAMMING_FAIL, response);
        boot_download_context.finalize_pending = false;
        return true;
    }

    /* 元数据写入成功，置通过标志并回 71 01 F0 02 00 */
    boot_download_context.integrity_check_passed = true;
    boot_uds_build_integrity_response(BOOT_UDS_INTEGRITY_RESULT_PASS, response);
    boot_download_context.finalize_pending = false;
    return true;
}

/* 主循环异步任务，必须放在 while(1) 中周期性调用。
 * 真实 Flash 擦除、页写入、CRC 计算与元数据写入均在此执行，中断侧不碰 Flash
 * 返回 true 表示任务结束且已生成响应报文，LIN 层需要发送该响应
 */
bool boot_uds_task(uint8_t response[8])
{
    boot_flash_status_t flash_status;

    /* ---- 擦除任务：首步启动，后续分步推进 ---- */
    if (boot_erase_requested)
    {
        if (!boot_erase_started)
        {
        #if (BOOT_TEST_FORCE_ERASE_FAILURE != 0U)
            /* 测试版 BOOT 不调真实 Flash 擦除，直接模拟 BootROM 擦除失败 */
            flash_status = BOOT_FLASH_STATUS_ROM_ERROR;
        #else
            flash_status = boot_flash_erase_app_begin();
        #endif

            if (flash_status != BOOT_FLASH_STATUS_OK)     // 启动失败，立刻回 7F 31 72
            {
                boot_erase_requested = false;
                boot_erase_started = false;
                boot_erase_precheck_complete = false;
                boot_uds_build_negative_response(BOOT_UDS_SID_ROUTINE_CONTROL, BOOT_UDS_NRC_GENERAL_PROGRAMMING_FAIL, response);
                return true;
            }

            boot_erase_started = true;
            return false;     // 首步成功，本轮不响应
        }

        /* 分步推进擦除，BUSY 表示尚未擦完，继续等下一轮 */
        flash_status = boot_flash_erase_app_step();
        if (flash_status == BOOT_FLASH_STATUS_BUSY)
        {
            return false;
        }

        boot_erase_requested = false;
        boot_erase_started = false;
        if (flash_status != BOOT_FLASH_STATUS_COMPLETE)   // 未正常完成，回 7F 31 72
        {
            boot_erase_precheck_complete = false;
            boot_uds_build_negative_response(BOOT_UDS_SID_ROUTINE_CONTROL, BOOT_UDS_NRC_GENERAL_PROGRAMMING_FAIL, response);
            return true;
        }

        /* 擦除成功，置预检查完成标志并回 71 01 FF 00 00 */
        boot_erase_precheck_complete = true;
        boot_uds_response_clear(response);

        response[1] = 0x05U;
        response[2] = BOOT_UDS_SID_ROUTINE_CONTROL + BOOT_UDS_POSITIVE_RESPONSE_OFFSET;
        response[3] = BOOT_UDS_START_ROUTINE;
        response[4] = BOOT_UDS_ROUTINE_ERASE_APP_HIGH;
        response[5] = BOOT_UDS_ROUTINE_ERASE_APP_LOW;
        response[6] = 0x00U;   /* 擦除成功 */

        return true;
    }

    /* ---- 0x36 数据块写入任务 ---- */
    if (SID36_TransferData_Task(&boot_download_context, response))
    {
        return true;
    }

    /*
     * 0x37 现在立即返回 77，不再有后台 Flash 任务。
     * 后台 CRC、启动向量与有效标志统一由 F002 执行。
     */
    if (boot_uds_integrity_check_task(response))
    {
        return true;
    }

    return false;
}

/* 读取当前下载上下文，供外部获取下载状态、地址、长度等信息。
 * context：输出结构体指针，为 NULL 时直接返回
 */
void boot_uds_download_context_get(boot_uds_download_context_t *context)
{
    if (context != NULL)
    {
        *context = boot_download_context;
    }
}
