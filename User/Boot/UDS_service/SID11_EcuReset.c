#include "SID11_EcuReset.h"
#include "boot_uds_service.h"
#include "ifx_device_headers.h"

/* SID11载荷长度：SID(0x11) + Subfunction(0x01)，共2字节。 */
#define SID11_PAYLOAD_LEN              (0x02U)
/* SID11硬复位子功能号。 */
#define SID11_HARD_RESET_SUBFUNCTION   (0x01U)
/* NRC 0x12：子功能不支持。 */
#define SID11_NRC_SUBFUNCTION          (0x12U)

/* 复位已武装标志：肯定响应完整发送后才执行系统复位。 */
static volatile bool sid11_reset_armed;

/* 初始化SID11服务状态。 */
void SID11_EcuReset_Init(void)
{
    sid11_reset_armed = false;
}

/*
 * 处理UDS载荷11 01。
 * 只有处于编程会话且APP完整性检查已通过时，才返回51 01并武装复位。
 */
void SID11_EcuReset_Handle(const uint8_t *payload, uint16_t payload_length,
                           bool programming_session_active, bool application_ready,
                           uint8_t response[8])
{
    sid11_reset_armed = false;

    /* SID11 HardReset仅允许在编程会话执行。 */
    if (!programming_session_active)
    {
        boot_uds_service_negative_response(BOOT_UDS_SID_ECU_RESET,
                                           BOOT_UDS_NRC_SUBFUNCTION_SESSION,
                                           response);
        return;
    }

    if (payload_length != SID11_PAYLOAD_LEN)
    {
        boot_uds_service_negative_response(BOOT_UDS_SID_ECU_RESET,
                                           BOOT_UDS_NRC_INCORRECT_LENGTH,
                                           response);
        return;
    }

    /* 当前只支持0x01 HardReset。 */
    if (payload[1] != SID11_HARD_RESET_SUBFUNCTION)
    {
        boot_uds_service_negative_response(BOOT_UDS_SID_ECU_RESET,
                                           SID11_NRC_SUBFUNCTION,
                                           response);
        return;
    }

    /* APP未通过完整性检查时不允许复位启动。 */
    if (!application_ready)
    {
        boot_uds_service_negative_response(BOOT_UDS_SID_ECU_RESET,
                                           BOOT_UDS_NRC_CONDITIONS_NOT_CORRECT,
                                           response);
        return;
    }

    boot_uds_service_response_clear(response);
    response[1] = 0x02U;
    response[2] = BOOT_UDS_SID_ECU_RESET + BOOT_UDS_POSITIVE_RESPONSE_OFFSET;
    response[3] = SID11_HARD_RESET_SUBFUNCTION;

    sid11_reset_armed = true;
}

/* LIN肯定响应完整发送后执行系统复位。 */
void SID11_EcuReset_ResponseTransmitted(void)
{
    if (!sid11_reset_armed)
    {
        return;
    }

    sid11_reset_armed = false;
    __DSB();
    __ISB();
    NVIC_SystemReset();

    while (true)
    {
        __NOP();
    }
}
