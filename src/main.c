#include "config.h"
#include "uart.h"
#include "hx711.h"
#include "lcd1602_par.h"

/* ================================================================
 *  51 电子秤 · 精简版 主程序
 *  带路狼 C 型 51 板（STC89C52RC）+ LCD1602（直插）+ HX711 + 称重传感器
 *
 *  按键（板载，零接线）
 *      K3 (P3.5) = 去皮；标定第 1 步时用来记录零点
 *      K4 (P3.4) = 进入标定；标定第 2 步时用来记录跨度
 *      K5 (P3.3) = 调试模式（第二行显示原始 AD）/ 取消标定
 *      K1        = 复位
 *
 *  串口（板载 CH340，USB 线即插即用，9600 8N1）
 *      z = 记零点   w = 记跨度   t = 去皮   d = 调试   h = 帮助
 *
 *  换算全程整数定点，不用 float（8051 上 float 库太占代码和栈）：
 *  标定结果存成"每 0.1g 对应多少 AD 计数 ×256"，
 *  换算时 (AD差 × 256) / counts_q8。
 * ================================================================ */

#define ST_NORMAL   0
#define ST_CAL_ZERO 1
#define ST_CAL_SPAN 2

#define F_CAL     0x01      /* 已标定 */
#define F_DEBUG   0x02      /* 调试模式 */
#define F_PREV_T  0x04      /* K3 上一次的电平 */
#define F_PREV_C  0x08      /* K4 上一次的电平 */
#define F_PREV_M  0x10      /* K5 上一次的电平 */

static const char CODE HEXD[] = "0123456789ABCDEF";

/* ---------------- 全局状态 ---------------- */
static unsigned char state = ST_NORMAL;
static unsigned char flags = 0;

static long raw_ad      = 0;
static long filtered_ad = 0;
static long ad_zero     = 0;
static long ad_span     = 0;
static long tare10      = 0;        /* 皮重，单位 0.1 克 */
static unsigned long counts_q8 = 1; /* 每 0.1g 对应多少 AD 计数 ×256 */

/* 屏幕两行缓冲 + 数字暂存 */
static char IDATA line[2][17];
static char IDATA num_buf[12];
static unsigned char brow;          /* 当前在写第几行 */
static unsigned char bl;            /* 当前写到第几个字符 */

/* 屏上已有内容的简易校验（省 RAM，不用存 32 字节的整屏副本） */
static unsigned char sum0 = 0xFF, xor0 = 0xFF;
static unsigned char sum1 = 0xFF, xor1 = 0xFF;

/* ---------------- 数字转字符串 ----------------
 * 结果写进 num_buf，不传指针（SDCC 的参数区也是宝贵的内部 RAM）。
 * dec = 小数位数（0 或 1）。返回字符个数。 */
static unsigned char fmt_num(long v, unsigned char dec)
{
    unsigned char n = 0, i, len = 0;
    char t[12];
    long a = (v < 0) ? -v : v;

    if (v < 0) num_buf[len++] = '-';

    if (a == 0) {
        t[n++] = '0';
    } else {
        while (a > 0 && n < 11) {
            t[n++] = (char)('0' + (unsigned char)(a % 10));
            a /= 10;
        }
    }

    if (dec == 0) {
        for (i = n; i > 0; i--) num_buf[len++] = t[i - 1];
    } else if (n == 1) {
        num_buf[len++] = t[0];
        num_buf[len++] = '.';
        num_buf[len++] = '0';
    } else {
        for (i = n; i > 0; i--) {
            if (i == 1) num_buf[len++] = '.';
            num_buf[len++] = t[i - 1];
        }
    }
    num_buf[len] = 0;
    return len;
}

/* ---------------- 行缓冲 ---------------- */

static void bclear(void)
{
    unsigned char i;
    for (i = 0; i < 16; i++) line[brow][i] = ' ';
    bl = 0;
}

static void bput(char c)
{
    if (bl < 16) line[brow][bl++] = c;
}

static void bputs(const char CODE *s)
{
    while (*s && bl < 16) bput(*s++);
}

/* 把 num_buf 右对齐写到当前行（宽度 width），前面补空格 */
static void bput_right(unsigned char len, unsigned char width)
{
    unsigned char i;
    for (i = len; i < width && bl < 16; i++) bput(' ');
    for (i = 0; i < len && bl < 16; i++) bput(num_buf[i]);
}

/* 行内容没变就不重写，避免屏幕闪烁，也省掉大量 LCD 写时序 */
static void flush_line(unsigned char row)
{
    unsigned char i, c, s = 0, x = 0;

    for (i = 0; i < 16; i++) {
        c = (unsigned char)line[row][i];
        s = (unsigned char)(s + c);
        x = (unsigned char)(x ^ c);
    }

    if (row == 0) {
        if (s == sum0 && x == xor0) return;
        sum0 = s; xor0 = x;
    } else {
        if (s == sum1 && x == xor1) return;
        sum1 = s; xor1 = x;
    }

    lcd_goto(row, 0);
    for (i = 0; i < 16; i++) lcd_putc_(line[row][i]);
}

/* ---------------- 蜂鸣器（无源，必须给方波） ---------------- */

static void beep(unsigned char times)
{
    unsigned char i, j;

    for (i = 0; i < times; i++) {
        for (j = 0; j < 50; j++) {
            BUZZER = 1;
            delay_us(200);
            BUZZER = 0;
            delay_us(200);
        }
        if (i + 1 < times) delay_ms(80);
    }
}

/* ---------------- 重量换算（整数定点） ---------------- */

static long weight_10g(void)
{
    long d;
    unsigned long w;

    if (!(flags & F_CAL)) return 0;

    d = filtered_ad - ad_zero;

    if (d < 0) {
        w = (unsigned long)(-d) * 256UL / counts_q8;
        return -(long)w;
    }

    w = (unsigned long)d * 256UL / counts_q8;
    if (w > (unsigned long)tare10) {
        w -= (unsigned long)tare10;
    } else {
        w = 0;
    }
    return (long)w;
}

/* ---------------- 标定 / 去皮 ---------------- */

static void do_tare(void)
{
    if (!(flags & F_CAL)) {
        uart_puts("TARE ignored: not calibrated yet\r\n");
        beep(2);
        return;
    }
    tare10 = weight_10g();
    if (tare10 < 0) tare10 = 0;
    beep(1);
    uart_puts("TARE = ");
    uart_put_fixed(tare10);
    uart_puts(" g\r\n");
}

static void do_cal_zero(void)
{
    ad_zero = filtered_ad;
    state = ST_CAL_SPAN;
    beep(1);
    uart_puts("ZERO AD = ");
    uart_put_long(ad_zero);
    uart_puts("\r\nNow put the weight on, press K4\r\n");
}

static void do_cal_span(void)
{
    long span = filtered_ad - ad_zero;

    if (span <= 0) {
        uart_puts("SPAN ERROR: put the weight on and keep DT stable\r\n");
        beep(3);
        return;
    }

    ad_span = span;
    counts_q8 = (unsigned long)span * 256UL / (unsigned long)CAL_WEIGHT_10G;
    if (counts_q8 == 0) counts_q8 = 1;

    flags |= F_CAL;
    state = ST_NORMAL;
    beep(2);
    uart_puts("SPAN AD = ");
    uart_put_long(ad_span);
    uart_puts("\r\nCAL done: 0g -> ");
    uart_put_fixed(CAL_WEIGHT_10G);
    uart_puts(" g\r\n");
    uart_puts("To keep it after power off, write these two numbers into config.h\r\n");
}

/* ---------------- 按键 ----------------
 * cur: 0=按下 1=松开；mask: 该键对应的"上次电平"标志。
 * 返回 1 = 刚刚按下。 */
static unsigned char key_event(unsigned char cur, unsigned char mask)
{
    unsigned char ev = 0;

    if (cur == 0) {
        if (flags & mask) ev = 1;
        flags &= (unsigned char)(~mask);
    } else {
        flags |= mask;
    }
    return ev;
}

/* ---------------- 屏幕刷新 ---------------- */

static void show_screen(void)
{
    unsigned char i;
    long w;

    /* ---- 第二行：状态 ---- */
    brow = 1;
    bclear();

    if (state == ST_CAL_ZERO) {
        bputs("STEP1 EMPTY  K3");
    } else if (state == ST_CAL_SPAN) {
        bputs("STEP2 ");
        bput_right(fmt_num(CAL_WEIGHT_10G, 1), 8);
        bputs("g");
    } else if (flags & F_DEBUG) {
        bputs("AD:");
        for (i = 0; i < 8; i++) {
            bput(HEXD[(unsigned char)(((unsigned long)raw_ad >> ((7 - i) * 4)) & 0x0F)]);
        }
    } else if (!(flags & F_CAL)) {
        bputs("NEED CAL    K4");
    } else {
        bputs("T:");
        bput_right(fmt_num(tare10, 1), 6);
        bputs("g READY");
    }
    flush_line(1);

    /* ---- 第一行：重量 ---- */
    brow = 0;
    bclear();
    bputs("W:");
    if (flags & F_CAL) {
        w = weight_10g();
        bput_right(fmt_num(w, 1), 9);
    } else {
        bputs("       --");
    }
    bputs(" g");
    flush_line(0);
}

/* ---------------- 主程序 ---------------- */

void main(void)
{
    unsigned char cur;
    unsigned int tick = 0;

    uart_init();
    hx711_init();
    hx711_filter_reset();
    lcd_init();

    uart_puts("\r\n===== 51 SCALE LITE v1.0 =====\r\n");
    uart_puts("LCD1602 plug-in / HX711 SCK=P3.2 DT=P3.7\r\n");

#if PRESET_CAL
    ad_zero = PRESET_ZERO;
    ad_span = PRESET_SPAN;
    if (ad_span > 0) {
        counts_q8 = (unsigned long)ad_span * 256UL / (unsigned long)CAL_WEIGHT_10G;
        flags |= F_CAL;
        uart_puts("Preset calibration loaded\r\n");
    }
#else
    uart_puts("Not calibrated. K4 -> K3 -> put weight -> K4\r\n");
#endif

    uart_puts("KEYS: K3=tare K4=cal K5=debug\r\n");
    uart_puts("SER : z=zero w=span t=tare d=debug h=help\r\n");

    for (;;) {
        /* --- 取样（非阻塞：没数据就跳过，不耽误按键和显示） --- */
        if (hx711_read_raw(&raw_ad)) {
            filtered_ad = hx711_filter(raw_ad);
        }

        /* --- 按键 --- */
        cur = KEY_TARE;
        if (key_event(cur, F_PREV_T)) {
            if (state == ST_NORMAL) {
                do_tare();
            } else if (state == ST_CAL_ZERO) {
                do_cal_zero();
            }
        }

        cur = KEY_CAL;
        if (key_event(cur, F_PREV_C)) {
            if (state == ST_NORMAL) {
                state = ST_CAL_ZERO;
                beep(1);
                uart_puts("CAL STEP 1: keep it EMPTY, press K3 when stable\r\n");
            } else if (state == ST_CAL_SPAN) {
                do_cal_span();
            }
        }

        cur = KEY_MODE;
        if (key_event(cur, F_PREV_M)) {
            if (state != ST_NORMAL) {
                state = ST_NORMAL;
                uart_puts("Calibration cancelled\r\n");
            } else {
                flags ^= F_DEBUG;
                uart_puts((flags & F_DEBUG) ? "DEBUG ON\r\n" : "DEBUG OFF\r\n");
            }
        }

        /* --- 串口命令（和按键完全等价） --- */
        cur = uart_getc();
        if (cur) {
            if (cur == 'z' || cur == 'Z') {
                do_cal_zero();
            } else if (cur == 'w' || cur == 'W') {
                do_cal_span();
            } else if (cur == 't' || cur == 'T') {
                do_tare();
            } else if (cur == 'd' || cur == 'D') {
                flags ^= F_DEBUG;
            } else if (cur == 'h' || cur == 'H') {
                uart_puts("KEYS: K3=tare K4=cal K5=debug\r\n");
                uart_puts("SER : z=zero w=span t=tare d=debug h=help\r\n");
            }
        }

        /* --- 串口状态（每 500ms 一行，方便没接屏时看 AD 值） --- */
        tick++;
        if (tick >= 25) {
            tick = 0;
            uart_puts("AD=");
            uart_put_hex32((unsigned long)raw_ad);
            uart_puts("  W=");
            uart_put_fixed(weight_10g());
            uart_puts("g");
            if (!(flags & F_CAL)) uart_puts("  [NOT CALIBRATED]");
            uart_puts("\r\n");
        }

        /* --- 刷新屏幕 --- */
        show_screen();

        delay_ms(20);
    }
}