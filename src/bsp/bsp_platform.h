#pragma once
// 项目侧平台适配：LSI 校准定时器迁移与 BLE Flash 恢复处理；不修改 SDK 源码。
void bsp_platform_init(void);
// RAM entry for IRQs above Flash SVC: suspend writes, enable XIP, dispatch and restore.
void bsp_platform_flash_irq(void (*handler)(void));
