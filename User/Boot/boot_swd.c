#include "boot_swd.h"

#if (BOOT_FEATURE_INTERFACE_CONTROL != 0U)

#include <stdbool.h>
#include <stdint.h>
#include "ifx_device_headers.h"
#include "ip/ifxip_mem.h"
#include "ip/ifxip_pmu.h"

/* BootROM Interface Management 服务号。 */
#define BOOT_IF_MGNT_SERVICE             (0x04U)

/*
 * BootROM 接口管理请求参数地址。
 * 官方示例使用 0x18000600，避开 BootROM 保留 RAM 0x18000000..0x180003FF。
 */
#define BOOT_INTERFACE_REQUEST_ADDRESS   (0x18000600UL)

typedef struct
{
    uint8_t interface_id;
    uint8_t interface_op;
    uint16_t reserved;
} boot_interface_service_request_t;

/* 0 表示当前没有等待 EOFTSEQ 提交的接口操作。 */
static volatile uint8_t boot_interface_armed_id;
static volatile uint8_t boot_interface_armed_action;

static bool boot_interface_id_is_valid(uint8_t interface_id)
{
    return (interface_id == BOOT_INTERFACE_SWD) || (interface_id == BOOT_INTERFACE_BSL);
}

static bool boot_interface_action_is_valid(uint8_t action)
{
    return (action == BOOT_INTERFACE_ACTION_DISABLE) || (action == BOOT_INTERFACE_ACTION_ENABLE);
}

bool boot_interface_arm(uint8_t interface_id, uint8_t action)
{
    if (!boot_interface_id_is_valid(interface_id) || !boot_interface_action_is_valid(action))
    {
        return false;
    }

    /* 同一时刻只允许挂起一个 SWD/BSL 操作，避免复位动作相互覆盖。 */
    if ((boot_interface_armed_id != 0U) || (boot_interface_armed_action != 0U))
    {
        return false;
    }

    boot_interface_armed_id = interface_id;
    boot_interface_armed_action = action;
    return true;
}

void boot_interface_response_transmitted(void)
{
    volatile boot_interface_service_request_t *request;
    uint8_t interface_id = boot_interface_armed_id;
    uint8_t action = boot_interface_armed_action;

    if ((interface_id == 0U) || (action == 0U))
    {
        return;
    }

    /* 先清除挂起状态，防止当前运行周期重复提交同一个 BootROM 请求。 */
    boot_interface_armed_id = 0U;
    boot_interface_armed_action = 0U;
    __disable_irq();

    request = (volatile boot_interface_service_request_t *)(uintptr_t)  BOOT_INTERFACE_REQUEST_ADDRESS;
    request->interface_id = interface_id;
    request->interface_op = action;
    request->reserved = 0U;

    __DSB();

    /*
     * 请求由下一次复位时的 BootROM 处理：
     *   interface 0x01 = SWD，0x10 = BSL；
     *   operation 0x50 = 关闭，0xFF = 恢复。
     */
    MEM->SRVREQ.reg = BOOT_IF_MGNT_SERVICE;
    MEM->SRVREQPTR.reg = BOOT_INTERFACE_REQUEST_ADDRESS;
    __DSB();
    __ISB();

    PMU->RESETSC.reg = 0xFFFFFFFFUL;
    NVIC_SystemReset();

    while (true)
    {
        __NOP();
    }
}

#endif /* BOOT_FEATURE_INTERFACE_CONTROL */
