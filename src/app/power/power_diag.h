#pragma once

// 通过现有 FFE1 蓝牙串口上报充电诊断；仅在已连接且订阅通知时发送。
void power_diag_report(void);
