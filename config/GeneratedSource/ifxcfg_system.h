/*******************************************************************************
 * File Name: ifxcfg_system.h
 *
 * Description:
 * System configuration
 * This file was automatically generated and should not be modified.
 * Configurator Backend 3.80.0
 * device-db 4.100.0.10240
 * mtb-pdl-cat9 1.0.0.21070
 *
 *******************************************************************************
 * Copyright (c) Infineon Technologies AG
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 *   Redistributions of source code must retain the above copyright notice, this
 *   list of conditions and the  following disclaimer.
 *
 *   Redistributions in binary form must reproduce the above copyright notice,
 *   this list of conditions and the following disclaimer in the documentation
 *   and/or other materials provided with the distribution.
 *
 *   Neither the name of the copyright holders nor the names of its contributors
 *   may be used to endorse or promote products derived from this software
 *   without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
 * LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT  OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 * POSSIBILITY OF SUCH DAMAGE.
 ******************************************************************************/

#if !defined(IFXCFG_SYSTEM_H)
#define IFXCFG_SYSTEM_H

#include "ifxcfg_notices.h"
#include "ifx_device_headers.h"
#include "ifx_fsu.h"
#include "ifx_pmu.h"
#include "ifx_scu.h"
#include "system_cat9.h"
#include "ifx_bootrom.h"
#include "ifx_wdt.h"

#if defined(__cplusplus)
extern "C" {
#endif /* defined(__cplusplus) */

#define bootrom_0_ENABLED 1U
#define fsu_0_ENABLED 1U
#define IFX_EARLY_SYSTEM_INIT true
#define pmu_0_ENABLED 1U
#define scu_0_ENABLED 1U
#define scu_0_clock_0_cpuclk_0_ENABLED 1U
#define scu_0_clock_0_filtclk_0_ENABLED 1U
#define scu_0_clock_0_osc100k_0_ENABLED 1U
#define scu_0_clock_0_osc20m_0_ENABLED 1U
#define scu_0_clock_0_osc80m_0_ENABLED 1U
#define scu_0_clock_0_srcclk_0_ENABLED 1U
#define scu_0_clock_0_srcclk_1_ENABLED 1U
#define scu_0_clock_0_srcclk_2_ENABLED 1U
#define scu_0_clock_0_srcclk_3_ENABLED 1U
#define scu_0_clock_0_srcclk_4_ENABLED 1U
#define scu_0_clock_0_sysclk_0_ENABLED 1U
#define scu_0_clock_0_systickclk_0_ENABLED 1U
#define wdt_0_ENABLED 1U

void init_ifxcfg_system(void);

#if defined(__cplusplus)
}
#endif /* defined(__cplusplus) */

#endif /* IFXCFG_SYSTEM_H */
