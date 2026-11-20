// 界面刷新调度及整页/标题重画标志，只在 P10 ui.c 定义。
#pragma once
#include <stdint.h>
#include "app/light/light_param.h"

extern uint8_t ui_force_redraw;     // 整页重画标志：原固件 0x1454，初值 0。非 0 时 ui_refresh 走模式变化的那条分支：
                                    // lcd_clear_body、重画当前页，并把它清 0。
                                    // app_state_init 0x1803A448、ble_cmd_set_handle（0x1803DAE0）置 1
extern int32_t ui_title_redraw;     // RAM 0x1460，初值 0；app_state_init 清 0，app_power_on/输入开机置 1
                                    // 非 0 时先绘标题底图并强制当前整页，随后清 0；不能与 ui_force_redraw 合并

// 0x1803DDC0（4756 字节，含非连续尾块 0x1803F04A–0x1803F062）。snapshot 非 NULL，为完整 60 字节 light_state_t。
// 模式按完整 uint16_t 分派；比较 snapshot 的模式、光标和各参数，但文字数值仍经全局 light_param_get 读取。
// 历史快照在 ui.c 私有，初值全 0；仅拷贝前 56 字节（RAM 0x1410），不改 snapshot，不扩大拷贝长度。
// 0x1803F03C（14 字节）是本函数公用的 56 字节拷贝/退栈尾声，不是可独立调用的普通函数。
// boot_state==1 不画也不更新历史；==2 调 P9 ui_show_boot_animation（100 ms×5 + 800 ms），
// 然后置 boot_state=0、清参数光标及 input_cursor/input_cursor_rgb、调 P2 bsp_pwm_fan_init。
// 随后依次 battery_power_manage、ntc_temp_update；低电压判断的状态与电压来自同一完整、未过期帧。
// power_on==1 时先做原低电判断；窗口内即使尚未关机也立即返回，不绘状态栏、不更新历史。
// 复用 P11 battery_estimate.h 的 battery_low_voltage_step/battery_low_count，超过 10 轮先清 light_state.batt_estimate 再 app_power_off。
// helper 的 false 同时表示窗口内未满 11 轮及窗口外；必须另按 A5/status<3/5001<=mV<5800 判断提前返回。
// 模式变化或任一重画标志触发整页；顺序为 title=0、lcd_clear_body、force=0、ui_page_draw、复制 56 字节、状态栏。
// 正常局部刷新完成后也复制 56 字节；不能把模式变化时的第一次复制移到状态栏之后。
// 其它只重画原参数/光标对应的区域，
// SET 页也走原状态栏及历史复制；关机分支没有参数页。FX 名称索引用完整 uint32_t，不缩成 8 位。
// 共享文字缓存直接复用 ui_pages.h 的 ui_value_text[20]；RGB565、坐标、字号、绘图顺序与静音红字均保持原样。
// 无返回值；不创建任务/队列、不保存参数，开关机/超时的完整流程仍由 P12 提供。
void ui_refresh(const light_state_t *snapshot);
