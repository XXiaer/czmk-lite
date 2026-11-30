#ifndef LCD1602_PAR_H
#define LCD1602_PAR_H

#include "config.h"

extern unsigned char lcd_present;      /* 1 = 屏已初始化 */

void lcd_init(void);
void lcd_clear(void);
void lcd_goto(unsigned char row, unsigned char col);   /* row: 0 / 1 */
void lcd_putc_(char c);
void lcd_puts(const char CODE *s);
void lcd_write_at(unsigned char row, unsigned char col, const char CODE *s);

#endif