/*******************************************************************************
 * File Name: ifxcfg_system.c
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

#include "ifxcfg_system.h"


ifx_fsu_startup_res_t init_ifxcfg_fsu(void);

void ifx_SystemInit(void);

__STATIC_INLINE void init_ifxcfg_pmu(void);

__STATIC_INLINE void init_ifxcfg_scu(void);

__STATIC_INLINE void init_ifxcfg_wdt(void);


ifx_fsu_startup_res_t init_ifxcfg_fsu(void)
{
    const ifx_fsu_cfg_t ifx_fsu_cfg =
    {
        .csa_oc_impact       = FSU_CTRL_CSAOCEN_ENABLED,
        .safe_state_on_fault = true,
    };

    ifx_fsu_startup_res_t res = ifx_fsu_init(FSU, &ifx_fsu_cfg);

     #ifndef NDEBUG
    /* Clear safe state manually to enable safe-state release in debug mode.
     *
     * Reason is that debug reset is only resetting core and not peripherals.
     * Consequently, FSU registers are not in reset state, which prevents the FSU driver
     * to perform self-test and consequently release from initial safe-state.
     * However, in debug mode this behavior is expected and can thus be mitigated
     * by a manual safe state release.
     */
    if(IFX_FSU_STARTUP_ALREADY_DONE == res)
    {
        ifx_fsu_error_status_clr_all(FSU);
        __DSB();

        /* Confirm that the fault flags cleared before requesting output release. */
        if (FSU->STS.reg == 0UL)
        {
            ifx_fsu_fail_safe_status_clr_all(FSU);
        }
    }
    #endif

    return res;
}

void ifx_SystemInit(void)
{
    uint32_t wdt_periods = 0;
    uint32_t wdt_base_period_ticks, wdp_eff, wdp_eff_ow_periods, wdp_eff_ow_remainder;

    init_ifxcfg_pmu();
    init_ifxcfg_scu();

    /* initializing WDT closes Long Open Window and starts first Normal Window */
    init_ifxcfg_wdt();

    /* setup SYSTICK period to match wdt base period of 320.000 / f_MCLK = 16 ms */
    #define IFX_WDT_BASEPERIOD_MS 16U
    #define IFX_WDT_US_TO_MS_FACTOR 1000U
    wdt_base_period_ticks = (ifx_scu_cpu_clk_get(SCU, OSC) * IFX_WDT_BASEPERIOD_MS) / IFX_WDT_US_TO_MS_FACTOR - 1UL;
    SysTick->LOAD = wdt_base_period_ticks;
    SysTick->VAL  = 0UL;
    SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_ENABLE_Msk;

    /* Prepare busy waiting with SYSTICK for reaching WDT effective open window obeying 15 % MCLK tolerance:
     *
     * |--- T_NW =  PMU->WDCTRL.bit.WDP * IFX_WDT_BASEPERIOD_MS ---|
     * |------------ 50% ------------|------------ 50% ------------|
     * |------- CLOSED WINDOW -------|-------- OPEN WINDOW --------|
     * |------------------------|7.5%|7.5%| EFF.OPEN WINDOW | 15%  |
     *
     * Effective open window = T_NW * (1- TOL)/2; refer to UM
     *                       = 0.575 * T_NW; with TOL = 15 %
     *                       = 13/20 * T_NW; fixed point emulation
     *                       = 13/20 * PMU->WDCTRL.bit.WDP * IFX_WDT_BASEPERIOD_MS
     *
     * Waiting is split in two parts:
     * 1. wdp_eff_ow_periods: whole WDT base periods (WDP) by counting SYSTICK overflows
     * 2. wdp_eff_ow_remainder: remainder of WDT base period by checking SYSTICK value register
     */
    wdp_eff = PMU->WDCTRL.bit.WDP;
    /* catch special case WDP == 0 in WDCTRL register */
    if (0 == wdp_eff)
    {
        wdp_eff = 1;
    }
    /* fix point constants for accurate calculation of effective open window */
    #define IFX_WDT_OW_NUM 13U
    #define IFX_WDT_OW_DENOM 20U
    wdp_eff              = wdp_eff * IFX_WDT_OW_NUM;
    wdp_eff_ow_periods   = wdp_eff / IFX_WDT_OW_DENOM;
    wdp_eff_ow_remainder = wdp_eff % IFX_WDT_OW_DENOM;
    wdp_eff_ow_remainder = wdt_base_period_ticks - (wdt_base_period_ticks * wdp_eff_ow_remainder)
                                                   / IFX_WDT_OW_DENOM;

    /* wait until start of effective open window is reached */
    while (wdt_periods < wdp_eff_ow_periods
           || SysTick->VAL >= wdp_eff_ow_remainder)
    {
        /* check for systick roll-over */
        if (0U != (SysTick->CTRL & SysTick_CTRL_COUNTFLAG_Msk))
        {
            wdt_periods++;
            /* COUNTFLAG is reset to 0 by hardware after reading CTRL register */
        }
    }

    /* stop SYSTICK to give application full control */
    SysTick->CTRL = SysTick->CTRL & ~SysTick_CTRL_ENABLE_Msk;

    /* service wdt in Normal Window to release WDFAIL as prerequisite for FSU init */
    ifx_wdt_service(PMU);

    init_ifxcfg_fsu();

    /* Application needs to ensure that the effective normal open window time did
     * pass before next WDT service.
     */
}

__STATIC_INLINE void init_ifxcfg_pmu(void)
{
    const ifx_pmu_cfg_t pmu_cfg =
    {
        .wakefiltctrl.bit.IO       = PMU_WAKEFILTCTRL_IO_FILT_0,
        .wakefiltctrl.bit.MON      = PMU_WAKEFILTCTRL_MON_FILT_0,
        .iowakectrl0.bit.RI        = PMU_IOWAKECTRL_RI_ENABLED,
        .iowakectrl0.bit.FA        = PMU_IOWAKECTRL_FA_ENABLED,
        .iowakectrl0.bit.INP       = PMU_IOWAKECTRL_INP_IOWAKE0,
        .iowakectrl0.bit.CYC       = PMU_IOWAKECTRL_CYC_DISABLED,
        .iowakectrl1.bit.RI        = PMU_IOWAKECTRL_RI_ENABLED,
        .iowakectrl1.bit.FA        = PMU_IOWAKECTRL_FA_ENABLED,
        .iowakectrl1.bit.INP       = PMU_IOWAKECTRL_INP_IOWAKE0,
        .iowakectrl1.bit.CYC       = PMU_IOWAKECTRL_CYC_DISABLED,
        .wakectrl.bit.EXT0         = PMU_WAKECTRL_EXT_ENABLED,
        .wakectrl.bit.IO0          = PMU_WAKECTRL_IO_DISABLED,
        .wakectrl.bit.IO1          = PMU_WAKECTRL_IO_DISABLED,
        .wakectrl.bit.MON0         = PMU_WAKECTRL_MON_DISABLED,
        .wakectrl.bit.VDD5VUVWARN  = PMU_WAKECTRL_VDD5VUVWARN_DISABLED,
        .wakectrl.bit.VDD5VOV      = PMU_WAKECTRL_VDD5VOV_DISABLED,
        .wakectrl.bit.VDD1V5OV     = PMU_WAKECTRL_VDD1V5OV_DISABLED,
        .sysclkmonctrl.bit.EN      = PMU_SYSCLKMONCTRL_EN_ENABLE,
        .sysclkmonctrl.bit.CMPLO   = PMU_SYSCLKMONCTRL_CMPLO_CMPLO_60,
        .sysclkmonctrl.bit.CMPUP   = PMU_SYSCLKMONCTRL_CMPUP_CMPUP_166,
        .rstctrl.reg               = PMU_RSTCTRL_TFB_TFB_7,
        .rstcfg.reg                = PMU_RSTCFG_RSTPINEN_DISABLED,
        .cycctrl.bit.MODE          = PMU_CYCCTRL_MODE_CYCLIC_DISABLE_0,
        .cycctrl.bit.CYCONTIME     = PMU_CYCCTRL_CYCONTIME_ON_0,
        .cycctrl.bit.CYCWAKEM03    = PMU_CYCCTRL_CYCWAKEM03_MANT_8,
        .cycctrl.bit.CYCWAKEE01    = PMU_CYCCTRL_CYCWAKEE01_EXP_3,
        .vsnsctrl.bit.ON           = PMU_VSNSCTRL_ON_DISABLED,
        .vsnsctrl.bit.CYCEN        = PMU_VSNSCTRL_CYCEN_DISABLED,
        .intr_cfg.vdd5v_ov         = false,
        .intr_cfg.vdd1v5_ov        = false,
        .intr_cfg.vdd1v5_nvm_ov    = false,
        .intr_cfg.vdd5v_uvwarn     = false,
        .intr_cfg.vdd5v_ilim       = false,
        .intr_cfg.vdd5v_snsilim    = false
    };

    /* Disable peripheral interrupts first to prevent
    * new requests after NVIC disable and pending clear.*/
    PMU->VDD5VIEN.reg = IFX_PMU_VDD5VIEN_RESET;
    PMU->VDD1V5IEN.reg = IFX_PMU_VDD1V5IEN_RESET;
    PMU->VDD1V5NVMIEN.reg = IFX_PMU_VDD1V5NVMIEN_RESET;
    PMU->VDD5VISC.reg = IFX_PMU_VDD5VISC_CLR;
    PMU->VDD1V5ISC.reg = IFX_PMU_VDD1V5ISC_CLR;
    PMU->VDD1V5NVMISC.reg = IFX_PMU_VDD1V5NVMISC_CLR;
    NVIC_DisableIRQ(PMU_INP0_IRQn);
    NVIC_ClearPendingIRQ(PMU_INP0_IRQn);

    ifx_pmu_init(PMU, &pmu_cfg);

    NVIC_SetPriority(PMU_INP0_IRQn, 0);
        
}

__STATIC_INLINE void init_ifxcfg_scu(void)
{
    const ifx_scu_cfg_t scu_cfg =
    {
        .sys0.clk_sel   = SCU_CLKSEL_SYS0_CLKSRC0,
        .clkout.sel     = SCU_CLKSEL_CLKOUT_CLKSRC0,
        .clkout.en      = SCU_CLKEN_CLKOUT_DISABLED,
        .clkout.div     = SCU_CLKCTRL_CLKOUTDIV_DIV1,
        .clkout.div2    = SCU_CLKCTRL_CLKOUTDIV2_DIV1,
        .cpu_clk_div    = SCU_CLKCTRL_CPUDIV_DIV1,
        .filt_clk_div   = SCU_CLKCTRL_FILTDIV_DIV20,
        .systck_div     = SCU_SYSTCKCTRL_SYSTCKDIV_40,
        .nmi_en         = SCU_NMIEN_NVMCLKRATIO_DISABLED,
        .ram_bist_en    = SCU_RAMBISTCFG_EN_DISABLED,
        .osc.bit.PDIV   = OSC_FCLKDIV_PDIV_PDIV1,
        .osc.bit.QDIV   = OSC_FCLKDIV_QDIV_QDIV1,
        .osc.bit.EN     = OSC_FCLKDIV_EN_DISABLED,
    };

    ifx_cpudiv_set(scu_cfg.cpu_clk_div);
    ifx_scu_init(SCU, OSC, &scu_cfg);
}

__STATIC_INLINE void init_ifxcfg_wdt(void)
{
    ifx_pmu_wdctrl_t wdt_cfg =
    {
        .bit.WDP = PMU_WDCTRL_WDP_WP_63,
        .bit.SOW = PMU_WDCTRL_SOW_SOW1,
    };

    ifx_wdt_init(PMU, &wdt_cfg);
}
void init_ifxcfg_system(void)
{
    /* Note: init of PMU, SCU, WDT, FSU already performed during SystemInit() */

    SystemCoreClockUpdate();
}
