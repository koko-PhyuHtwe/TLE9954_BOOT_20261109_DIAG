#ifndef SID11_ECU_RESET_H
#define SID11_ECU_RESET_H

#include <stdbool.h>
#include <stdint.h>

#define BOOT_UDS_SID_ECU_RESET (0x11U)

/* 初始化复位服务状态。 */
void SID11_EcuReset_Init(void);

/* 处理UDS载荷0x11 01；只有本次下载已经完整提交后才允许复位。 */
void SID11_EcuReset_Handle(
    const uint8_t *payload,
    uint16_t payload_length,
    bool programming_session_active,
    bool application_ready,
    uint8_t response[8]);

/* 0x51 01响应完整发送后由LIN EOFTSEQ中断调用。 */
void SID11_EcuReset_ResponseTransmitted(void);

#endif /* SID11_ECU_RESET_H */
