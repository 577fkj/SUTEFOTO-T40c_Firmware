#include "bsp_boot.h"
#include "platform.h"
#include "le501x.h"
#include "reg_syscfg.h"

bool bsp_boot_watchdog_reset(void)
{
    return (get_reset_source() & (SYSCFG_IWDT_RSTF_MASK | SYSCFG_WWDT_RSTF_MASK)) != 0;
}

__attribute__((naked, noreturn)) static void enter_image(uint32_t stack __attribute__((unused)),
                                                       uint32_t reset __attribute__((unused)))
{
    // FreeRTOS tasks use PSP; reset entry must use the target MSP in privileged thread mode.
    __asm volatile("dsb\n msr msp, r0\n movs r2, #0\n msr control, r2\n isb\n cpsie i\n bx r1");
}

static void jump_to_image(uint32_t address)
{
    const uint32_t *vectors = (const uint32_t *)address;
    __disable_irq();
    SysTick->CTRL = 0;
    NVIC->ICER[0] = 0xffffffffu;
    NVIC->ICPR[0] = 0xffffffffu;
    SCB->ICSR = (1u << 25) | (1u << 27);
    enter_image(vectors[0], vectors[1]);
}

void bsp_boot_jump_app(void)
{
    jump_to_image(FW_APP_BASE);
}

bool bsp_boot_jump_recovery(void)
{
    if (!bsp_boot_recovery_valid(FW_RECOVERY_BASE)) return false;
    jump_to_image(FW_RECOVERY_BASE);
    return true;
}
