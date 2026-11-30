#include "config.h"
#include "hx711.h"

/* ================================================================
 *  HX711 24 位称重 ADC（模块 HW-031）
 *  模块右侧 4 针自上而下：GND / DT / SCK / VCC
 *  左侧 6 焊盘自上而下：E+ / E- / A- / A+ / B- / B+
 *
 *  时序：SCK 高低电平均需 >= 0.2us；读之前要先等 DT(DOUT) 变低。
 *  每次读 24 位 + 1 个脉冲（通道 A、增益 128）。
 * ================================================================ */

static long IDATA filt_buf[FILTER_LEN];
static unsigned char filt_idx;
static unsigned char filt_count;

void hx711_init(void)
{
    HX711_SCK = 0;
    HX711_DT  = 1;      /* 准双向口写 1 = 高阻输入 */
}

/* 非阻塞：DOUT 还是高说明还没转换完，直接返回 0，不卡主循环 */
unsigned char hx711_read_raw(long *out)
{
    unsigned char i;
    long val = 0;

    if (HX711_DT) {
        return 0;
    }

    HX711_SCK = 0;
    for (i = 0; i < 24; i++) {
        HX711_SCK = 1;
        NOP(); NOP();
        val <<= 1;
        HX711_SCK = 0;
        NOP(); NOP();
        if (HX711_DT) val++;
    }

    /* 第 25 个脉冲：选择通道 A、增益 128 */
    HX711_SCK = 1;
    NOP(); NOP();
    HX711_SCK = 0;
    NOP(); NOP();

    /* 24 位二进制补码 -> 32 位有符号 */
    if (val & 0x800000L) {
        val |= 0xFF000000L;
    }

    *out = val;
    return 1;
}

void hx711_filter_reset(void)
{
    unsigned char i;
    for (i = 0; i < FILTER_LEN; i++) filt_buf[i] = 0;
    filt_idx   = 0;
    filt_count = 0;
}

/* 滑动窗口中值滤波：
 * 统计"比它小的有几个"，正好 FILTER_LEN/2 个的那个就是中位数。
 * 只占一份数组 RAM，N=5 时 25 次比较，开销可以忽略。 */
long hx711_filter(long val)
{
    unsigned char i, j, less;

    filt_buf[filt_idx] = val;
    filt_idx++;
    if (filt_idx >= FILTER_LEN) filt_idx = 0;

    if (filt_count < FILTER_LEN) {
        filt_count++;
        return val;          /* 窗口没填满，先给原始值 */
    }

    for (i = 0; i < FILTER_LEN; i++) {
        less = 0;
        for (j = 0; j < FILTER_LEN; j++) {
            if (filt_buf[j] < filt_buf[i]) less++;
        }
        if (less == FILTER_LEN / 2) return filt_buf[i];
    }
    return val;
}