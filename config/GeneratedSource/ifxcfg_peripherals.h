/*******************************************************************************
 * File Name: ifxcfg_peripherals.h
 *
 * Description:
 * Peripheral Hardware Block configuration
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

#if !defined(IFXCFG_PERIPHERALS_H)
#define IFXCFG_PERIPHERALS_H

#include "ifxcfg_notices.h"
#include "ifx_device_headers.h"
#include "ifx_adc12.h"
#include "ifx_syslib.h"
#include "ifxcfg_routing.h"
#include "ifx_bdrv.h"
#include "ifx_ccu7.h"
#include "ifx_csa.h"
#include "ifx_gpt12.h"

#if defined(__cplusplus)
extern "C" {
#endif /* defined(__cplusplus) */

#define adc12_0_adc12_0_ENABLED 1U
#define bdrv_0_bdrv_0_ENABLED 1U
#define ccu7_0_ccu7_0_ENABLED 1U
#define csacsc_0_ENABLED 1U
#define gpt12_0_gpt12_0_ENABLED 1U


void CCU7_2_Handler(void);
void GPT12_0_Handler(void);
void init_ifxcfg_peripherals(void);

#if defined(__cplusplus)
}
#endif /* defined(__cplusplus) */

#endif /* IFXCFG_PERIPHERALS_H */
