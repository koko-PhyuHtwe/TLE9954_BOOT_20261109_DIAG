/*******************************************************************************
 * File Name: ifxcfg_pins.h
 *
 * Description:
 * Pin configuration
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

#if !defined(IFXCFG_PINS_H)
#define IFXCFG_PINS_H

#include "ifxcfg_notices.h"
#include "ifx_device_headers.h"
#include "ifx_gpio.h"
#include "ifxcfg_routing.h"

#if defined(__cplusplus)
extern "C" {
#endif /* defined(__cplusplus) */

#define ioss_0_ENABLED 1U
#define GPIO_DRVCFG00_MODE_ALT1 GPIO_DRVCFG_MODE_ALT1
#define GPIO_DRVCFG00_MODE_ALT2 GPIO_DRVCFG_MODE_ALT2
#define GPIO_DRVCFG00_MODE_ALT3 GPIO_DRVCFG_MODE_ALT3
#define GPIO_DRVCFG00_MODE_ALT4 GPIO_DRVCFG_MODE_ALT4
#define GPIO_DRVCFG00_MODE_ALT5 GPIO_DRVCFG_MODE_ALT5
#define GPIO_DRVCFG00_MODE_ALT6 GPIO_DRVCFG_MODE_ALT6
#define GPIO_DRVCFG00_MODE_ALT7 GPIO_DRVCFG_MODE_ALT7
#define GPIO_DRVCFG00_MODE_ALT8 GPIO_DRVCFG_MODE_ALT8
#define GPIO_DRVCFG00_MODE_ALT9 GPIO_DRVCFG_MODE_ALT9
#define GPIO_DRVCFG00_MODE_ALT10 GPIO_DRVCFG_MODE_ALT10
#define GPIO_DRVCFG00_MODE_ALT11 GPIO_DRVCFG_MODE_ALT11
#define GPIO_DRVCFG00_MODE_ALT12 GPIO_DRVCFG_MODE_ALT12
#define GPIO_DRVCFG00_MODE_ALT13 GPIO_DRVCFG_MODE_ALT13
#define GPIO_DRVCFG00_MODE_ALT14 GPIO_DRVCFG_MODE_ALT14
#define GPIO_DRVCFG00_MODE_ALT15 GPIO_DRVCFG_MODE_ALT15

#define ioss_0_pin_7_ENABLED 1U
#define IFX_GPIO_ioss_0_pin_7 7

void init_ifxcfg_pins(void);

#if defined(__cplusplus)
}
#endif /* defined(__cplusplus) */

#endif /* IFXCFG_PINS_H */
