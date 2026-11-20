// 电源板帧内容及字段解码；纯构造只改13字节缓冲，发送包装复用P3 pd_link。
#pragma once
#include <stdint.h>
#include "config/board_config.h"
#include "app/light/light_param.h"

typedef struct {
    uint16_t battery_mv;     // 原word_1110，RX[8..9]，mV
    uint16_t battery_ma;     // 原word_1112，RX[10..11]，mA
    uint16_t battery_raw_mv; // 原word_1114，同battery_mv；P10在刷新入口缓存
    uint16_t bus_mv;         // 原word_1116，RX[2..3]，mV
    uint16_t bus_ma;         // 原word_1118，输入RX[4..5]；输出V<10000用[4..5]，其余[6..7]
} pd_measurements_t;
extern pd_measurements_t pd_measurements; // UI 消费完整快照时更新，初值全0。
extern int32_t g_power_w;                 // power_mgr.c定义（保留P5既有归属），原0x13FC，初值0，瓦数向零截断的整数

// 完整合法帧发布后供 UI/诊断读取；返回累计合法帧数，0 表示尚无帧。
// age_ms 是最近合法帧年龄，尚无合法帧时为 UINT32_MAX；任务和中断均可调用。
uint32_t pd_uart_snapshot(uint8_t rx[PD_RX_FRAME_LEN], uint32_t *age_ms);
// 最近完整帧的状态；无帧或过期时返回 0，任务和中断均可调用。
uint8_t pd_uart_status(void);
// 只由 pd_link 的完整帧回调调用，发布原始帧，不发送 UART。
void pd_uart_on_frame(void);

// 0x1803C450/0x1803F150解码段：rx/out非NULL、rx有25字节，in_mode==1输入，其余输出。
// 字段按大端解码；不验证首尾，不改全局状态，无返回值。
void pd_uart_decode_frame(const uint8_t rx[PD_RX_FRAME_LEN], int in_mode, pd_measurements_t *out);
// 0x1803F288握手内容段：tx非NULL、有13字节，只写[1]=2、[2]=9；其余包括首尾不变，无返回值。
void pd_uart_build_handshake_frame(uint8_t tx[PD_TX_FRAME_LEN]);
// 0x1803C450/0x1803A31C输入内容段：rx/tx非NULL、长度25/13；只写[1]=45、[3]=2A、[4]=0、[11]=0及限流[9..10]（前两值为十六进制）。
// 限流仅在4865<=V<16000、16000<=V<21000、V>23000三带更新；带内status!=11（十六进制）取1600mA。
// status==11：第一带avail>3000取3000；第二带avail>2200取2100；第三带avail>1500取1480；否则取avail。
// 其它电压含21–23V/<4865不改旧限流，即使status!=11；未列字节沿用旧tx，无返回值。
void pd_uart_build_in_frame(const uint8_t rx[PD_RX_FRAME_LEN], uint8_t tx[PD_TX_FRAME_LEN]);
// 0x1803F150/0x1803A31C输出内容段：state/tx非NULL，只写[1]=19、[3]=0、[5..6]=12000、[11]=1、[4]=档位（19为十六进制）。
// power_on须恰为1，RGBCW取R/G/B/W/C最大值，其余取brightness（0–100%）。
// 未开机/强度0=>0x28；1–35=>0x1B；36–65=>0x0F；66–100=>0x08；未列字节不变，无返回值。
void pd_uart_build_out_frame(const light_state_t *state, uint8_t tx[PD_TX_FRAME_LEN]);
// 使用最近完整快照构造共享 pd_tx_frame 并发送；快照不存在或超过 800 ms 时按全零冷启动帧处理。
// 发送路径不修改 UI 消费的测量值。
uint8_t pd_uart_send_frame(void);
// 快照过期或 RX[14]==0 时先发握手，随后必发模式帧；仅供 pd_task 单任务调用。
void pd_uart_handshake(void);
// 从母线电压和电流更新整数与浮点瓦数。
void power_calc_watts(void);
