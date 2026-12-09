/*******************************************************************************
 * \file    ifxcfg_bootrom.c
 * \version 1.0.0
 *
 * \brief   This file contains the Boot ROM configuration.
 * This file was automatically generated and should not be modified.
 *
 *******************************************************************************
 * \copyright
 * Copyright (C) Infineon Technologies AG
 *
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 *    Redistributions of source code must retain the above copyright notice,
 *    this list of conditions and the following disclaimer.
 *
 *    Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 *    Neither the name of the copyright holders nor the names of its
 *    contributors may be used to endorse or promote products derived from
 *    this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER
 * IN CONTRACT, STRICT LIABILITY,OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT  OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 *
 ******************************************************************************/


/*******************************************************************************
 *                                  Includes                                   *
 ******************************************************************************/
#include "bootrom_cfg.h"
#include "system_cat9.h"

/*******************************************************************************
 *                             Global Structures                               *
 ******************************************************************************/
#if defined (__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#endif

#if defined(__ARMCC_VERSION)
/* Arm Compiler V5 and V6 */
const ifx_bootrom_cfg_t bootrom_cfg IFX_SECTION("BOOTROM_CFG") =
#elif defined(__IAR_SYSTEMS_ICC__)
/* IAR compiler */
IFX_SECTION("BOOTROM_CFG") __root const ifx_bootrom_cfg_t bootrom_cfg =
#elif defined (__GNUC__)
/* GNU compiler */
const ifx_bootrom_cfg_t bootrom_cfg IFX_SECTION(".BOOTROM_CFG") =
#endif
{
    /*
     * TLE9954 NVM: 36 sectors, 2 KB per sector.
     * BOOT   =  6 sectors = 12 KB, 0x12000000..0x12002FFF
     * APP    = 27 sectors = 54 KB, 0x12003000..0x120107FF
     * UDATA  =  1 sector
     * EEPROM =  2 sectors
     */
    .NAC         = 0x06U,     //注意：原0x06U修改为0x00U后，后期芯片成砖，无法再依赖上电 LIN BSL救砖。
    .NAD         = 0xFFU,
    .ITFO        = 0x38U,
    .UBSL_size   = 6U,
    .UCODE_size  = 27U,
    .UDATA_size  = 1U,
    .EEPROM_size = 2U,
};

#if defined (__GNUC__)
#pragma GCC diagnostic pop
#endif
