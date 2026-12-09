#include "boot_flash.h"

#include <stddef.h>
#include <string.h>
#include "ifx_bootrom.h"
#include "ifx_device_headers.h"

#if (NVM_PAGE_SIZE != BOOT_FLASH_PAGE_SIZE)
#error "BOOT_FLASH_PAGE_SIZE must match the TLE9954 BootROM NVM page size"
#endif

#if ((BOOT_FLASH_METADATA_ADDRESS - BOOT_FLASH_APP_START_ADDRESS) != (27UL * BOOT_FLASH_SECTOR_SIZE))
#error "TLE9954 APP data area must contain exactly 27 sectors"
#endif

#define BOOT_FLASH_MARKER_VALID_MAGIC   (0x41505056UL) /* APPV */
#define BOOT_FLASH_MARKER_UPDATE_MAGIC  (0x55504454UL) /* UPDT */
#define BOOT_FLASH_MARKER_VERSION       (0x00010000UL)

typedef enum
{
    BOOT_FLASH_ERASE_IDLE = 0,
    BOOT_FLASH_ERASE_METADATA,
    BOOT_FLASH_WRITE_UPDATE_MARKER,
    BOOT_FLASH_ERASE_APP_DATA
} boot_flash_erase_phase_t;

static bool boot_flash_erase_active;
static uint32_t boot_flash_erase_next_address;
static uint8_t boot_flash_last_rom_status;
static boot_flash_erase_phase_t boot_flash_erase_phase;

static void boot_flash_u32_write(uint8_t *data, uint32_t value)
{
    data[0] = (uint8_t)value; data[1] = (uint8_t)(value >> 8U);
    data[2] = (uint8_t)(value >> 16U); data[3] = (uint8_t)(value >> 24U);
}

static uint32_t boot_flash_u32_read(const volatile uint8_t *data)
{
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8U) | ((uint32_t)data[2] << 16U) | ((uint32_t)data[3] << 24U);
}

static void boot_flash_marker_build(uint8_t page[BOOT_FLASH_PAGE_SIZE], uint32_t magic, uint32_t length, uint32_t crc32)
{
    memset(page, 0xFF, BOOT_FLASH_PAGE_SIZE);
    boot_flash_u32_write(&page[0], magic);
    boot_flash_u32_write(&page[4], ~magic);
    boot_flash_u32_write(&page[8], length);
    boot_flash_u32_write(&page[12], ~length);
    boot_flash_u32_write(&page[16], crc32);
    boot_flash_u32_write(&page[20], ~crc32);
    boot_flash_u32_write(&page[24], BOOT_FLASH_MARKER_VERSION);
    boot_flash_u32_write(&page[28], ~BOOT_FLASH_MARKER_VERSION);
}

static bool boot_flash_data_matches(uint32_t address, const uint8_t *data, uint32_t length)
{
    const volatile uint8_t *flash_data = (const volatile uint8_t *)(uintptr_t)address;
    uint32_t index;
    for (index = 0UL; index < length; ++index)
    {
        if (flash_data[index] != data[index])
        {
            return false;
        }
    }
    return true;
}

static boot_flash_status_t boot_flash_raw_erase_sector(uint32_t address)
{
    uint32_t previous_primask = __get_PRIMASK();
    __disable_irq();
    boot_flash_last_rom_status = (uint8_t)ifx_nvm_erase(address, NVM_ERASE_SECTOR);
    if (previous_primask == 0UL)
    {
        __enable_irq();
    }
    return (boot_flash_last_rom_status == (uint8_t)GENERIC_E_OK) ? BOOT_FLASH_STATUS_OK : BOOT_FLASH_STATUS_ROM_ERROR;
}

static boot_flash_status_t boot_flash_raw_write(uint32_t address, const uint8_t *data, uint32_t length)
{
    uint32_t previous_primask = __get_PRIMASK();
    __disable_irq();
    boot_flash_last_rom_status = (uint8_t)ifx_nvm_write(address, data, length, NVM_OPTIONS_RETRY_MASK);
    if (previous_primask == 0UL)
    {
        __enable_irq();
    }
    if (boot_flash_last_rom_status != (uint8_t)GENERIC_E_OK)
    {
        return BOOT_FLASH_STATUS_ROM_ERROR;
    }
    return boot_flash_data_matches(address, data, length) ? BOOT_FLASH_STATUS_OK : BOOT_FLASH_STATUS_VERIFY_ERROR;
}

void boot_flash_init(void)
{
    boot_flash_erase_active = false;
    boot_flash_erase_next_address = BOOT_FLASH_APP_START_ADDRESS;
    boot_flash_last_rom_status = (uint8_t)GENERIC_E_OK;
    boot_flash_erase_phase = BOOT_FLASH_ERASE_IDLE;
}

bool boot_flash_app_range_is_valid(uint32_t address, uint32_t length)
{
    if (length == 0UL)
    {
        return false;
    }
    if (address < BOOT_FLASH_APP_START_ADDRESS)
    {
        return false;
    }
    if (address >= BOOT_FLASH_APP_END_ADDRESS)
    {
        return false;
    }
    return length <= (BOOT_FLASH_APP_END_ADDRESS - address);
}

bool boot_flash_range_is_erased(uint32_t address, uint32_t length)
{
    const volatile uint8_t *flash_data;
    uint32_t index;

    if (length == 0UL)
    {
        return false;
    }
    if (address < BOOT_FLASH_APP_START_ADDRESS)
    {
        return false;
    }
    if (address >= BOOT_FLASH_NVM_END_ADDRESS)
    {
        return false;
    }
    if (length > (BOOT_FLASH_NVM_END_ADDRESS - address))
    {
        return false;
    }

    flash_data = (const volatile uint8_t *)(uintptr_t)address;
    for (index = 0UL; index < length; ++index)
    {
        if (flash_data[index] != 0xFFU)
        {
            return false;
        }
    }
    return true;
}

boot_flash_status_t boot_flash_erase_app_begin(void)
{
    if (boot_flash_erase_active)
    {
        return BOOT_FLASH_STATUS_BUSY;
    }

    boot_flash_erase_active = true;
    boot_flash_erase_phase = BOOT_FLASH_ERASE_METADATA;
    boot_flash_erase_next_address = BOOT_FLASH_METADATA_ADDRESS;
    boot_flash_last_rom_status = (uint8_t)GENERIC_E_OK;
    return BOOT_FLASH_STATUS_OK;
}

boot_flash_status_t boot_flash_erase_app_step(void)
{
    boot_flash_status_t status;
    uint8_t marker_page[BOOT_FLASH_PAGE_SIZE];

    if (!boot_flash_erase_active)
    {
        return BOOT_FLASH_STATUS_COMPLETE;
    }

    if (boot_flash_erase_phase == BOOT_FLASH_ERASE_METADATA)
    {
        status = boot_flash_raw_erase_sector(BOOT_FLASH_METADATA_ADDRESS);
        if (status != BOOT_FLASH_STATUS_OK)
        {
            boot_flash_erase_active = false;
            return status;
        }
        if (!boot_flash_range_is_erased(BOOT_FLASH_METADATA_ADDRESS, BOOT_FLASH_SECTOR_SIZE))
        {
            boot_flash_erase_active = false;
            return BOOT_FLASH_STATUS_VERIFY_ERROR;
        }

        boot_flash_erase_phase = BOOT_FLASH_WRITE_UPDATE_MARKER;
        return BOOT_FLASH_STATUS_BUSY;
    }

    if (boot_flash_erase_phase == BOOT_FLASH_WRITE_UPDATE_MARKER)
    {
        boot_flash_marker_build(marker_page, BOOT_FLASH_MARKER_UPDATE_MAGIC, 0UL, 0UL);
        status = boot_flash_raw_write(BOOT_FLASH_METADATA_ADDRESS, marker_page, BOOT_FLASH_PAGE_SIZE);
        if (status != BOOT_FLASH_STATUS_OK)
        {
            boot_flash_erase_active = false;
            return status;
        }

        boot_flash_erase_next_address = BOOT_FLASH_APP_START_ADDRESS;
        boot_flash_erase_phase = BOOT_FLASH_ERASE_APP_DATA;
        return BOOT_FLASH_STATUS_BUSY;
    }

    if (boot_flash_erase_next_address < BOOT_FLASH_APP_START_ADDRESS)
    {
        boot_flash_erase_active = false;
        return BOOT_FLASH_STATUS_RANGE_ERROR;
    }
    if (boot_flash_erase_next_address >= BOOT_FLASH_APP_END_ADDRESS)
    {
        boot_flash_erase_active = false;
        return BOOT_FLASH_STATUS_RANGE_ERROR;
    }
    if ((boot_flash_erase_next_address % BOOT_FLASH_SECTOR_SIZE) != 0UL)
    {
        boot_flash_erase_active = false;
        return BOOT_FLASH_STATUS_RANGE_ERROR;
    }

    status = boot_flash_raw_erase_sector(boot_flash_erase_next_address);
    if (status != BOOT_FLASH_STATUS_OK)
    {
        boot_flash_erase_active = false;
        return status;
    }
    if (!boot_flash_range_is_erased(boot_flash_erase_next_address, BOOT_FLASH_SECTOR_SIZE))
    {
        boot_flash_erase_active = false;
        return BOOT_FLASH_STATUS_VERIFY_ERROR;
    }

    boot_flash_erase_next_address += BOOT_FLASH_SECTOR_SIZE;
    if (boot_flash_erase_next_address >= BOOT_FLASH_APP_END_ADDRESS)
    {
        boot_flash_erase_active = false;
        boot_flash_erase_phase = BOOT_FLASH_ERASE_IDLE;
        return BOOT_FLASH_STATUS_COMPLETE;
    }

    return BOOT_FLASH_STATUS_BUSY;
}

boot_flash_status_t boot_flash_write_page(uint32_t address, const uint8_t *data, uint32_t length)
{
    uint32_t page_offset;

    if (data == NULL)
    {
        return BOOT_FLASH_STATUS_DATA_ERROR;
    }
    if (length == 0UL)
    {
        return BOOT_FLASH_STATUS_DATA_ERROR;
    }
    if (!boot_flash_app_range_is_valid(address, length))
    {
        return BOOT_FLASH_STATUS_RANGE_ERROR;
    }

    page_offset = address % BOOT_FLASH_PAGE_SIZE;
    if ((page_offset + length) > BOOT_FLASH_PAGE_SIZE)
    {
        return BOOT_FLASH_STATUS_ALIGNMENT_ERROR;
    }
    if (!boot_flash_range_is_erased(address, length))
    {
        return BOOT_FLASH_STATUS_DATA_ERROR;
    }

    return boot_flash_raw_write(address, data, length);
}

/*
 * CRC-32/ISO-HDLC 半字节查表
 * 多项式: 0xEDB88320
 * 初始值: 0xFFFFFFFF
 * 结束异或: 0xFFFFFFFF
 */
static const uint32_t boot_flash_crc32_table[16] =
{
    0x00000000UL, 0x1DB71064UL, 0x3B6E20C8UL, 0x26D930ACUL,
    0x76DC4190UL, 0x6B6B51F4UL, 0x4DB26158UL, 0x5005713CUL,
    0xEDB88320UL, 0xF00F9344UL, 0xD6D6A3E8UL, 0xCB61B38CUL,
    0x9B64C2B0UL, 0x86D3D2D4UL, 0xA00AE278UL, 0xBDBDF21CUL
};

/*
 * 校验APP向量表合法性
 * 注意：F002阶段元数据标志还未写入，不能调用boot_flash_app_metadata_allows_boot
 */
bool boot_flash_app_vector_is_valid(void)
{
    const volatile uint32_t *vector_table = (const volatile uint32_t *)(uintptr_t)BOOT_FLASH_APP_START_ADDRESS;
    uint32_t initial_sp = vector_table[0];
    uint32_t reset_handler = vector_table[1];
    uint32_t reset_address = reset_handler & ~1UL;

    bool stack_is_valid = false;
    bool reset_is_thumb = false;
    bool reset_is_in_app = false;

    if ((initial_sp > BOOT_FLASH_SRAM_START_ADDRESS) && (initial_sp <= BOOT_FLASH_SRAM_END_ADDRESS))
    {
        stack_is_valid = true;
    }
    if ((reset_handler & 1UL) != 0UL)
    {
        reset_is_thumb = true;
    }
    if ((reset_address >= BOOT_FLASH_APP_START_ADDRESS) && (reset_address < BOOT_FLASH_APP_END_ADDRESS))
    {
        reset_is_in_app = true;
    }

    return stack_is_valid && reset_is_thumb && reset_is_in_app;
}

uint32_t boot_flash_crc32(uint32_t address, uint32_t length)
{
    const volatile uint8_t *data = (const volatile uint8_t *)(uintptr_t)address;
    uint32_t crc = 0xFFFFFFFFUL;
    uint32_t index;

    for (index = 0UL; index < length; ++index)
    {
        crc ^= (uint32_t)data[index];
        crc = (crc >> 4U) ^ boot_flash_crc32_table[crc & 0x0FUL];
        crc = (crc >> 4U) ^ boot_flash_crc32_table[crc & 0x0FUL];
    }
    return crc ^ 0xFFFFFFFFUL;
}

boot_flash_status_t boot_flash_finalize_app(uint32_t length, uint32_t crc32)
{
    boot_flash_status_t status;
    uint8_t marker_page[BOOT_FLASH_PAGE_SIZE];

    if (!boot_flash_app_range_is_valid(BOOT_FLASH_APP_START_ADDRESS, length))
    {
        return BOOT_FLASH_STATUS_RANGE_ERROR;
    }
    if (boot_flash_crc32(BOOT_FLASH_APP_START_ADDRESS, length) != crc32)
    {
        return BOOT_FLASH_STATUS_VERIFY_ERROR;
    }

    status = boot_flash_raw_erase_sector(BOOT_FLASH_METADATA_ADDRESS);
    if (status != BOOT_FLASH_STATUS_OK)
    {
        return status;
    }
    if (!boot_flash_range_is_erased(BOOT_FLASH_METADATA_ADDRESS, BOOT_FLASH_SECTOR_SIZE))
    {
        return BOOT_FLASH_STATUS_VERIFY_ERROR;
    }

    boot_flash_marker_build(marker_page, BOOT_FLASH_MARKER_VALID_MAGIC, length, crc32);
    return boot_flash_raw_write(BOOT_FLASH_METADATA_ADDRESS, marker_page, BOOT_FLASH_PAGE_SIZE);
}

bool boot_flash_app_metadata_allows_boot(void)
{
    const volatile uint8_t *marker = (const volatile uint8_t *)(uintptr_t)BOOT_FLASH_METADATA_ADDRESS;
    uint32_t magic;
    uint32_t magic_inv;
    uint32_t length;
    uint32_t length_inv;
    uint32_t crc32;
    uint32_t crc32_inv;
    uint32_t version;
    uint32_t version_inv;

    if (boot_flash_range_is_erased(BOOT_FLASH_METADATA_ADDRESS, BOOT_FLASH_PAGE_SIZE))
    {
        #if (BOOT_FLASH_ALLOW_STALE_APPV_FOR_DEBUG != 0U)
        /*
         * 仅调试阶段允许Keil直接烧录APP后启动。
         */
          return true;
       #else
        /*
         * 正式版本没有APP有效元数据，禁止启动APP。
         */
         return false;
       #endif
    }

    magic = boot_flash_u32_read(&marker[0]);
    magic_inv = boot_flash_u32_read(&marker[4]);
    if ((magic == BOOT_FLASH_MARKER_UPDATE_MAGIC) && (magic_inv == ~BOOT_FLASH_MARKER_UPDATE_MAGIC))
    {
        return false;
    }

    length = boot_flash_u32_read(&marker[8]);
    length_inv = boot_flash_u32_read(&marker[12]);
    crc32 = boot_flash_u32_read(&marker[16]);
    crc32_inv = boot_flash_u32_read(&marker[20]);
    version = boot_flash_u32_read(&marker[24]);
    version_inv = boot_flash_u32_read(&marker[28]);

    if (magic != BOOT_FLASH_MARKER_VALID_MAGIC)
    {
        return false;
    }
    if (magic_inv != ~BOOT_FLASH_MARKER_VALID_MAGIC)
    {
        return false;
    }
    if (length_inv != ~length)
    {
        return false;
    }
    if (crc32_inv != ~crc32)
    {
        return false;
    }
    if (version != BOOT_FLASH_MARKER_VERSION)
    {
        return false;
    }
    if (version_inv != ~BOOT_FLASH_MARKER_VERSION)
    {
        return false;
    }
    if (!boot_flash_app_range_is_valid(BOOT_FLASH_APP_START_ADDRESS, length))
    {
        return false;
    }

    if (boot_flash_crc32(BOOT_FLASH_APP_START_ADDRESS, length) == crc32)
    {
        return true;
    }

#if (BOOT_FLASH_ALLOW_STALE_APPV_FOR_DEBUG != 0U)
    /*
     * 开发调试开关：支持Keil直接烧APP而不更新元数据
     * 魔数、反码、版本、长度范围合法即可放行；UPDT标记和损坏元数据依然拦截
     * 向量表合法性单独由 boot_flash_app_vector_is_valid 校验
     */
    return true;
#else
    return false;
#endif
}

bool boot_flash_erase_is_active(void)
{
    return boot_flash_erase_active;
}

uint32_t boot_flash_erase_next_address_get(void)
{
    return boot_flash_erase_next_address;
}

uint8_t boot_flash_last_rom_status_get(void)
{
    return boot_flash_last_rom_status;
}
