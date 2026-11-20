#pragma once
// 板级配置：全部引脚、外设实例与外设参数（分析文档 §2、§3）。改硬件只改这里。
// 取值全部照原固件。每个宏右边的注释写出处：分析文档章节，或原固件里写入该值的指令 / 字面量的地址。
// 引脚用数值写（编码 = port<<4 | num，与 SDK io_config.h 的 PAxx/PBxx/PCxx 相同），驱动层不需要 SDK 头文件；
// 右边是 SDK 名字的宏（LSGPTIMA、ADC_CHANNEL_8 …）只在 bsp/ 里展开。
// 原固件的定时器 / ADC / UART / SPI 句柄都是 .bss（0x150C–0x9D04）里的静态变量，初始化函数没写的字段保持 0；这些字段在这里也各有一个值为 0 的宏。
#include "app_config.h"     // SDK_HCLK_MHZ、SDK_PCLK_DIV

// ---- 时钟（文档 §1）----
#define BOARD_HCLK_HZ       (SDK_HCLK_MHZ * 1000000)        // 64 MHz：systick_start 0x18049C64 的 LOAD = 63999（字面量 0x18049C7C）
#define BOARD_PCLK_HZ       (BOARD_HCLK_HZ / SDK_PCLK_DIV)  // 64 MHz，定时器 / UART / SPI / ADC 的时钟：0x1804B114 的 UART 分频 556、0x18048064 的 GPTIMB PSC 63

// ---- 引脚（文档 §2）----
#define PIN_LCD_SCK         0x00    // PA00 SPI2_SCK：lcd_port_init 0x1803CEB6 spi2_clk_io_init(0)
#define PIN_LCD_MOSI        0x01    // PA01 SPI2_MOSI，单线只发：lcd_port_init 0x1803CEBC spi2_mosi_io_init(1)
#define PIN_NTC             0x04    // PA04 ADC 通道 8，NTC 温度：app_adc_init 0x1804116E adc12b_in8_io_init（引脚由通道固定）
#define PIN_FAN_PWM         0x05    // PA05 GPTIMB1_CH4：app_gpio_init 0x180453A2、app_pwm_gptimb_fan_init 0x1803A0EC
#define PIN_ENC_A_1         0x06    // PA06 编码器 A（事件 id 100）：app_gpio_init 0x1804538E encoder_io_init(6, 12)
#define PIN_ENC_A_2         0x0C    // PA12：同上的第 2 个参数
#define PIN_ENC_B_1         0x09    // PA09 编码器 B（事件 id 101）：app_gpio_init 0x18045386 encoder_io_init(9, 7)
#define PIN_ENC_B_2         0x07    // PA07：同上的第 2 个参数
#define PIN_KEY_MODE        0x08    // PA08 按键（事件 id 8）：app_gpio_init 0x18045396、key_scan 0x18041734
#define PIN_KEY_POWER       0x0B    // PA11 按键（事件 id 11）：app_gpio_init 0x1804539C、key_scan 0x1804172A
#define PIN_LCD_BL          0x0A    // PA10 LCD 背光，高 = 亮：lcd_port_init 0x1803CEA8
#define PIN_PD_UART_RX      0x0D    // PA13 UART1_RXD：pd_uart_config 0x1804B0FE uart1_io_init(16, 13) 的第 2 个参数
#define PIN_PD_UART_TX      0x10    // PB00 UART1_TXD：pd_uart_config 0x1804B100，同上的第 1 个参数
#define PIN_LED_CW          0x0E    // PA14 GPTIMC1_CH1，冷白：app_pwm_gptimc_init 0x1803A070
#define PIN_LED_WW          0x0F    // PA15 GPTIMC1_CH2，暖白：app_pwm_gptimc_init 0x1803A07A
#define PIN_LED_R           0x13    // PB03 GPTIMA1_CH1：app_pwm_gptima_init 0x1803A168
#define PIN_LED_G           0x12    // PB02 GPTIMA1_CH2：app_pwm_gptima_init 0x1803A172
#define PIN_LED_B           0x14    // PB04 GPTIMA1_CH3：app_pwm_gptima_init 0x1803A17C
#define PIN_PD_EN           0x18    // PB08 电源板使能/复位（推断，TODO.md §7 U13）：app_gpio_init 0x180453BA
#define PIN_PWR_HOLD        0x1A    // PB10 主功率/电源保持（推断，TODO.md §7 U13）：app_gpio_init 0x180453AE
#define PIN_LCD_CS          0x1C    // PB12：lcd_port_init 0x1803CE8C
#define PIN_LCD_RST         0x1D    // PB13：lcd_port_init 0x1803CE9A
#define PIN_LCD_DC          0x1F    // PB15，低 = 命令，高 = 数据：lcd_port_init 0x1803CE7E
#define PIN_ADC_UNUSED      0x20    // PC00 ADC 通道 2，采样但不使用：app_adc_init 0x1804116A adc12b_in2_io_init（引脚由通道固定）
// PC01（ADC 通道 3）在转换序列里，但原固件没有给它做模拟引脚初始化（文档 §2）。

// ---- GPIO 的输入配置与上电电平 ----
#define ENC_IO_PULL         IO_PULL_UP  // 4 个编码器脚：encoder_io_init 0x18042D9E / 0x18042DBC io_pull_write(pin, 1)
// 编码器由 BSP 在 SDK 单边沿接口之上配置 EXTI 双沿。
#define KEY_IO_PULL         IO_PULL_UP  // 2 个按键脚：io_cfg_input_pullup 0x18044C62 io_pull_write(pin, 1)
#define KEY_ACTIVE_LEVEL    0           // key_scan_one 0x18041694：io_read_pin 读到 0 = 按下
#define FAN_PIN_INIT_LEVEL  0           // app_gpio_init 0x180453A8：PA05 配成输出后 io_clr_pin
#define PWR_HOLD_INIT_LEVEL 1           // app_gpio_init 0x180453B4：PB10 配成输出后 io_set_pin
#define PD_EN_INIT_LEVEL    1           // app_gpio_init 0x180453C0：PB08 配成输出后 io_set_pin
#define LCD_PIN_INIT_LEVEL  1           // DC、CS、RST 原固件上电为高：lcd_port_init 0x1803CE84–0x1803CEAE
#define LCD_BL_INIT_LEVEL   0           // 背光必须先保持关闭；原固件初始化即拉高会在 LCD 复位/清屏期间产生白闪
#define LED_PIN_OFF_LEVEL   0           // io_pwm_pins_low 0x18045076：5 路 LED 脚配成输出后 io_clr_pin（定时器启动前、进 OTA 时）

// 输入事件 id（原固件用引脚号或固定值）
#define EVT_ID_ENC_A        100         // io_exti_callback 0x18044DB0
#define EVT_ID_ENC_B        101         // io_exti_callback 0x18044ED4
#define EVT_ID_KEY_MODE     8           // key_scan 0x18041734：传给 key_scan_one 的 id 就是引脚号
#define EVT_ID_KEY_POWER    11          // key_scan 0x1804172A

// ---- PWM（文档 §3.1）：GPTIMA（R/G/B）、GPTIMC（CW/WW）、GPTIMB（风扇），三者同一配置 ----
// app_pwm_gptima_init 0x1803A160、app_pwm_gptimc_init 0x1803A060、app_pwm_gptimb_fan_init 0x1803A0DC；下面只写 GPTIMA 那份的地址。
#define PWM_TIM_RGB         LSGPTIMA    // 0x40000000：0x1803A186
#define PWM_TIM_WHITE       LSGPTIMC    // 0x40014000：字面量 0x1803A0D0
#define PWM_TIM_FAN         LSGPTIMB    // 0x40000400：字面量 0x1803A154
#define PWM_PRESCALER       0                               // Init.Prescaler：0x1803A18A
#define PWM_PERIOD          1938                            // Init.Period = 0x792：0x1803A194（字面量 0x1803A1FC / 0x1803A0D8 / 0x1803A15C）；BOARD_PCLK_HZ / 1939 ≈ 33.0 kHz
#define PWM_COUNTER_MODE    TIM_COUNTERMODE_UP              // Init.CounterMode = 0：0x1803A18E
#define PWM_CLOCK_DIV       TIM_CLOCKDIVISION_DIV1          // Init.ClockDivision = 0：0x1803A18C
#define PWM_AUTORELOAD      TIM_AUTORELOAD_PRELOAD_DISABLE  // Init.AutoReloadPreload = 0：0x1803A192
#define PWM_REPETITION      0                               // Init.RepetitionCounter：原固件不写，保持 0（SDK 只对 GPTIMC 用它）
#define PWM_TRGO_SOURCE     TIM_TRGO_RESET                  // Init.TrgoSource：原固件不写，保持 0
#define PWM_OC_MODE         TIM_OCMODE_PWM1                 // OCMode = 0x60：0x1803A19C
#define PWM_OC_PULSE        0                               // Pulse，每个通道的初始比较值，输出全低：0x1803A1A8
#define PWM_OC_POLARITY     TIM_OCPOLARITY_HIGH             // OCPolarity = 0：0x1803A1A0
#define PWM_OC_FAST_MODE    TIM_OCFAST_DISABLE              // OCFastMode = 0：0x1803A1A2
// OC 结构里原固件不写的三个字段：GPTIMC / GPTIMB 两份先把结构清零（0x1803A064、0x1803A0E0），所以是 0；
// GPTIMA 那份没清零，但 SDK 对 GPTIMA 不读这三个字段（只有带互补输出和刹车的 GPTIMC 会读）。bsp 里三份都用下面的值。
#define PWM_OCN_POLARITY    TIM_OCNPOLARITY_HIGH            // OCNPolarity = 0
#define PWM_OC_IDLE_STATE   TIM_OCIDLESTATE_RESET           // OCIdleState = 0
#define PWM_OCN_IDLE_STATE  TIM_OCNIDLESTATE_RESET          // OCNIdleState = 0
// 6 个 PWM 脚的复用初始化参数。默认值必须为关闭电平：原值 1 会在首次延迟初始化时先拉高 LED 引脚，
// 到定时器完成零占空比配置前形成瞬态脉冲，表现为 CCT 首次调亮偶发红闪。
#define PWM_IO_OUTPUT       1                               // 0x1803A166 / 0x1803A06E / 0x1803A0EA
#define PWM_IO_DEFAULT_VAL  0                               // 修复初始化瞬态输出；不再沿用原固件的高电平默认值
// 各路输出所在的定时器通道（HAL_TIM_PWM_Start 的通道参数）
#define PWM_CH_R            TIM_CHANNEL_1   // GPTIMA：0x1803A1DE
#define PWM_CH_G            TIM_CHANNEL_2   // GPTIMA：0x1803A1E6
#define PWM_CH_B            TIM_CHANNEL_3   // GPTIMA：0x1803A1EE
#define PWM_CH_CW           TIM_CHANNEL_1   // GPTIMC：0x1803A0BE
#define PWM_CH_WW           TIM_CHANNEL_2   // GPTIMC：0x1803A0C6
#define PWM_CH_FAN          TIM_CHANNEL_4   // GPTIMB：0x1803A14C
// 每个定时器做 HAL_TIM_PWM_ConfigChannel 的通道数（从 CH1 起连续）；比上面多出来的通道只配置不启动。
#define PWM_RGB_CFG_CH_NUM      4       // GPTIMA CH1–CH4：0x1803A1AC、0x1803A1BA、0x1803A1C8、0x1803A1D6
#define PWM_WHITE_CFG_CH_NUM    2       // GPTIMC CH1–CH2：0x1803A0A8、0x1803A0B6
#define PWM_FAN_CFG_CH_NUM      4       // GPTIMB CH1–CH4：0x1803A11A、0x1803A128、0x1803A136、0x1803A144
// LED 通道号：pwm_channel_write 0x18048B0C 的 ch（文档 §3.1），0x18048B44 起按 ch 分支
#define LED_CH_R            0           // 0x18048BA2：TIM_SetCompare1(GPTIMA)
#define LED_CH_G            1           // 0x18048BAE：TIM_SetCompare2(GPTIMA)
#define LED_CH_B            2           // 0x18048BBE：TIM_SetCompare3(GPTIMA)
#define LED_CH_CW           3           // 0x18048BCE：TIM_SetCompare1(GPTIMC)
#define LED_CH_WW           4           // 0x18048C40：TIM_SetCompare2(GPTIMC)
#define LED_CH_NUM          5           // 分支表共 5 项（0x18048B48）

// ---- ADC（文档 §3.2）：扫描 + 软件触发 + DMA，lsadc_init 0x18045874 ----
#define ADC_INST            LSADC                           // 0x40012400：0x1804588C（字面量 0x180458F4）
#define ADC_DATA_ALIGN      ADC_DATAALIGN_RIGHT             // Init.DataAlign = 0：0x1804588E
#define ADC_SCAN_MODE       ADC_SCAN_ENABLE                 // Init.ScanConvMode = 0x100：0x18045892
#define ADC_CONTINUOUS      DISABLE                         // Init.ContinuousConvMode = 0：0x1804589E
#define ADC_DISCONTINUOUS   DISABLE                         // Init.DiscontinuousConvMode = 0：0x18045898
#define ADC_NBR_DISC_CONV   1                               // Init.NbrOfDiscConversion：0x1804589C
#define ADC_TRIG_TYPE       ADC_REGULAR_SOFTWARE_TRIGT      // Init.TrigType = 0x40000000：0x180458AC
#define ADC_DMA_INST        DMAC1                           // 0x40011000：DMA 句柄 0x13AC 的初值（.data 镜像 0x18034D28）；0x18045888 写入 DMAC_Instance
#define ADC_DMA_CHANNEL     0                               // Env.DMA.DMA_Channel：0x18045882
#define ADC_NBR_CONV        1          // 每轮 11 个采样（22 字节）：Init.NbrOfConversion 0x18045896、HAL_ADC_Start_DMA 的长度 0x1803BF42
#define ADC_RANK1_CH        ADC_CHANNEL_8                   // PC00，不使用：0x180458B8
#define ADC_RANK2_CH        ADC_CHANNEL_8                   // PA04，NTC：0x180458C4
#define ADC_RANK3_CH        ADC_CHANNEL_3                   // PC01：0x180458D6
#define ADC_SAMPLE_TIME     ADC_SAMPLETIME_15CYCLES         // 三个 rank 的 SamplingTime = 3：0x180458BC、0x180458CC、0x180458DE
#define ADC_VREF            ADC_VREF_INSIDE                 // Init.Vref = 2：0x180458A2
#define ADC_INPUT_MODE      INRES_ONETHIRD_EINBUF_DRIVE_ADC // Init.AdcDriveType = 1：0x180458A6
#define ADC_CLOCK_DIV       ADC_CLOCK_DIV8                  // Init.AdcCkDiv = 3：0x180458AA
#define ADC_RING_GROUPS     10          // 环形缓冲组数：HAL_TIM_PeriodElapsedCallback 0x1803BF34（下标对 10 取模）
#define ADC_NTC_SAMPLE_IDX  0           // 每组里第 2 个采样是 NTC（rank2 = 通道 8）：adc_ntc_raw_get 0x18043A62 读的组内偏移是 2 字节
#define ADC_NTC_GROUP_IDX   8           // adc_ntc_raw_get 0x18043A62：固定读环形缓冲的第 8 组（adc_ring + 178）
#define ADC_NTC_CLAMP_GROUP_IDX 2       // adc_ntc_raw_clamped 0x18043A40：读第 2 组（adc_ring + 46）。同函数里的下限 0x816 是低温补偿的阈值，属于 app_config.h，由实现它的阶段加

// ---- UART1 ↔ 电源板（文档 §3.3），pd_uart_config 0x1804B0FC ----
#define PD_UART_INST        UART1                   // 0x40013800：0x1804B112（字面量 0x1804B128）
#define PD_UART_BAUD        UART_BAUDRATE_115200    // Init.BaudRate = 556 = BOARD_PCLK_HZ 下 115200 的分频：0x1804B118
#define PD_UART_WORDLEN     UART_BYTESIZE8          // 0x1804B11A–0x1804B124：位域字节 &= 0xC3 再 |= 3，即字长 3，停止位、校验、MSBEN 清 0
#define PD_UART_STOPBITS    UART_STOPBITS1          // 同上
#define PD_UART_PARITY      UART_NOPARITY           // 同上
#define PD_UART_MSBEN       0                       // 同上；LSB 先发
#define PD_UART_HWFLOW      0                       // 原固件不写这一位，保持 0
#define PD_UART_RX_PULL     IO_PULL_UP              // 0x1804B10A：uart1_io_init 之后 io_pull_write(13, 1)
#define PD_RX_FRAME_LEN     25                      // pd_uart_task 0x18049CAE：HAL_UART_Receive_IT 的长度
#define PD_TX_FRAME_LEN     13                      // pd_uart_send_frame 0x1803A34C：HAL_UART_Transmit 的长度
#define PD_TX_TIMEOUT_MS    1000                    // pd_uart_send_frame 0x1803A348：HAL_UART_Transmit 的超时

// ---- SPI2 + LCD（ST7735S，文档 §3.4），lcd_port_init 0x1803CE7C ----
#define LCD_DMA_CHANNEL     1                           // ADC uses channel 0.
#define LCD_SPI_INST        SPI2                        // 0x40003800：0x1803CEC6（字面量 0x1803CEF4）
#define LCD_SPI_MODE        SPI_MODE_MASTER             // Init.Mode = 0x104：0x1803CEEA
#define LCD_SPI_DIRECTION   SPI_DIRECTION_1LINE         // Init.Direction = 0x8000：0x1803CECE
#define LCD_SPI_DATASIZE    SPI_DATASIZE_8BIT           // Init.DataSize = 0x700：0x1803CEDC
#define LCD_SPI_CPOL        SPI_POLARITY_LOW            // Init.CLKPolarity = 0：0x1803CED6
#define LCD_SPI_CPHA        SPI_PHASE_1EDGE             // Init.CLKPhase = 0：0x1803CED2
#define LCD_SPI_NSS         SPI_NSS_SOFT                // Init.NSS = 0x200：0x1803CEE4
#define LCD_SPI_FIRSTBIT    SPI_FIRSTBIT_MSB            // Init.FirstBit = 0：0x1803CEDA
#define LCD_SPI_PRESCALER   SPI_BAUDRATEPRESCALER_8     // Init.BaudRatePrescaler = 0x10：0x1803CECA；BOARD_PCLK_HZ / 8 = 8 MHz
#define LCD_SPI_TIMODE      SPI_TIMODE_DISABLE          // Init.TIMode = 0：0x1803CEDE
#define LCD_SPI_CRC         SPI_CRCCALCULATION_DISABLE  // Init.CRCCalculation：原固件不写，保持 0
#define LCD_SPI_TIMEOUT_MS  1000                        // lcd_spi_write_byte 0x1803F3E6：HAL_SPI_Transmit 的超时
// 控制器上下各 24 行不可见，中间为 160×80；绘图坐标从可见区域 (0,0) 开始。
#define LCD_WIDTH           160
#define LCD_HEIGHT          80
#define LCD_Y_OFFSET        24          // 仅 lcd_set_window 转换为控制器行地址。
#define LCD_RAM_HEIGHT      128         // 保留原初始化的 128×160 地址窗口。
#define LCD_DRAW_W          LCD_WIDTH
#define LCD_DRAW_H          LCD_HEIGHT
#define LCD_BODY_Y          18          // 18 行标题栏之后的数值区。
#define LCD_MADCTL          0x6C        // 横屏：LCD_Init 0x1803CB94（36 命令的参数）
#define LCD_COLMOD          0x05        // RGB565：LCD_Init 0x1803CCA2 起的 3A 命令的参数
#define LCD_RESET_PULSE_MS  10          // 硬复位低电平脉冲；恢复和休眠退出仍保留 120 ms
#define LCD_RESET_MS        120         // RST 拉高后、SLPOUT 命令后的恢复等待

// ---- BSTIM（文档 §3.5）：约 0.49 s 周期中断，app_bstim_init 0x18049F38 ----
#define TICK_TIM_INST       LSBSTIM                         // 0x40001000：0x18049F3E（字面量 0x18049F5C）
#define TICK_TIM_PRESCALER  6300                            // Init.Prescaler = 0x189C：0x18049F42（字面量 0x18049F64）
#define TICK_TIM_PERIOD     5000                            // Init.Period = 0x1388：0x18049F46（字面量 0x18049F68）；6301 × 5001 / BOARD_PCLK_HZ ≈ 0.492 s
#define TICK_TIM_COUNTER_MODE   TIM_COUNTERMODE_UP          // Init.CounterMode = 0：0x18049F4C
#define TICK_TIM_CLOCK_DIV      TIM_CLOCKDIVISION_DIV1      // Init.ClockDivision = 0：0x18049F4A
#define TICK_TIM_AUTORELOAD     TIM_AUTORELOAD_PRELOAD_DISABLE  // Init.AutoReloadPreload：原固件不写，保持 0
#define TICK_TIM_REPETITION     0                           // Init.RepetitionCounter：原固件不写，保持 0
#define TICK_TIM_TRGO_SOURCE    TIM_TRGO_RESET              // Init.TrgoSource：原固件不写，保持 0
