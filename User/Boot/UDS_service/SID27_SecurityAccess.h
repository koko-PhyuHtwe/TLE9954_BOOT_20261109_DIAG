#ifndef SID27_SECURITY_ACCESS_H
#define SID27_SECURITY_ACCESS_H

#include <stdbool.h>
#include <stdint.h>

#define BOOT_UDS_SID_SECURITY_ACCESS (0x27U)

/* BOOT初始化时调用。 */
void SID27_SecurityAccess_Init(void);

/* 重新进入编程会话时调用，使编程权限重新锁定。 */
void SID27_SecurityAccess_Lock(void);

/* 查询当前编程会话是否已经解锁。 */
bool SID27_SecurityAccess_IsUnlocked(void);

/* 处理0x27 01和0x27 02。 */
void SID27_SecurityAccess_Handle(
    const uint8_t request[8],
    bool programming_session_active,
    uint8_t response[8]);

#endif
