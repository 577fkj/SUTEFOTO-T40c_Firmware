// 断言处理：代替 SDK 的 module/debug/ls_dbg.c 参与链接（三个函数的声明在 SDK 的 ls_dbg.h / ls_dbg_asm.S）。
// 原固件的 ls_assert 与 SDK 1.1.0 的不同（TODO.md §7 U12），另两个与 SDK 相同、照抄。
#include <stdint.h>
#include "compile_flag.h"
#include "cpu.h"
#include "log.h"
#include "ls_dbg.h"
#include "platform.h"
#include "recovery/boot/bsp_boot.h"

#define ASSERT_RESET_CODE   0xDEAD  // 原固件 0x180457D8 处的常量

void stack_assert_c(uint32_t lvl, uint32_t param0, uint32_t param1, uint32_t lr);

// 原固件 ls_assert 0x180457C8：关中断后直接复位（SDK 1.1.0 的版本是关中断后死循环）。
// Flash journaling runs on the 4 KiB MSP, not a potentially exhausted task stack.
__attribute__((naked, noreturn)) void ls_assert(const char *expr __attribute__((unused)),
    const char *file __attribute__((unused)), int line __attribute__((unused)))
{
    __asm volatile(
        "cpsid i\n"
        "movs r0, #0\n"
        "msr control, r0\n"
        "isb\n"
        "bl bsp_boot_note_panic\n"
        "ldr r0, =0xDEAD\n"
        "bl platform_reset\n"
        "b .\n");
}

// 原固件 ls_ram_assert 0x00000744（RAM 代码）。
XIP_BANNED void ls_ram_assert(void)
{
    disable_global_irq();
    while (1);
}

// 原固件 stack_assert_c 0x180499CE：协议栈断言，只有错误级才停机；日志已整体编译掉。
void stack_assert_c(uint32_t lvl, uint32_t param0, uint32_t param1, uint32_t lr)
{
    (void)param0;
    (void)param1;
    (void)lr;
    if (lvl == LVL_ERROR) {
        disable_global_irq();
        while (1);
    }
}
