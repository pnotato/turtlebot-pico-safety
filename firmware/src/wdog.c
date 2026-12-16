#include "wdog.h"

#include "hardware/regs/addressmap.h"
#include "hardware/regs/watchdog.h"
#include "hardware/regs/psm.h"
#include "hardware/regs/ticks.h"
#include "reg.h"

#define WDOG_MAGIC      0xB1ACB0C5u
#define CLK_REF_MHZ     12u

static uint32_t s_load_us;

bool wdog_caused_reboot(void)
{
    bool timer = (REG(WATCHDOG_BASE, WATCHDOG_REASON_OFFSET) & WATCHDOG_REASON_TIMER_BITS) != 0;
    bool ours = REG(WATCHDOG_BASE, WATCHDOG_SCRATCH0_OFFSET) == WDOG_MAGIC;
    REG(WATCHDOG_BASE, WATCHDOG_SCRATCH0_OFFSET) = 0;
    return timer && ours;
}

void wdog_start(uint32_t timeout_ms)
{

    REG_CLR(WATCHDOG_BASE, WATCHDOG_CTRL_OFFSET) = WATCHDOG_CTRL_ENABLE_BITS;

    REG(PSM_BASE, PSM_WDSEL_OFFSET) = PSM_WDSEL_BITS & ~(PSM_WDSEL_ROSC_BITS | PSM_WDSEL_XOSC_BITS);

    REG_SET(WATCHDOG_BASE, WATCHDOG_CTRL_OFFSET) =
        WATCHDOG_CTRL_PAUSE_DBG0_BITS | WATCHDOG_CTRL_PAUSE_DBG1_BITS | WATCHDOG_CTRL_PAUSE_JTAG_BITS;

    if (!(REG(TICKS_BASE, TICKS_WATCHDOG_CTRL_OFFSET) & TICKS_WATCHDOG_CTRL_RUNNING_BITS)) {
        REG(TICKS_BASE, TICKS_WATCHDOG_CYCLES_OFFSET) = CLK_REF_MHZ;
        REG(TICKS_BASE, TICKS_WATCHDOG_CTRL_OFFSET) = TICKS_WATCHDOG_CTRL_ENABLE_BITS;
    }

    uint32_t us = timeout_ms * 1000u;
    if (us > WATCHDOG_LOAD_BITS) us = WATCHDOG_LOAD_BITS;
    s_load_us = us;
    REG(WATCHDOG_BASE, WATCHDOG_SCRATCH0_OFFSET) = WDOG_MAGIC;
    REG(WATCHDOG_BASE, WATCHDOG_LOAD_OFFSET) = s_load_us;
    REG_SET(WATCHDOG_BASE, WATCHDOG_CTRL_OFFSET) = WATCHDOG_CTRL_ENABLE_BITS;
}

void wdog_feed(void)
{
    REG(WATCHDOG_BASE, WATCHDOG_LOAD_OFFSET) = s_load_us;
}
