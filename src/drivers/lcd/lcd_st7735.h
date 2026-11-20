// ST7735S 160×80 可见区域；仅由 UI 任务绘制，批量发送完成后释放 CS。
#pragma once
#include <stdint.h>
void lcd_init(void);
// 可见区域坐标从 (0,0) 开始，窗口含端点；绘图层负责裁剪，内部添加顶部偏移。
void lcd_set_window(uint8_t x1, uint8_t y1, uint8_t x2, uint8_t y2);
void lcd_write_data16(uint16_t data);
// 开窗后的连续数据流：一次调用内 CS 保持低、DC 保持高，整块发完才释放 CS。
// 用于填色 / 字符 / 位图的批量像素（RGB565 高字节在前），替代逐像素 lcd_write_data16。
void lcd_write_data(const uint8_t *data, uint32_t len);
// 无效矩形忽略，超出面板的部分裁剪，传输失败停止并释放 CS。
void lcd_fill(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2, uint16_t color);
