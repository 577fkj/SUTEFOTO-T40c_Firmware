#pragma once
#include "flash_layout.h"
// 应用配置：SDK_* 配置宏（由 SDK 的 soc/sdk_config.h 包含）、版本串、任务参数、时间常数与阈值。只放宏。

// ---- SDK 配置：取值来自原固件（TODO.md §7 U1、U12），未列出的用 soc/sdk_default_config.h 的默认值 ----
#define SDK_HCLK_MHZ            (64)    // systick_start 0x18049C64：SysTick LOAD = 63999（字面量 0x18049C7C），1 ms 一次 ⇒ 64 MHz
#define SDK_PCLK_DIV            1       // PCLK = HCLK（同 SDK 默认值）：pd_uart_config 0x1804B114 的波特率分频 556 = 64 MHz / 115200，rco_freq_counting_config 0x18048064 写 GPTIMB PSC = 63
#define SDK_DEEP_SLEEP_ENABLE   1       // get_deep_sleep_enable 0x18043A94 返回 1
#define SDK_MAX_PROFILE_NUM     2       // SDK 默认值是 1。stack_var_ptr_init 0x18049A6C 给 max_profile_num（0x5FA）写 2；prf_buf 0x1C64 占 40 字节 = 2 × 20
#define DEBUG_MODE              0       // 原固件 RAM 代码 0xE68–0xE82：SCB->SCR |= 4 后写 PMU_WKUP 的睡眠级别，是 sleep.c 里 sleep_mode_set 在 DEBUG_MODE == 0 时的分支（TODO.md §7 U12）

// ---- 版本 ----
#define APP_VERSION_STR         "40C_V2.3"

// ---- 任务：栈深度单位是字，优先级为 FreeRTOS 优先级（main 0x18045AAC 的 xTaskCreate 参数，右边是装入该值的指令地址）----
#define TASK_PD_UART_STACK      200     // 0x18045AF4
#define TASK_PD_UART_PRIO       3       // 0x18045AF8（同一个寄存器，0x18045ADA 装入）
#define TASK_UI_STACK           400     // 0x18045B06 + 0x18045B0C：255 + 145
#define TASK_UI_PRIO            2       // 0x18045B02
#define TASK_WDT_IDLE_STACK     200     // 0x18045B20
#define TASK_WDT_IDLE_PRIO      2       // 0x18045B24（同一个寄存器，0x18045B02 装入）
#define TASK_FX_STACK           200     // 0x18045B34
#define TASK_FX_PRIO            3       // 高于 UI；禁用时间片时仍能在 LCD 绘制期间推进灯光。
#define TASK_NAME_COMMON        "get sensor data"   // 应用任务沿用同名：字面量 0x18045B6C
#define FX_TASK_IDLE_TICKS      1U     // fx_task 0x18048978：100 Hz RTOS 拍，不是毫秒
#define FX_TASK_FRAME_TICKS     1U      // 0x180489E4
#define FX_TASK_ROUND_TICKS     1U     // 0x18048A22

// ---- 看门狗 ----
#define IWDG_LOAD_VALUE         0x50000 // main 0x18045AD0：HAL_IWDG_Init(5 << 16)。计数时钟 LSI 32768 Hz ⇒ 溢出周期 10 s（算法见官方 sdk/peripheral/wdg.md）

// ---- 灯光参数的范围与默认值（文档 §5.1）----
// 上下限是 key_event_handle 0x18043F7C 调 param_inc* / param_dec* 时传入的值；默认值是 light_param_default 0x180452AC 写入的值。
#define LIGHT_BRI_MAX           100     // app_power_on 0x1803F0E2 写入 g_bri_max；下限 0
#define LIGHT_LIMIT_BRI_MAX     25      // 静音模式（g_limit_mode 非 0）下亮度与 R/G/B/W/C 的上限：ble_cmd_set_handle 0x1803DB38 等 8 处（cmp #25）
#define LIGHT_LIMIT_CHANNEL_INITIAL_MAX 10 // key_event_handle 0x18044144：开启静音时通道按 32 位有符号 >10 钳到 10
#define LIGHT_BRI_DEFAULT       5       // 0x180452C6
#define LIGHT_CCT_MIN           2800    // 0x18044538：175 << 4。param_inc_wrap 0x1804716C 等也用它判断调的是不是色温
#define LIGHT_CCT_MAX           10000   // 字面量 0x180446A4
#define LIGHT_CCT_STEP          100     // 色温每格 100 K：param_inc_wrap 0x18047174
#define LIGHT_CCT_DEFAULT       5600    // 0x180452AC：175 << 5
#define LIGHT_GM_MIN            (-10)   // 0x1804454A
#define LIGHT_GM_MAX            10      // 0x1804454C；默认 0
#define LIGHT_HUE_MAX           359     // 0x18044572：255 + 104；下限 0
#define LIGHT_HUE_DEFAULT       300     // 0x180452BA：255 + 45
#define LIGHT_SAT_MAX           100     // 0x18044584；下限 0
#define LIGHT_SAT_DEFAULT       100     // 0x180452BE
#define LIGHT_FX_INDEX_MAX      35      // 0x180445A8；下限 0，默认 0
#define LIGHT_FX_SPEED_MIN      1       // 0x180445B4
#define LIGHT_FX_SPEED_MAX      10      // 0x180445B6
#define LIGHT_FX_SPEED_DEFAULT  10      // 0x180452D6

// ---- 温度与风扇（文档 §5.7）----
#define TEMP_ICON_YELLOW_C      70      // ntc_temp_update 0x18047058：温度图标 <70 ℃ 白，≥70 ℃ 黄
#define TEMP_ICON_RED_C         75      // 0x18047060：≥75 ℃ 红
#define TEMP_ICON_HIDE_C        83      // 0x1804706A：≥83 ℃ 不画
#define FAN_TEMP_MIN_C          40      // fan_duty_from_temp 0x18041892：低于 40 ℃ 按 40 ℃ 算
#define FAN_TEMP_BAND1_C        72      // 0x1804189A：≤72 ℃ 用斜率 1
#define FAN_TEMP_BAND2_C        75      // 0x180418AE：73–75 ℃ 用斜率 2
#define FAN_TEMP_BAND3_C        85      // 0x180418BE：76–85 ℃ 用斜率 3
#define FAN_DUTY_BASE           0.15    // 字面量 0x180418E0（double）：40 ℃ 时的占空比
#define FAN_DUTY_SLOPE1         0.0155  // 字面量 0x180418E8：每 ℃ 增加的占空比
#define FAN_DUTY_SLOPE2         0.0165  // 字面量 0x180418F0
#define FAN_DUTY_SLOPE3         0.0175  // 字面量 0x180418F8
#define NTC_TEMP_POINTS         86      // ntc_temp_update 0x18047046：查表循环的上限，查得的温度是 0…84 ℃
#define NTC_COMP_RAW_MIN        2070    // adc_ntc_raw_clamped 字面量 0x18043A50（0x816）：低温补偿用的 NTC 原始值的下限
#define NTC_COMP_COEF_INITIAL   0.1f    // 原 flash 0x18034DC4 / RAM 0x1448：float 位型 0x3DCCCCCD
#define FAN_OFF_POWER_MAX_W     21      // pwm_channel_write 0x18048B54：signed 功率比较
#define FAN_OFF_TEMP_LIMIT_C    45      // 0x18048B5A：温度 <45 ℃
#define FAN_CHARGE_COUNTS       387.6f  // 字面量 0x18048CD0：float 位型 0x43C1CCCD，直接 PWM 计数

// ---- 开机画面：毫秒延时 ----
#define UI_BOOT_STEP_MS         100     // ui_refresh 0x1803DDF4 / 0x1803DE12 / 2E / 48 / 60
#define UI_BOOT_HOLD_MS         800     // 0x1803DE7C–80：25 << 5

// ---- 按键与编码器（文档 §6）----
#define KEY_CLICK_MIN_MS        50      // key_scan_one 0x18041702：松开时按住的时长 > 50 ms 才报单击
#define KEY_CLICK_MAX_MS        300     // 0x180416A8–0x180416AE（255 + 45）：松开时按住的时长 > 300 ms 报「长按后松开」
#define KEY_LONG_MS             1500    // 持续按住达到 1500 ms 时仅报一次长按，松开后重新计时
#define KEY_ENCODER_GUARD_MS    150U    // 按键按下、松开前后屏蔽编码器，吸收机械联动与释放抖动
#define ENC_A_DEBOUNCE_MS       5       // io_exti_callback 0x18044DAA：编码器 A 距上一次处理过的边沿不足 5 ms 的中断丢弃
#define ENC_A_FAST_MS           20      // 0x18044DFA：编码器 A 相邻两步的间隔 < 20 ms 时倍率是 ENC_FAST_MULT
#define ENC_B_FAST_MS           15      // 0x18044EC4：编码器 B 相邻两步的间隔 < 15 ms 时倍率是 ENC_FAST_MULT
#define ENC_FAST_MULT           10      // 0x18044DFE / 0x18044EC8：快转时每步的倍率，慢转是 1

// ---- 蓝牙（文档 §4.1、§4.2）----
#define BLE_ADV_INTERVAL        0xA0    // 广播间隔的下限与上限，单位 0.625 ms（= 100 ms）：广播参数 0x1804CE04 的 +6、+8
#define BLE_MTU_DEFAULT         43      // ble_mtu 的初值（.data 镜像 0x18034A88）与断开后的值（gap_manager_callback 0x1804311A）
#define BLE_PKT_SIZE            251     // MTU 交换后 gap_manager_set_pkt_size 的参数：字面量 0x1804CDE4
#define BLE_UART_MAX_LEN        244     // FFE1 特征值的最大长度（属性表 0x1804CDD8）与每片通知的上限（0x180457FE）
#define BLE_UART_TX_BUF_SIZE    1024    // FFE1 发送缓冲的字节数：ble_tx_enqueue 0x1803A382（1 << 10）
#define BLE_UART_TX_PERIOD_MS   20      // 分片通知定时器的周期：dev_manager_callback 0x18042010、ls_uart_server_timer_cb 0x18045844
#define BLE_BATT_PERIOD_MS      1000    // 电量上报定时器的周期：gap_manager_callback 0x18043104（125 << 3）、update_batt_timer_cb 0x1804B258
#define BLE_BATT_LEVEL          100     // 上报的电量，固定值：update_batt_timer_cb 0x1804B258

// ---- OTA（文档 §4.4、§1；原固件 ota/ota_server.c）----
#define OTA_FLASH_BASE          FW_FLASH_BASE
#define OTA_APP_BASE            FW_APP_BASE
#define OTA_IMAGE_MAX_SIZE      FW_APP_SIZE
#define OTA_START_TIMEOUT_MS    10000       // 接收中这么久没有收到 OTA 包就判超时：ota_start_timeout 0x18046C48
#define OTA_DONE_TIMEOUT_MS     6000        // 超时或完成之后到复位的倒计时：ota_done_timeout 0x18046B94、ota_countdown_sec 0x18046C10
#define OTA_KEY_HOLD_MS         1500        // OTA 中重新按住电源键的最短退出时长。
#define OTA_TASK_PERIOD_TICKS   10          // ota_task 每轮 vTaskDelay 的拍数（= 100 ms）：ota_task 0x180420E0
#define OTA_ENTER_MIN_MV        6600.0f     // APP 同步常驻 Recovery 时的供电阈值（mV）。
#define OTA_RESET_CODE          0xBDBDBDBDu // 结束时 platform_reset 的参数：ota_finish_reset 0x18046CA0（SDK 1.1.0 的 platform.h 里这个值叫 RESET_OTA_FAILED）

// ---- 电源与电池（P11；以原函数/asm为准，阈值单位按宏名，拍数不是毫秒）----
#define BATT_SAMPLE_COUNT             7       // battery_sample_push 0x1804B278，最近7次采样
// 单任务合并原厂两条链路：ui_task 每 100 ms 主动喂模式命令帧 + pd_uart_task 每轮
// 复位 UART 状态机。100 Hz RTOS 拍下 10 拍 = 100 ms，一问一答一个循环。
// 不能用 30 拍：发帧与收帧解耦后，心跳必须保持原厂 100 ms 节奏，否则电源板
// 从机的 PD 协商/充电限流维持不住，表现为实际不充电、功率 0 W。
#define PD_TASK_PERIOD_TICKS          10u     // 单任务 100 ms 事务：发帧，50 ms 后收帧，再等待 50 ms
#define PD_VALID_FRAME_TIMEOUT_MS     800u    // 超过此时间的完整帧不再用于输入/输出判定
#define PD_BUS_CONNECTED_MIN_MV       4352u   // 首次连接沿用原母线高字节 >0x10 的下限，排除唤醒残压
#define PD_BUS_HOLD_MIN_MV            2000u   // 仅已确认连接时容忍约 2.4 V 的协商低谷
#define PD_CHARGE_ACTIVE_MIN_W        0.5f    // 仅充电器连接但功率接近 0 时不切充电电量曲线
#define PD_EXTERNAL_DISCONNECT_ROUNDS 3u      // 连接与断连均做 3 轮去抖
#define PD_BUS_EXTERNAL_HIGH_BYTE     0x10u   // 输出有效与旧诊断兼容使用；输入连接改用 mV 阈值
#define PD_IN_CURRENT_MIN_BUS_MV      4865u   // pd_uart_build_in_frame 0x1803C450
#define PD_IN_CURRENT_MID_BUS_MV      16000u  // 同上，第一带上界
#define PD_IN_CURRENT_HIGH_BUS_MV     21000u  // 同上，第二带上界
#define PD_IN_CURRENT_TOP_BUS_MV      23000u  // 同上，第三带严格大于；中间留旧限流
#define PD_IN_CURRENT_DEFAULT_MA      1600u   // 同上，仅有效电压带内status!=0x11
#define PD_IN_CURRENT_LOW_LIMIT_MA    3000u   // 同上，5/9/15V档上限
#define PD_IN_CURRENT_MID_AVAIL_MA    2200u   // 同上，20V档比较值
#define PD_IN_CURRENT_MID_LIMIT_MA    2100u   // 同上，超比较值时的实际限流
#define PD_IN_CURRENT_TOP_AVAIL_MA    1500u   // 同上，24V档比较值
#define PD_IN_CURRENT_TOP_LIMIT_MA    1480u   // 同上，超比较值时的实际限流
#define PD_OUT_CURRENT_FIELD_BUS_MV   10000u  // pd_uart_build_out_frame 0x1803F150：切换RX电流字段
#define PD_OUT_VOLTAGE_LIMIT_MV       12000u  // pd_uart_send_frame 0x1803A31C：TX[5..6]
#define PD_OUT_BRIGHTNESS_LOW_PCT     35      // pd_uart_build_out_frame 0x1803F150：档位边界
#define PD_OUT_BRIGHTNESS_MID_PCT     65      // 同上；档位码40/27/15/8是协议字节，不是可调阈值
#define BATT_VALID_MIN_MV             5001    // battery_power_manage字面量0x180437C4
#define BATT_VALID_END_MV             8600    // 0x180437C8=3599，(unsigned)(V-5001)<3599，含8599
#define BATT_FULL_MIN_MV              8301    // 0x1804350C，(unsigned)(V-8301)<299
#define BATT_FULL_POWER_BRI_W         0.4     // 0x18043526：先乘0.4再乘0.94（double），不能合并成0.376f
#define BATT_FULL_POWER_EFFICIENCY    0.94    // 0x1804352E
#define BATT_FULL_POWER_BASE_W        3.0     // 0x18043536
#define BATT_CHG_BAR1_MV              7050    // 0x180437D4，充电严格>
#define BATT_CHG_BAR2_MV              7400    // 0x180437D0，充电严格>；放电顶部带从7401起
#define BATT_CHG_BAR3_MV              8170    // 0x180437CC，充电严格>
#define BATT_DIS_BAR1_MV              6300    // 0x180437DC，放电>=且旧迟滞非0
#define BATT_DIS_BAR2_MV              6900    // 0x18043672：7050-150，放电严格>且旧迟滞>=2
#define BATT_LOWBUS_CURVE_MIN_MV      4501    // battery_curve_charge 0x18044A74
#define BATT_LOWBUS_CURVE_END_MV      6000    // 0x18044B44=1499，(unsigned)(bus-4501)<1499
#define BATT_ON_FILTER_NEW            0.1f    // battery_percent_estimate 0x18042CA4
#define BATT_ON_FILTER_OLD            0.9f    // 同上，asm两个float乘积再相加
#define BATT_OFF_FILTER_NEW           0.05f   // battery_percent_estimate_chg 0x18042B60
#define BATT_OFF_FILTER_OLD           0.95f   // 0x18042B56
#define BATT_ON_DIS_COMP_V            0.3f    // 0x18042CA4，亮度补偿，单位V
#define BATT_ON_CHG_COMP_V            0.2f    // 同上
#define BATT_INTERNAL_RESISTANCE_OHM  0.043f  // 0x18042B72，电流A乘此值得V
#define BATT_CHARGE_SEED_DIFF_PCT     80.0f   // 0x18042B32，首次加载记录纠偏
#define BATT_DIRECTION_HOLD_PCT       0.5f    // 0x18042AEC，方向切换后等待范围
#define BATT_ESTIMATE_STEP_PCT        1.0f    // 0x18042C06，每轮正负最多1%
#define BATT_ESTIMATE_MAX_PCT         100.0f  // 0x18042C2A
#define BATT_CHARGE_ESTIMATE_CAP_PCT  99.0f   // 0x18042CA0，达到100改成99
#define BATT_COMPLETE_POWER1_W        11.0f   // 0x180437E0
#define BATT_COMPLETE_VOLTAGE1_MV     8370    // 0x18043736：8170+200
#define BATT_COMPLETE_PERCENT1        98.0f   // 0x180437E4=0x42C40000
#define BATT_COMPLETE_POWER2_W        6.0f    // 0x180439CC=0x40C00000，不是7W
#define BATT_COMPLETE_VOLTAGE2_MV     8200    // 0x180439D0
#define BATT_COMPLETE_PERCENT2        85.0f   // 0x180439D4=0x42AA0000
#define BATT_COMPLETE_COUNT           10u     // 0x1804374E，连续超过10轮满足充满条件
#define BATT_LOW_SHUTDOWN_MIN_MV      5001u   // ui_refresh 0x1803DDC0，(unsigned)(V-5001)<799
#define BATT_LOW_SHUTDOWN_END_MV      5800u   // 同上，5800排除
#define BATT_LOW_SHUTDOWN_ROUNDS      10      // 同上，连续>10轮
#define POWER_IDLE_MAX_W              0.04f   // P12 HAL_TIM_PeriodElapsedCallback 0x1803BF0C
#define POWER_IDLE_SHUTDOWN_TICKS     10      // P11 0x18043446，BSTIM低功率计数>10走收尾
#define POWER_OFF_DISPLAY_MS          5000U   // 关机短按电源键后的电量信息显示时长
#define POWER_DISPLAY_MAX_W           50      // power_calc_watts 0x1803DD14，整数功率<50才刷新
#define POWER_DISPLAY_BRI_THRESHOLD   65      // ui_show_inout_power 0x18049496 / 0x180494BE：亮度严格 >65
#define POWER_DISPLAY_COMPACT_MIN_W   10      // 0x180494CA：signed 功率 <10 W 用完整格式

// ---- P12 任务与 BSTIM 编排：RTOS 拍为 10 ms，BSTIM 拍约 0.492 s；APP 毫秒计时含睡眠补偿 ----
#define UI_QUEUE_LENGTH               20U     // ui_task 0x180452E4：20 项，每项 sizeof(app_event_t)=20 字节
#define UI_QUEUE_WAIT_TICKS           2U     // ui_task 0x180452E4：xQueueReceive 等待最多 500 ms
#define UI_TASK_PERIOD_TICKS          2U     // UI 轮末延时；灯光渐变由更高优先级的 FX 任务独立推进。
#define LIGHT_PWM_RAMP_MS             200U   // 目标变化后从当前占空比线性过渡，避免 50% 跳变
#define WDT_IDLE_TASK_PERIOD_TICKS     1U    // 10 ms 扫描一次，避免漏掉 50–100 ms 的短按
#define UI_WAKE_INTERVAL_MS           500     // wdt_idle_task 0x18045738：有符号 elapsed 严格大于此值才投 WAKE
#define LIGHT_SAVE_DELAY_MS           3000    // wdt_idle_task 0x18045738：有符号 elapsed 严格大于此值且 save_flag==2
#define BOOT_UNLOCK_ROTATIONS         3        // 开机解锁需累计的有效旋转格数（每格两次相位变化），防误触；原版为 1
#define BOOT_UNLOCK_TIMEOUT_MS        5000U
#define BOOT_UNLOCK_TIMEOUT_TICKS     10       // HAL_TIM_PeriodElapsedCallback 0x1803C04C：第 7 个 BSTIM 拍超时
#define POWER_IDLE_INPUT_RESET_TICKS  13      // HAL_TIM_PeriodElapsedCallback 0x1803C078：低状态/低功率严格 >13 后重置
