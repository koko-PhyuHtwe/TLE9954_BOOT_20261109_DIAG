#include "SID27_SecurityAccess.h"
#include "boot_uds_service.h"

/*********************************************************
 * 宏定义区域：算法常量、子功能号、UDS否定响应码
 *********************************************************/
/* 密钥计算算法常量 */
#define SID27_KEY_XOR_CONSTANT          (0xA5C39E71UL)
#define SID27_KEY_ADD_CONSTANT          (0x6D2B79F5UL)

/* 种子随机数初始状态值 */
#define SID27_INITIAL_SEED_STATE        (0x13579BDFUL)

/* SID27 子功能定义 */
#define SID27_REQUEST_SEED_SUBFUNCTION  (0x01U)   // 请求随机种子
#define SID27_SEND_KEY_SUBFUNCTION      (0x02U)   // 发送校验密钥

/* UDS 否定响应错误码 NRC */
#define SID27_NRC_SUBFUNCTION_NOT_SUPPORTED (0x12U)  // 不支持当前子功能
#define SID27_NRC_REQUEST_SEQUENCE_ERROR    (0x24U)  // 请求时序错误
#define SID27_NRC_INVALID_KEY               (0x35U)  // 密钥校验失败

/*********************************************************
 * 模块私有全局变量
 *********************************************************/
static bool        sid27_unlocked;      // 安全访问解锁状态标志
static bool        sid27_seed_valid;    // 当前种子有效性标志
static uint32_t    sid27_active_seed;   // 当前待校验有效种子
static uint32_t    sid27_seed_state;    // Xorshift随机数迭代状态

/*********************************************************
 * 私有函数声明
 *********************************************************/
static uint32_t sid27_rotate_left(uint32_t value, uint8_t bits);
static uint32_t sid27_calculate_key(uint32_t seed);
static uint32_t sid27_generate_seed(void);

/*********************************************************
 * 函数名称：sid27_rotate_left
 * 功能描述：32位无符号数据循环左移
 * 入参：value - 待移位数据
 *       bits  - 移位位数
 * 出参：移位后的32位数据
 *********************************************************/
static uint32_t sid27_rotate_left(uint32_t value, uint8_t bits)
{
    return (value << bits) | (value >> (32U - bits));
}

/*********************************************************
 * 函数名称：sid27_calculate_key
 * 功能描述：根据随机种子计算校验密钥
 * 算法流程：异或常量 -> 循环左移7位 -> 叠加常量
 * 入参：seed - 设备下发的随机种子
 * 出参：计算得到的校验密钥
 *********************************************************/
static uint32_t sid27_calculate_key(uint32_t seed)
{
    uint32_t value = 0U;

    value = seed ^ SID27_KEY_XOR_CONSTANT;
    value = sid27_rotate_left(value, 7U);
    value += SID27_KEY_ADD_CONSTANT;

    return value;
}

/*********************************************************
 * 函数名称：sid27_generate_seed
 * 功能描述：基于Xorshift32算法生成伪随机种子
 * 注意：仅开发调试使用，非密码学安全随机数
 * 出参：生成的32位随机种子
 *********************************************************/
static uint32_t sid27_generate_seed(void)
{
    uint32_t value = sid27_seed_state;

    // Xorshift32 迭代算法
    value ^= value << 13U;
    value ^= value >> 17U;
    value ^= value << 5U;

    // 防归零保护，归零则重置为初始状态
    if (value == 0UL)
    {
        value = SID27_INITIAL_SEED_STATE;
    }

    // 更新随机数状态，保证下次迭代随机性
    sid27_seed_state = value;

    return value;
}

/*********************************************************
 * 函数名称：SID27_SecurityAccess_Init
 * 功能描述：SID27安全访问模块初始化
 * 初始化随机数状态、锁定安全访问权限
 *********************************************************/
void SID27_SecurityAccess_Init(void)
{
    // 初始化随机种子状态
    sid27_seed_state = SID27_INITIAL_SEED_STATE;

    // 默认上锁，禁止安全访问
    SID27_SecurityAccess_Lock();
}

/*********************************************************
 * 函数名称：SID27_SecurityAccess_Lock
 * 功能描述：安全访问权限锁定
 * 清除解锁状态、失效当前种子
 *********************************************************/
void SID27_SecurityAccess_Lock(void)
{
    sid27_unlocked    = false;
    sid27_seed_valid  = false;
    sid27_active_seed = 0UL;
}

/*********************************************************
 * 函数名称：SID27_SecurityAccess_IsUnlocked
 * 功能描述：获取当前安全访问解锁状态
 * 出参：true-已解锁  false-已锁定
 *********************************************************/
bool SID27_SecurityAccess_IsUnlocked(void)
{
    return sid27_unlocked;
}

/*********************************************************
 * 函数名称：SID27_SecurityAccess_Handle
 * 功能描述：SID27安全访问服务主处理函数
 * 处理请求种子、校验密钥、异常场景
 * 入参：request[8] - UDS接收请求报文
 *       programming_session_active - 编程会话状态
 * 出参：response[8] - UDS响应报文
 *********************************************************/
void SID27_SecurityAccess_Handle(const uint8_t request[8], bool programming_session_active, uint8_t response[8])
{
    uint8_t  subfunction = 0U;
    uint32_t received_key = 0U;
    uint32_t expected_key = 0U;

    // 1. 合法性校验：仅编程会话允许安全访问
    if (!programming_session_active)
    {
        boot_uds_service_negative_response(BOOT_UDS_SID_SECURITY_ACCESS, BOOT_UDS_NRC_SUBFUNCTION_SESSION, response);
        return;
    }

    // 获取子功能号
    subfunction = request[3];

    // 2. 子功能 0x01：请求随机种子
    if (subfunction == SID27_REQUEST_SEED_SUBFUNCTION)
    {
        // 校验请求报文长度
        if (request[1] != 0x02U)
        {
            boot_uds_service_negative_response(BOOT_UDS_SID_SECURITY_ACCESS, BOOT_UDS_NRC_INCORRECT_LENGTH, response);
            return;
        }

        // 清空响应报文，填充正向响应头
        boot_uds_service_response_clear(response);
        response[1] = 0x06U;
        response[2] = BOOT_UDS_SID_SECURITY_ACCESS + BOOT_UDS_POSITIVE_RESPONSE_OFFSET;
        response[3] = SID27_REQUEST_SEED_SUBFUNCTION;

        // 已解锁状态：直接返回种子0，无需密钥校验
        if (sid27_unlocked)
        {
            boot_uds_service_write_u32_be(&response[4], 0UL);
            return;
        }

        // 生成新种子并标记有效
        sid27_active_seed = sid27_generate_seed();
        sid27_seed_valid = true;

        // 填充种子到响应报文
        boot_uds_service_write_u32_be(&response[4], sid27_active_seed);
        return;
    }

    // 3. 子功能 0x02：发送密钥校验
    if (subfunction == SID27_SEND_KEY_SUBFUNCTION)
    {
        // 校验请求报文长度
        if (request[1] != 0x06U)
        {
            boot_uds_service_negative_response(BOOT_UDS_SID_SECURITY_ACCESS, BOOT_UDS_NRC_INCORRECT_LENGTH, response);
            return;
        }

        // 校验请求时序：必须先请求种子再校验密钥
        if (!sid27_seed_valid)
        {
            boot_uds_service_negative_response(BOOT_UDS_SID_SECURITY_ACCESS, SID27_NRC_REQUEST_SEQUENCE_ERROR, response);
            return;
        }

        // 读取上位机下发的校验密钥
        received_key = boot_uds_service_read_u32_be(&request[4]);
        // 本地计算期望密钥
        expected_key = sid27_calculate_key(sid27_active_seed);

        // 单次种子仅允许一次校验，立即失效种子
        sid27_seed_valid = false;
        sid27_active_seed = 0UL;

        // 密钥校验失败：返回错误码，保持锁定
        if (received_key != expected_key)
        {
            sid27_unlocked = false;
            boot_uds_service_negative_response(BOOT_UDS_SID_SECURITY_ACCESS, SID27_NRC_INVALID_KEY, response);
            return;
        }

        // 密钥校验成功：解锁安全访问权限
        sid27_unlocked = true;
        boot_uds_service_response_clear(response);
        response[1] = 0x02U;
        response[2] = BOOT_UDS_SID_SECURITY_ACCESS + BOOT_UDS_POSITIVE_RESPONSE_OFFSET;
        response[3] = SID27_SEND_KEY_SUBFUNCTION;

        return;
    }

    // 4. 不支持的子功能，返回错误
    boot_uds_service_negative_response(BOOT_UDS_SID_SECURITY_ACCESS, SID27_NRC_SUBFUNCTION_NOT_SUPPORTED, response);
}

