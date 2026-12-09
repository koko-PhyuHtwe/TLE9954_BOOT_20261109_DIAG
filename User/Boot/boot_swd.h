#ifndef BOOT_SWD_H
#define BOOT_SWD_H

/*
 * SWD（F1A0）与BootROM BSL（F1A1）接口管理总开关。
 *
 * 0U：两个自定义例程及BootROM接口管理代码均不参与最终链接；
 *     收到F1A0/F1A1请求时按不支持的RID返回NRC 0x31。
 * 1U：同时启用F1A0和F1A1接口管理例程。
 *
 * 当前甲方标准刷新流程不使用这两个例程，默认关闭。以后确定需要时只需
 * 把本宏改成1U并重新全量编译BOOT。
 */
#define BOOT_FEATURE_INTERFACE_CONTROL (0U)

#if ((BOOT_FEATURE_INTERFACE_CONTROL != 0U) && \
     (BOOT_FEATURE_INTERFACE_CONTROL != 1U))
#error "BOOT_FEATURE_INTERFACE_CONTROL must be 0U or 1U"
#endif

#if (BOOT_FEATURE_INTERFACE_CONTROL != 0U)

#include <stdbool.h>
#include <stdint.h>

/*
 * BootROM Interface Management 接口号。
 * 文件名沿用 boot_swd.h 以避免改动 Keil 工程文件；本模块现在同时管理
 * SWD 调试接口和工厂 BootROM BSL 接口。
 */
#define BOOT_INTERFACE_SWD              (0x01U)
#define BOOT_INTERFACE_BSL              (0x10U)

/*
 * BootROM Interface Management 操作码。
 * 警告：0xFF恢复接口属于高风险操作，可能擦除已烧录Flash；调用前必须
 * 备份BOOT、APP及合并HEX，并准备好对应的重新烧录通道。
 */
#define BOOT_INTERFACE_ACTION_DISABLE   (0x50U)
#define BOOT_INTERFACE_ACTION_ENABLE    (0xFFU)

/*
 * 预装一次待执行的接口操作，不立即复位。
 * interface_id 只能是 BOOT_INTERFACE_SWD 或 BOOT_INTERFACE_BSL；
 * action 只能是 BOOT_INTERFACE_ACTION_DISABLE 或
 * BOOT_INTERFACE_ACTION_ENABLE。
 */
bool boot_interface_arm(uint8_t interface_id, uint8_t action);

/*
 * LIN 肯定响应完整发送后由 EOFTSEQ 中断调用。
 * 若存在待执行操作，则提交 BootROM 请求并复位；否则直接返回。
 */
void boot_interface_response_transmitted(void);

#endif /* BOOT_FEATURE_INTERFACE_CONTROL */

#endif /* BOOT_SWD_H */
