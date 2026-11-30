#include "config.h"
#include "lcd1602_par.h"
#include "uart.h"

/* ================================================================
 *  LCD1602 直插开发板 · 4 位并行驱动
 *
 *  接线（一根杜邦线都不用，屏直接插进开发板 16 针排母）：
 *      LCD  D4-D7 -> P2.4-P2.7
 *      LCD  E     -> P0.5
 *      LCD  RW    -> P0.6
 *      LCD  RS    -> P0.7
 *      LCD  VSS/VDD -> 插座 pin1/pin2（板上已连 GND/5V）
 *
 *  为什么用 4 位模式而不是 8 位：
 *      P2.0-P2.3 是数码管位选，8 位模式会拿它们当 D0-D3 乱翻，
 *      数码管跟着乱亮，还会通过段码 LED 把 P0.5-P0.7 的高电平拉低，
 *      导致 LCD 的 E/RS 电平不够。4 位模式只用 P2.4-P2.7，
 *      P2.0-P2.3 固定写 1 = 关掉数码管位选，互不干扰。
 * ================================================================ */

unsigned char lcd_present = 0;

/* E 脉冲需要 >=450ns，指令执行需要 37us。
 * 这里用纯 nop 循环，约 20~30us，比调定时器函数轻。 */
static void lcd_delay(void)
{
    unsigned char i;
    for (i = 0; i < 8; i++) {
        NOP(); NOP(); NOP(); NOP();
    }
}

/* 送一个 4 位半字节：bit0..3 对应 D4..D7 */
static void lcd_nibble(unsigned char nib, unsigned char rs)
{
    LCD_RS = rs;
    LCD_D4 = (nib & 0x01) ? 1 : 0;
    LCD_D5 = (nib & 0x02) ? 1 : 0;
    LCD_D6 = (nib & 0x04) ? 1 : 0;
    LCD_D7 = (nib & 0x08) ? 1 : 0;

    LCD_E = 1;
    lcd_delay();
    LCD_E = 0;
    lcd_delay();
    delay_us(50);              /* 等 LCD 执行完这条指令 */
}

static void lcd_cmd(unsigned char c)
{
    lcd_nibble((unsigned char)(c >> 4), 0);
    lcd_nibble((unsigned char)(c & 0x0F), 0);
}

static void lcd_data(unsigned char c)
{
    lcd_nibble((unsigned char)(c >> 4), 1);
    lcd_nibble((unsigned char)(c & 0x0F), 1);
}

void lcd_init(void)
{
    /* 先把数码管关掉：
     *   P2.0-P2.3 = 1  -> 位选（低有效）全部关断
     *   P0        = 1  -> 段码全灭
     * 再把 LCD 控制线拉成"只写、不使能"的初始状态。 */
    P2 = 0xF0;
    P0 = 0xFF;
    LCD_RW = 0;
    LCD_E  = 0;
    LCD_RS = 0;

    lcd_present = 1;
    delay_ms(50);              /* 等 LCD 内部上电复位 */

    /* 唤醒：只发一次 0x3，而且必须只发一次。
     *
     * 标准 8 位流程要连发 3 次 0x30，那是因为 D0-D3 是 0。
     * 但这里 P2.0-P2.3（=D0-D3）被固定成 1 用来关掉数码管位选，
     * 控制器在 8 位模式下实际收到的是 0x3F：DB4(DL)=0，
     * 这一条指令就直接把控制器切进了 4 位模式（同时 N=1,F=1）。
     * 之后再按 8 位流程补发 0x3，nibble 就会错位，屏会花掉。
     * 所以：一次 0x3 进 4 位模式，后面全部按 4 位协议发。 */
    lcd_nibble(0x03, 0);
    delay_ms(5);

    lcd_cmd(0x28);             /* 4 位 / 两行 / 5x8 点阵（顺手把 F 位改回 0） */
    lcd_cmd(0x08);             /* 关显示 */
    lcd_cmd(0x01);             /* 清屏 */
    delay_ms(2);
    lcd_cmd(0x06);             /* 写入后光标右移，整屏不滚 */
    lcd_cmd(0x0C);             /* 开显示，无光标 */
}

void lcd_clear(void)
{
    lcd_cmd(0x01);
    delay_ms(2);
}

void lcd_goto(unsigned char row, unsigned char col)
{
    lcd_cmd((unsigned char)((row == 0 ? 0x00 : 0x40) + col));
}

void lcd_putc_(char c)
{
    lcd_data((unsigned char)c);
}

void lcd_puts(const char CODE *s)
{
    while (*s) {
        lcd_data((unsigned char)*s++);
    }
}

void lcd_write_at(unsigned char row, unsigned char col, const char CODE *s)
{
    lcd_goto(row, col);
    lcd_puts(s);
}