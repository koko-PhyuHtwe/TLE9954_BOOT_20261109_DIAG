#include <stdbool.h>
#include <stdint.h>
#include "ifx_device_headers.h"
#include "ip/ifxip_pmu.h"
#include "boot_lin.h"
#include "boot_flash.h"
#include "boot_wdt.h"
//修改时间：2026.09.23

/*
英飞凌MCU二级Bootloader BOOT代码
功能：上电检测APP升级请求 -> 校验APP镜像 -> 合法则跳转APP；
     升级请求/APP镜像损坏则驻留BOOT并持续喂WDT，防止系统复位
WDT驻留维护：使用SysTick中断和13/20有效开放窗口算法，非阻塞定时喂狗
BOOT与APP镜像布局、跳转链路逻辑已完成
*/

//==================== Flash/SRAM 分区宏定义 ====================
#define BOOT_APP_START_ADDRESS  (0x12003000UL)  // APP Flash起始地址
#define BOOT_APP_END_ADDRESS    (0x12010800UL)  // APP Flash结束地址
#define BOOT_SRAM_START_ADDRESS (0x18000000UL)  // SRAM起始地址
#define BOOT_SRAM_END_ADDRESS   (0x18001800UL)  // SRAM栈顶地址（栈向下生长）


//==================== 握手魔数定义（PMU保留寄存器通信） ====================
//使用PMU（电源管理单元）的通用保留寄存器（GPUDATA）实现跨复位通信，这类寄存器在软复位、睡眠唤醒时不会清零，只有掉电才会复位，是行业通用的 Boot-APP 交互方案。
#define BOOT_APP_HANDOFF_MAGIC  (0x424A4D50UL)  // "BJMP"：Boot跳转标记；BOOT成功跳转APP，通知APP不要重复初始化WDT/FSU等模块；
#define BOOT_REQUEST_MAGIC      (0x424F4F54UL)  // "BOOT"：APP升级请求标记
#define BOOT_REQUEST_REASON     (0x00010002UL)  // 升级请求原因码

//==================== 诊断版启动阶段记录 ====================
/*
 * 仅用于 TLE9954_BOOT_20261109_DIAG。
 * APP 的升级请求校验完成并清除后，GPUDATA1/2 已经空闲，因此诊断版用：
 *   GPUDATA1 = 0x44494147（ASCII "DIAG"）
 *   GPUDATA2 = 当前启动阶段码
 * 发生无响应后不要断电，使用 LINK/SWD 读取这两个寄存器即可定位阶段。
 */
#define BOOT_DIAG_MAGIC                  (0x44494147UL)
#define BOOT_DIAG_STAGE_REQUEST_OK       (0xB0070001UL)
#define BOOT_DIAG_STAGE_BEFORE_WDT       (0xB0070010UL)
#define BOOT_DIAG_STAGE_AFTER_WDT        (0xB0070011UL)
#define BOOT_DIAG_STAGE_BEFORE_LIN       (0xB0070020UL)
#define BOOT_DIAG_STAGE_AFTER_LIN        (0xB0070021UL)
#define BOOT_DIAG_STAGE_MAIN_LOOP        (0xB0070030UL)

/* 同步保留一个普通RAM变量，便于Keil暂停CPU后直接加入Watch窗口。 */
volatile uint32_t boot_diag_stage;

static void boot_diag_mark(uint32_t stage)
{
    boot_diag_stage = stage;
    PMU->GPUDATA1.reg = BOOT_DIAG_MAGIC;
    PMU->GPUDATA2.reg = stage;
    __DSB();
}


/* BOOT驻留主循环：LIN持续运行，WDT到时才执行一次服务。 */
static __NO_RETURN void boot_stay_in_boot(void)
{
    boot_diag_mark(BOOT_DIAG_STAGE_BEFORE_WDT);
    boot_wdt_init();
    boot_diag_mark(BOOT_DIAG_STAGE_AFTER_WDT);

    boot_diag_mark(BOOT_DIAG_STAGE_BEFORE_LIN);
    boot_lin_init();
    boot_diag_mark(BOOT_DIAG_STAGE_AFTER_LIN);

    boot_diag_mark(BOOT_DIAG_STAGE_MAIN_LOOP);
    while (true)
    {
        boot_wdt_task();
        boot_lin_task();
        boot_wdt_task();
    }
}

// APP复位入口函数指针类型
typedef void (*boot_app_entry_t)(void);

/*
读取PMU保留寄存器，检查APP下发的BOOT升级请求；校验通过后清除请求标记
返回true：存在升级请求；false：无升级请求
*/
static bool boot_upgrade_request_check_and_clear(void)
{
    uint32_t magic;
    uint32_t magic_inv;
    uint32_t reason;
    bool request_valid;

    magic     = PMU->GPUDATA0.reg;
    magic_inv = PMU->GPUDATA1.reg;
    reason    = PMU->GPUDATA2.reg;

    // 魔数+反魔数双重校验，避免寄存器随机值误触发升级
    request_valid = (magic == BOOT_REQUEST_MAGIC) && (magic_inv == (uint32_t) ~BOOT_REQUEST_MAGIC) && (reason == BOOT_REQUEST_REASON);

    if (request_valid)
    {
        // 清除标记，防止下一次上电反复进入BOOT升级模式
        PMU->GPUDATA0.reg = 0UL;
        PMU->GPUDATA1.reg = 0UL;
        PMU->GPUDATA2.reg = 0UL;
        __DSB();
    }
    return request_valid;
}

/*
校验APP向量表合法性，判断APP镜像是否可用
返回true：APP合法；false：APP镜像损坏/未烧录
校验项：栈指针范围、复位入口Thumb标记、复位代码地址区间
*/
static bool boot_app_is_valid(void)
{
    const uint32_t *const vector_table = (const uint32_t *)(uintptr_t)BOOT_APP_START_ADDRESS; // 指向APP向量表首地址
    uint32_t initial_sp = vector_table[0];                                                    // 向量表第0项：APP上电初始主栈指针MSP
    uint32_t reset_handler = vector_table[1];                                                 // 向量表第1项：APP复位中断入口地址
    uint32_t reset_address = reset_handler & ~1UL;                                            // 清除Thumb标记位，获取真实代码地址

    bool stack_is_valid = (initial_sp > BOOT_SRAM_START_ADDRESS)                              // 栈指针必须落在SRAM区间内，栈向下生长
                       && (initial_sp <= BOOT_SRAM_END_ADDRESS);
    bool reset_is_thumb = (reset_handler & 1UL) != 0UL;                                       // Cortex-M内核程序必须为Thumb模式，入口地址最低位为1
    bool reset_is_in_app = (reset_address >= BOOT_APP_START_ADDRESS)                          // 复位函数代码地址必须落在APP Flash区间内
                        && (reset_address < BOOT_APP_END_ADDRESS);

    return stack_is_valid && reset_is_thumb && reset_is_in_app
        && boot_flash_app_metadata_allows_boot();                                             // 按元数据策略拦截升级中断或无效镜像
}

/*
跳转到APP运行，函数不会返回
跳转流程：关中断 -> 关闭SysTick、清除NVIC挂起中断 -> 修改VTOR -> 加载APP栈与入口 -> 写入握手标记 -> 屏障同步 -> 跳转APP复位入口
*/
static __NO_RETURN void boot_jump_to_app(void)
{
    const uint32_t *const vector_table = (const uint32_t *)(uintptr_t)BOOT_APP_START_ADDRESS;
    uint32_t initial_sp = vector_table[0];
    uint32_t reset_handler = vector_table[1];
    boot_app_entry_t app_entry = (boot_app_entry_t)(uintptr_t)reset_handler;

    __disable_irq();                                                                           // 关闭全局中断，跳转过程禁止中断干扰
    SysTick->CTRL = 0UL; 
    SysTick->LOAD = 0UL; 
    SysTick->VAL = 0UL;                                                                        // 关闭并清空SysTick定时器
    NVIC->ICER[0] = 0xFFFFFFFFUL;                                                              // 清除NVIC第0组中断使能位，关闭这一组所有中断
    NVIC->ICPR[0] = 0xFFFFFFFFUL;                                                              // 清除NVIC第0组挂起中断，防止跳转后残留中断触发
    SCB->VTOR = BOOT_APP_START_ADDRESS;                                                        // 修改向量表偏移寄存器，把中断向量表指向APP向量表
    __set_CONTROL(0UL);                                                                        // 强制使用主栈MSP，不使用进程栈PSP
    __set_MSP(initial_sp);                                                                     // 设置APP的初始主栈指针
    PMU->GPUDATA0.reg = BOOT_APP_HANDOFF_MAGIC;                                                // APP SystemInit识别后跳过重复系统初始化
    __DSB();                                                                                   // 数据同步屏障，保证前面所有内存访问操作完成
    __ISB();                                                                                   // 指令同步屏障，刷新CPU指令流水线
    __enable_irq();                                                                            // 打开全局中断；也可注释掉，交给APP初始化时开启中断
    app_entry();                                                                               // 调用APP复位入口，正式跳转APP，不再返回boot
    while(true) {}                                                                             // 理论不会执行到此，作为兜底死循环
}

/*
BOOT主入口
上电执行顺序：检查升级请求 → 有请求则驻留BOOT；无请求校验APP；APP合法跳转APP，APP非法驻留BOOT
*/
int main(void)
{
  
    // 必须先检查升级请求，再检查APP
    if (boot_upgrade_request_check_and_clear())
    {
        boot_diag_mark(BOOT_DIAG_STAGE_REQUEST_OK);
        // 已收到一次性升级请求，进入带LIN诊断和Flash升级服务的BOOT主循环。
        boot_stay_in_boot();
    }

    // 没有升级请求时，检查并跳转APP
    if (boot_app_is_valid())
    {
        boot_jump_to_app();
    }

    // APP无效时也必须停留在BOOT，并持续喂狗
    boot_stay_in_boot();
}

