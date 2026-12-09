#include "boot_wdt.h"

#include <stdbool.h>
#include <stdint.h>
#include "ifx_device_headers.h"
#include "ip/ifxip_pmu.h"
#include "ifx_scu.h"
#include "ifx_wdt.h"

// WDT硬件基础周期：WDP每加1对应16ms
#define BOOT_WDT_BASE_PERIOD_MS   16UL
#define BOOT_WDT_MS_DIVISOR       1000UL
// 窗口开门点系数：总周期13/20位置后喂狗有效，适配15%时钟容差
#define BOOT_WDT_OPEN_RATIO_NUM   13UL
#define BOOT_WDT_OPEN_RATIO_DEN   20UL
// SysTick 24位计数器最大值，超时长分段计时
#define BOOT_SYSTICK_MAX_CNT      0x01000000UL
// 喂狗失败重试间隔：基础周期/16 = 1ms
#define BOOT_WDT_RETRY_DIV        16UL

// 剩余待计时CPU时钟数（中断/主循环共享）
static volatile uint32_t boot_wdt_remain_cnt;
// 喂狗到期标记（中断置位，主循环清零）
static volatile bool boot_wdt_service_due;
// 正常喂狗间隔（窗口开门点），单位：CPU时钟
static uint32_t boot_wdt_normal_delay;
// 喂狗失败重试间隔，单位：CPU时钟
static uint32_t boot_wdt_retry_delay;

/**
 * @brief  启动一次指定时长的定时（正常间隔/重试间隔通用）
 * @param  delay_cnt  定时总时钟数
 * @note   自动保存恢复中断状态，不破坏外层临界区
 */
static void boot_wdt_arm(uint32_t delay_cnt)
{
    uint32_t primask = __get_PRIMASK();
    uint32_t chunk;

    __disable_irq();

    // 关闭并复位SysTick
    SysTick->CTRL = 0UL;
    SysTick->VAL  = 0UL;

    // 初始化状态与总计时长度
    boot_wdt_service_due = false;
    boot_wdt_remain_cnt  = delay_cnt;

    // 装载第一段计时（内联原schedule_next_chunk逻辑）
    chunk = boot_wdt_remain_cnt;
    if (chunk > BOOT_SYSTICK_MAX_CNT) chunk = BOOT_SYSTICK_MAX_CNT;
    boot_wdt_remain_cnt -= chunk;
    SysTick->LOAD = chunk - 1UL;
    SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk |
                    SysTick_CTRL_TICKINT_Msk   |
                    SysTick_CTRL_ENABLE_Msk;

    if (primask == 0UL) __enable_irq();
}

/**
 * @brief  WDT初始化：计算时间参数、配置中断、启动首次窗口计时
 */
void boot_wdt_init(void)
{
    uint32_t cpu_clk;
    uint32_t base_cnt;
    uint32_t wdp;
    uint32_t scaled_wdp;

    // 获取CPU主频，计算16ms基础周期对应的时钟数
    cpu_clk  = ifx_scu_cpu_clk_get(SCU, OSC);
    base_cnt = (cpu_clk * BOOT_WDT_BASE_PERIOD_MS) / BOOT_WDT_MS_DIVISOR;

    // 读取硬件WDT周期系数，0值兜底
    wdp = PMU->WDCTRL.bit.WDP;
    if (wdp == 0UL) wdp = 1UL;

    // 商余拆分计算开门点间隔，避免乘法溢出
    scaled_wdp = wdp * BOOT_WDT_OPEN_RATIO_NUM;
    boot_wdt_normal_delay  = (scaled_wdp / BOOT_WDT_OPEN_RATIO_DEN) * base_cnt;
    boot_wdt_normal_delay += ((scaled_wdp % BOOT_WDT_OPEN_RATIO_DEN) * base_cnt) / BOOT_WDT_OPEN_RATIO_DEN;

    // 计算重试间隔，兜底至少1个时钟周期
    boot_wdt_retry_delay = base_cnt / BOOT_WDT_RETRY_DIV;
    if (boot_wdt_retry_delay == 0UL) boot_wdt_retry_delay = 1UL;

    NVIC_SetPriority(SysTick_IRQn, 2U);
    boot_wdt_arm(boot_wdt_normal_delay);
}

/**
 * @brief  主循环喂狗任务，完全非阻塞，需高频调用
 */
void boot_wdt_task(void)
{
    uint32_t primask = __get_PRIMASK();
    bool due;

    // 临界区读取并清零到期标记
    __disable_irq();
    due = boot_wdt_service_due;
    boot_wdt_service_due = false;
    if (primask == 0UL) __enable_irq();

    if (!due) return;

    // 执行喂狗，成功则排期下一次正常窗口，失败则1ms后重试
    if (ifx_wdt_service(PMU) == IFX_WDT_STATUS_SUCCESS)
    {
        boot_wdt_arm(boot_wdt_normal_delay);
    }
    else
    {
        boot_wdt_arm(boot_wdt_retry_delay);
    }
}

/**
 * @brief  SysTick中断服务函数，仅分段计时+置标记，不执行喂狗
 */
void SysTick_Handler(void)
{
    uint32_t chunk;

    SysTick->CTRL = 0UL;

    // 还有剩余分段：装载下一段（内联原schedule_next_chunk逻辑）
    if (boot_wdt_remain_cnt != 0UL)
    {
        chunk = boot_wdt_remain_cnt;
        if (chunk > BOOT_SYSTICK_MAX_CNT) chunk = BOOT_SYSTICK_MAX_CNT;
        boot_wdt_remain_cnt -= chunk;
        SysTick->LOAD = chunk - 1UL;
        SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk |
                        SysTick_CTRL_TICKINT_Msk   |
                        SysTick_CTRL_ENABLE_Msk;
    }
    // 全部计时完成：置位到期标记
    else
    {
        boot_wdt_service_due = true;
    }
}
