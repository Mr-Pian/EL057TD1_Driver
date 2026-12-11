// 黑白全刷 B 的 T6 基准表：动作 4 写黑、5 写白；以下时间单位均为扫描周期。
// 依次为反向预驱动、中间六轮双极激活、写目标色、零驱动。写黑与写白的首尾极性相反。
// 发送完整 20 个状态，未显式初始化的尾部补零；源极每状态 13 字节，VCOM 每状态 11 字节。
#pragma once
#include <stdint.h>

static const uint8_t bw_black_lut[260] = {
    1, 0x20, 0, 0, 0, 16, 0, 0, 0, 0, 0, 0, 0,
    6, 0x12, 0, 0, 0, 3, 3, 0, 0, 0, 0, 0, 0,
    1, 0x10, 0, 0, 0, 16, 0, 0, 0, 0, 0, 0, 0,
    1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0
};

static const uint8_t bw_white_lut[260] = {
    1, 0x10, 0, 0, 0, 16, 0, 0, 0, 0, 0, 0, 0,
    6, 0x12, 0, 0, 0, 3, 3, 0, 0, 0, 0, 0, 0,
    1, 0x20, 0, 0, 0, 16, 0, 0, 0, 0, 0, 0, 0,
    1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0
};

static const uint8_t bw_vcom_lut[220] = {
    1, 0, 0, 16, 0, 0, 0, 0, 0, 0, 0,
    6, 0, 0, 3, 3, 0, 0, 0, 0, 0, 0,
    1, 0, 0, 16, 0, 0, 0, 0, 0, 0, 0,
    1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0
};


#include <stdbool.h>
#include <string.h>
// F1～F14 每行三列：擦除段开头的 H、显示段开头的 L、显示段末尾的 H，各占多少扫。
// 这是 T6 实屏调出的非线性标尺；F0 和 F15 使用单独的黑白端点。
static const uint8_t gray16_timing[14][3] = {
    {2, 1, 11}, {3, 2, 10}, {4, 2, 9}, {5, 3, 8}, {6, 4, 7},
    {7, 4, 6}, {7, 5, 5}, {8, 5, 5}, {8, 5, 4}, {8, 2, 4},
    {8, 5, 3}, {8, 2, 3}, {8, 4, 2}, {9, 5, 1}
};

// R21 留给保持码 0；R22～R28 装七个目标波形。像素选槽须按下面的映射，不能用寄存器地址直接相减。
enum { GRAY16_TARGET_SLOTS = 7, GRAY16_LEVEL_COUNT = 16, GRAY16_HOLD_REG = 0x21 };

static inline uint8_t gray16_action(unsigned level, unsigned pass)
{
    if (level / GRAY16_TARGET_SLOTS != pass) return 0;
    return 1 + level % GRAY16_TARGET_SLOTS;
}

// 按 UC8159C 的 R10 KPixel 表解释动作码；本驱动设 R50=0x77，即 DDX=1。
static inline uint8_t gray16_source_reg(uint8_t action)
{
    static const uint8_t reg[8] = {0x21, 0x23, 0x24, 0x22, 0x25, 0x26, 0x27, 0x28};
    return reg[action];
}

static inline uint8_t gray16_pack_actions(uint8_t pixels, unsigned pass)
{
    return (gray16_action(pixels >> 4, pass) << 4) | gray16_action(pixels & 15, pass);
}



// 输入温度单位为 1/8 ℃，A24 阈值单位为 1/2 ℃；等于分界值时进入下一温区。
static inline unsigned full_segment(const uint8_t *dump, int eighths)
{
    unsigned t = 0;
    while (t < 9 && eighths >= 4 * dump[25002 + t]) ++t;
    return t;
}

// 取当前温区原厂动作 4 第一相的有效扫描数（本样屏 13～55），作为时长缩放依据。
static inline unsigned full_factory_scans(const uint8_t *dump, unsigned t)
{
    return dump[(t * 8 + 4) * 260 + 5];
}

// T6 基准为 14 扫，按 n/14 四舍五入。其他温区为外推，不能据此认定灰度色准。
static inline unsigned full_scale(unsigned scans, unsigned n)
{
    return (scans * n + 7) / 14;
}

// 只改 B 的 R20/R25/R26 副本：首尾时长同步缩放，激活正负等长，结尾零驱动仍为一扫。
static inline void full_bw_timing(uint8_t *lut, unsigned width, unsigned n)
{
    unsigned p = width - 8;
    lut[p] = lut[2 * width + p] = full_scale(16, n);
    lut[width + p] = lut[width + p + 1] = full_scale(3, n);
}

enum { FULL_HOLD = 16, FULL_VCOM = 17 };

// level 可选 F0～F15、保持槽 R21 或公共电极 R20。擦除与显示各按每状态最多八相打包，
// 中间留一个状态放激活，末尾留一个状态放零驱动；保持槽跟随时序但不发源极脉冲。
static inline void full_gray_table(unsigned n, unsigned level, uint8_t *table)
{
    const unsigned width = level == FULL_VCOM ? 11 : 13;
    const unsigned count = width - 8;
    const unsigned stage = full_scale(16, n);
    const unsigned blocks = (stage + 7) / 8;
    unsigned erase_h = 0, leading_l = 0, final_h = 0;
    if (level > 0 && level < 15) {
        const uint8_t *timing = gray16_timing[level - 1];
        // 先对擦除段的补数取整，再反推 H 时长；这样 n=13 时 F7 与 F8 仍有区别。
        erase_h = n - full_scale(14 - timing[0], n);
        leading_l = full_scale(timing[1], n);
        final_h = full_scale(timing[2], n);
        // 限制末段 H 不超过剩余额度；按整数扫描数配平擦除与显示两段的 H/L 总量。
        if (final_h > n - erase_h) final_h = n - erase_h;
    }

    memset(table, 0, 20 * width);
    for (unsigned scan = 0; scan < stage; ++scan) {
        unsigned e = 0, d = 0;
        if (level == 0 || level == 15) {
            e = level == 0 ? 2 : 1;
            d = level == 0 ? 1 : 2;
        } else if (level < 15) {
            const unsigned pad = stage - n;
            if (scan >= pad) e = scan < pad + erase_h ? 1 : 2;
            if (scan < n) {
                const unsigned first_h_end = leading_l + n - erase_h - final_h;
                d = (scan >= leading_l && scan < first_h_end) || scan >= n - final_h ? 1 : 2;
            }
        }
        const unsigned p = scan % 8;
        uint8_t *erase = table + (scan / 8) * width;
        uint8_t *display = erase + (blocks + 1) * width;
        erase[0] = display[0] = 1;
        erase[count + p] = display[count + p] = 1;
        if (level < 16) {
            unsigned shift = (p % 2 == 0) ? 4 : 0;
            erase[1 + p / 2] |= e << shift;
            display[1 + p / 2] |= d << shift;
        }
    }
    uint8_t *activation = table + blocks * width;
    activation[0] = 6;
    if (level < 16) activation[1] = 0x12;
    activation[count] = activation[count + 1] = full_scale(3, n);
    uint8_t *zero = table + (2 * blocks + 1) * width;
    zero[0] = zero[count] = 1;
}

// 八个常驻槽的有符号扫描数：正为向黑，负为向白，0 为保持。
// 局刷四档 P0/P1/P2/P3 从白底累计 0/3/5/8 扫；名义伏秒只记驱动剂量，不代表实测反射率。
static const int8_t step_scans[8] = {0, 2, 3, 5, 8, -8, -3, -5};
enum { STEP_PASSES = 2 };

// v4 使用固定的 2、1、1、1、1、1、1、1 扫时序；有效脉冲结束后余相填零，所有槽同步结束。
static inline void step_table(unsigned width, unsigned code, uint8_t *table)
{
    int scans = step_scans[code];
    unsigned active = scans < 0 ? -scans : scans;
    unsigned elapsed = 0;
    memset(table, 0, width * 20);
    table[0] = 1;
    for (unsigned phase = 0; phase < 8; ++phase) {
        unsigned duration = phase == 0 ? 2 : 1;
        table[width - 8 + phase] = duration;
        if (width == 13 && elapsed < active)
            table[1 + phase / 2] |= (scans < 0 ? 2u : 1u) << (phase % 2 ? 0 : 4);
        elapsed += duration;
    }
}

static inline uint8_t step_code(unsigned from, unsigned to, unsigned pass)
{
    // 行是旧 P 档，列是目标 P 档，最内层是先后两轮的动作码。相同档位两轮均保持。
    // 例如 P2→P1 走 {7,2}：先向白 5 扫归还旧剂量，再向黑 3 扫写新档；空余轮次保持。
    static const uint8_t route[4][4][STEP_PASSES] = {
        {{0},    {2},       {3},    {4}}, // P0 白
        {{6},    {0},       {6, 3}, {6, 4}}, // P1 浅灰
        {{7},    {7, 2},    {0},    {7, 4}}, // P2 深灰
        {{5},    {5, 2},    {5, 3}, {0}}, // P3 黑
    };
    return route[from][to][pass];
}
