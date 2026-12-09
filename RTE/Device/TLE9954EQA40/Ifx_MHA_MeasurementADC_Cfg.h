/**
 * @cond
 ***********************************************************************************************************************
 *
 * Copyright (c) 2018, Infineon Technologies AG
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without modification,are permitted provided that the
 * following conditions are met:
 *
 *   Redistributions of source code must retain the above copyright notice, this list of conditions and the  following
 *   disclaimer.
 *
 *   Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the
 *   following disclaimer in the documentation and/or other materials provided with the distribution.
 *
 *   Neither the name of the copyright holders nor the names of its contributors may be used to endorse or promote
 *   products derived from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES,
 * INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE  FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
 * SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
 * WHETHER IN CONTRACT, STRICT LIABILITY,OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT  OF THE
 * USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 *
 **********************************************************************************************************************/
#ifndef IFX_MHA_MEASUREMENTADC_CFG_H
#define IFX_MHA_MEASUREMENTADC_CFG_H

/* XML Version 1.0.7 */
#define IFX_MHA_MEASUREMENTADC_CFG_XML_VERSION (10007)

#define IFX_MHA_MEASUREMENTADC_CFG_BASE_CURRENT_A (25.00000)

#define IFX_MHA_MEASUREMENTADC_CFG_BASE_VOLTAGE_V (13.00000)

#define IFX_MHA_MEASUREMENTADC_CFG_CALIBRATION_CYCLES (0x80) /*decimal 128*/

#define IFX_MHA_MEASUREMENTADC_CFG_CONVERT_VDC_TO_Q15 (0x4937) /*decimal 18743*/

#define IFX_MHA_MEASUREMENTADC_CFG_CSA_GAIN (0x2) /*decimal 2*/

#define IFX_MHA_MEASUREMENTADC_CFG_CURRENT_GAIN_Q_11 (0x7200) /*decimal 29184*/

#define IFX_MHA_MEASUREMENTADC_CFG_CURRENT_GAIN_Q_14 (0x583E) /*decimal 22590*/

#define IFX_MHA_MEASUREMENTADC_CFG_CURRENT_GAIN_Q_20 (0x7D35) /*decimal 32053*/

#define IFX_MHA_MEASUREMENTADC_CFG_CURRENT_GAIN_Q_25 (0x6703) /*decimal 26371*/

#define IFX_MHA_MEASUREMENTADC_CFG_CURRENT_GAIN_Q_35 (0x49A9) /*decimal 18857*/

#define IFX_MHA_MEASUREMENTADC_CFG_CURRENT_GAIN_Q_50 (0x6737) /*decimal 26423*/

#define IFX_MHA_MEASUREMENTADC_CFG_CURRENT_GAIN_SHIFT_11 (0xB) /*decimal 11*/

#define IFX_MHA_MEASUREMENTADC_CFG_CURRENT_GAIN_SHIFT_14 (0xB) /*decimal 11*/

#define IFX_MHA_MEASUREMENTADC_CFG_CURRENT_GAIN_SHIFT_20 (0xC) /*decimal 12*/

#define IFX_MHA_MEASUREMENTADC_CFG_CURRENT_GAIN_SHIFT_25 (0xC) /*decimal 12*/

#define IFX_MHA_MEASUREMENTADC_CFG_CURRENT_GAIN_SHIFT_35 (0xC) /*decimal 12*/

#define IFX_MHA_MEASUREMENTADC_CFG_CURRENT_GAIN_SHIFT_50 (0xD) /*decimal 13*/

#define IFX_MHA_MEASUREMENTADC_CFG_ENABLE_FAULT_OUT (0x0) /*decimal 0*/

#define IFX_MHA_MEASUREMENTADC_CFG_FAULT_OUT usrFaultCallback

#define IFX_MHA_MEASUREMENTADC_CFG_SHUNT_RES_MOHM (2.00000)

#define IFX_MHA_MEASUREMENTADC_CFG_VDC_SHIFT_FACTOR (0xC) /*decimal 12*/

#endif /* IFX_MHA_MEASUREMENTADC_CFG_H */
