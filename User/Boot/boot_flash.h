#ifndef BOOT_FLASH_H
#define BOOT_FLASH_H

#include <stdbool.h>
#include <stdint.h>

/* TLE9954 NVM布局：BOOT 6扇区，APP 27扇区。结束地址为开区间。 */
#define BOOT_FLASH_APP_START_ADDRESS  (0x12003000UL)
#define BOOT_FLASH_APP_END_ADDRESS    (0x12010800UL)
#define BOOT_FLASH_METADATA_ADDRESS   (0x12010800UL)
#define BOOT_FLASH_NVM_END_ADDRESS    (0x12011000UL)
/*
 * TLE9954当前工程使用的SRAM范围。
 * 用于检查APP向量表中的初始MSP是否合法。
 */
#define BOOT_FLASH_SRAM_START_ADDRESS (0x18000000UL)
#define BOOT_FLASH_SRAM_END_ADDRESS   (0x18001800UL)
#define BOOT_FLASH_SECTOR_SIZE        (0x800UL)
#define BOOT_FLASH_PAGE_SIZE          (64UL)

/*
 * 开发兼容开关：允许 Keil 单独重烧 APP 后继续启动。
 *
 * 1U：结构完整的旧 APPV 元数据即使与当前 APP 的 CRC 不一致，也允许
 *     BOOT 在 APP 向量表校验通过后跳转。UPDT 和损坏的元数据仍会拦截。
 * 0U：量产严格模式，APPV 中的长度和 CRC 必须与 APP 完全一致。
 */
#ifndef BOOT_FLASH_ALLOW_STALE_APPV_FOR_DEBUG
#define BOOT_FLASH_ALLOW_STALE_APPV_FOR_DEBUG (0U)
#endif

typedef enum
{
    BOOT_FLASH_STATUS_OK = 0,
    BOOT_FLASH_STATUS_BUSY,
    BOOT_FLASH_STATUS_COMPLETE,
    BOOT_FLASH_STATUS_RANGE_ERROR,
    BOOT_FLASH_STATUS_ALIGNMENT_ERROR,
    BOOT_FLASH_STATUS_DATA_ERROR,
    BOOT_FLASH_STATUS_ROM_ERROR,
    BOOT_FLASH_STATUS_VERIFY_ERROR
} boot_flash_status_t;

/* 复位Flash操作状态；不修改NVM内容。 */
void boot_flash_init(void);

/* 检查任意地址区间是否完整落在APP分区内。 */
bool boot_flash_app_range_is_valid(uint32_t address, uint32_t length);

/* 检查指定区间是否全部为擦除值0xFF。 */
bool boot_flash_range_is_erased(uint32_t address, uint32_t length);

/* 准备擦除整个APP分区；本函数自身不擦除。 */
boot_flash_status_t boot_flash_erase_app_begin(void);

/* 每次只擦除一个2KB扇区，必须从BOOT主循环调用。 */
boot_flash_status_t boot_flash_erase_app_step(void);

/* 写入不跨越64字节NVM页的一段数据，并立即回读校验。 */
boot_flash_status_t boot_flash_write_page(
    uint32_t address,
    const uint8_t *data,
    uint32_t length);

bool boot_flash_erase_is_active(void);
uint32_t boot_flash_erase_next_address_get(void);
uint8_t boot_flash_last_rom_status_get(void);

/* 完整APP数据区的CRC-32/ISO-HDLC。 */
uint32_t boot_flash_crc32(uint32_t address, uint32_t length);

/* 擦除元数据扇区、写入有效标记，并再次回读验证。 */
boot_flash_status_t boot_flash_finalize_app(uint32_t length, uint32_t crc32);

/* 按上述策略检查APP元数据；升级进行中标记始终禁止跳转。 */
bool boot_flash_app_metadata_allows_boot(void);

    
/*
 * 只检查APP向量表，不检查APP有效标志：
 *
 * 1. 初始MSP必须位于SRAM范围；
 * 2. ResetHandler必须为Thumb地址；
 * 3. ResetHandler必须位于APP Flash范围。
 *
 * F002在写入APP有效标志之前调用该函数。
 */
bool boot_flash_app_vector_is_valid(void);

#endif /* BOOT_FLASH_H */
