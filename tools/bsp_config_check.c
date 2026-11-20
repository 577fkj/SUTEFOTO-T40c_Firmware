// 主机自检：board_config.h 的时钟、PWM、BSTIM 参数与全部引脚编码。
// 期望值取自分析文档 §2（引脚表）、§3.1（PWM）、§3.5（BSTIM）和原固件的字面量，不取自本工程的实现。
#include <assert.h>
#include <stdio.h>

#include "config/board_config.h"

// 文档 §2：引脚编码 = port<<4 | num
#define PIN_CODE(port, num) (((port) - 'A') << 4 | (num))

int main(void)
{
    assert(ADC_NBR_CONV == 1 && ADC_NTC_SAMPLE_IDX == 0);
    // ① PWM：Prescaler 0、Period 1938（原固件字面量 0x1803A1FC = 0x792）⇒ 64 MHz / (1938 + 1) ≈ 33.0 kHz
    assert(BOARD_PCLK_HZ == 64000000);
    assert(PWM_PRESCALER == 0);
    assert(PWM_PERIOD == 1938);
    int pwm_hz = BOARD_PCLK_HZ / ((PWM_PRESCALER + 1) * (PWM_PERIOD + 1));
    assert(pwm_hz >= 32950 && pwm_hz < 33050);

    // ② BSTIM：Prescaler 6300、Period 5000（原固件字面量 0x18049F64 = 0x189C、0x18049F68 = 0x1388）⇒ 周期约 0.49 s
    assert(TICK_TIM_PRESCALER == 6300);
    assert(TICK_TIM_PERIOD == 5000);
    long long tick_us = (TICK_TIM_PRESCALER + 1LL) * (TICK_TIM_PERIOD + 1) * 1000000 / BOARD_PCLK_HZ;
    assert(tick_us >= 485000 && tick_us < 495000);

    // ③ 引脚：文档 §2 给的三个编码样例，再逐个对引脚表（PC01 原固件不做引脚初始化，没有宏）
    assert(PIN_CODE('A', 0) == 0x00 && PIN_CODE('B', 15) == 0x1F && PIN_CODE('C', 0) == 0x20);
    static const struct { int pin; char port; int num; } pins[] = {
        { PIN_LCD_SCK,    'A',  0 },    // PA00 SPI2_SCK，LCD 时钟
        { PIN_LCD_MOSI,   'A',  1 },    // PA01 SPI2_MOSI，LCD 数据
        { PIN_NTC,        'A',  4 },    // PA04 ADC12B_IN8，NTC 温度
        { PIN_FAN_PWM,    'A',  5 },    // PA05 GPTIMB1_CH4，风扇 PWM
        { PIN_ENC_A_1,    'A',  6 },    // PA06 / PA12 编码器 A
        { PIN_ENC_A_2,    'A', 12 },
        { PIN_ENC_B_1,    'A',  9 },    // PA09 / PA07 编码器 B
        { PIN_ENC_B_2,    'A',  7 },
        { PIN_KEY_MODE,   'A',  8 },    // PA08 按键：切换模式
        { PIN_KEY_POWER,  'A', 11 },    // PA11 按键：电源 / 选择项
        { PIN_LCD_BL,     'A', 10 },    // PA10 LCD 背光
        { PIN_PD_UART_RX, 'A', 13 },    // PA13 UART1_RXD
        { PIN_PD_UART_TX, 'B',  0 },    // PB00 UART1_TXD
        { PIN_LED_CW,     'A', 14 },    // PA14 GPTIMC1_CH1，冷白
        { PIN_LED_WW,     'A', 15 },    // PA15 GPTIMC1_CH2，暖白
        { PIN_LED_R,      'B',  3 },    // PB03 GPTIMA1_CH1，红
        { PIN_LED_G,      'B',  2 },    // PB02 GPTIMA1_CH2，绿
        { PIN_LED_B,      'B',  4 },    // PB04 GPTIMA1_CH3，蓝
        { PIN_PD_EN,      'B',  8 },    // PB08 电源板使能/复位
        { PIN_PWR_HOLD,   'B', 10 },    // PB10 主功率/电源保持
        { PIN_LCD_CS,     'B', 12 },    // PB12 LCD CS
        { PIN_LCD_RST,    'B', 13 },    // PB13 LCD RST
        { PIN_LCD_DC,     'B', 15 },    // PB15 LCD DC
        { PIN_ADC_UNUSED, 'C',  0 },    // PC00 ADC12B_IN2，采样但不使用
    };
    for (unsigned i = 0; i < sizeof pins / sizeof pins[0]; i++) {
        assert(pins[i].pin == PIN_CODE(pins[i].port, pins[i].num));
    }
    puts("bsp_config_check 通过");
    return 0;
}
