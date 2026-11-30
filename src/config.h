#ifndef CONFIG_H
#define CONFIG_H

/* ================================================================
 *  51 电子秤 · 精简版（czmk-lite）
 *  开发板：带路狼 C 型 51 学习板（STC89C52RC，12MHz）
 *  外设  ：LCD1602 直插开发板 16 针插座 + HX711(HW-031) + 称重传感器
 *
 *  接线（总共只有 4 根杜邦线，接到 HX711）：
 *      HX711 VCC -> 开发板 5V
 *      HX711 GND -> 开发板 GND
 *      HX711 DT  -> P3.7
 *      HX711 SCK -> P3.2
 *  LCD1602 直接插在开发板正面的 "LCD1602" 16 针排母上，一根线都不用接。
 *
 *  引脚依据开发板背面丝印：
 *      LCD1602：D0-D7 对应 P2.0-P2.7，E-P0.5，RW-P0.6，RS-P0.7
 *      K3--P3.5  K4--P3.4  K5--P3.3，蜂鸣器 P3.6，串口 P3.0/P3.1
 *
 *  源码同时兼容 Keil C51 与 SDCC（两者只差下面几个宏）。
 * ================================================================ */

#ifdef __SDCC
  #include <mcs51/8052.h>
  #define CODE            __code
  #define IDATA           __idata
  #define NOP()           __asm nop __endasm;
  /* nm = 变量名, kexpr = Keil 写法(P2^4), addr = SDCC 位地址 */
  #define PIN(nm, kexpr, addr)   __sbit __at addr nm
#else
  #include <REG52.H>
  #include <INTRINS.H>
  #define CODE            code
  #define IDATA           idata
  #define NOP()           _nop_();
  #define PIN(nm, kexpr, addr)   sbit nm = kexpr
#endif

/* ---------------- LCD1602（直插，4 位并行） ----------------
 * 用 4 位模式：只用 D4-D7（P2.4-P2.7），省事又不会碰到数码管位选。
 * P2.0-P2.3 = 屏的 D0-D3，4 位模式下屏不看它们；
 * 但这 4 根同时是数码管位选，所以启动时固定输出 0，把数码管关掉。
 * E/RW/RS = P0.5/P0.6/P0.7（P0 口板上带 10k 上拉，可以输出高电平）。
 * ---------------------------------------------------------- */
PIN(LCD_D4, P2^4, 0xA4);
PIN(LCD_D5, P2^5, 0xA5);
PIN(LCD_D6, P2^6, 0xA6);
PIN(LCD_D7, P2^7, 0xA7);

PIN(LCD_E,  P0^5, 0x85);
PIN(LCD_RW, P0^6, 0x86);
PIN(LCD_RS, P0^7, 0x87);

/* ---------------- HX711 ----------------
 * 为什么是 P3.2 / P3.7：
 *   P0/P2 被 LCD 占了；P1 每个脚都挂了 LED + 1k 电阻，
 *   写 1 时高电平会被 LED 拉到 2V 左右，达不到 HX711 的 VIH，
 *   所以 P1 不能给 HX711 当时钟。
 *   P3.3/3.4/3.5 是板载按键（按下接地），P3.0/3.1 是 CH340 串口，
 *   剩下能安心用的就是 P3.2（红外接收头座）和 P3.7（DS18B20 座）。
 *   ⚠ 这两个插座上不要插红外接收头 / DS18B20。
 * ------------------------------------------ */
PIN(HX711_SCK, P3^2, 0xB2);   /* 单片机 -> HX711 时钟 */
PIN(HX711_DT,  P3^7, 0xB7);   /* HX711 -> 单片机 数据（P3.7 板上一般有 4.7k 上拉） */

/* ---------------- 板载独立按键（按下接地，不用接线） ---------------- */
PIN(KEY_TARE,  P3^5, 0xB5);   /* K3：去皮 */
PIN(KEY_CAL,   P3^4, 0xB4);   /* K4：标定 */
PIN(KEY_MODE,  P3^3, 0xB3);   /* K5：调试模式 / 取消标定 */

/* ---------------- 板载无源蜂鸣器（必须给方波） ---------------- */
PIN(BUZZER,    P3^6, 0xB6);

/* ---------------- 串口 ---------------- */
/* 晶振 12MHz -> 9600bps 用 0xFD；11.0592MHz 请改成 0xF5 */
#define UART_TH1   0xFD

/* ---------------- 标定参数 ----------------
 * CAL_WEIGHT_10G：标定砝码重量，单位 0.1 克。
 *   2000 = 200.0g，5000 = 500.0g，1000 = 100.0g。 */
#define CAL_WEIGHT_10G   2000

/* 中值滤波窗口（越大越稳、响应越慢；5 已够用，别超过 9，RAM 有限） */
#define FILTER_LEN        5

/* 预置标定（可选）：
 * 先用按键标定一次，串口会打印 ZERO / SPAN 两个 AD 值；
 * 把它们填到下面，PRESET_CAL 改成 1，程序上电就是标定好的，不用每次重标。
 * （这块板子没有可用的 I2C EEPROM，所以标定值只能这样固化，或者每次上电重标。） */
#define PRESET_CAL        0
#define PRESET_ZERO       0L
#define PRESET_SPAN       0L

#endif /* CONFIG_H */