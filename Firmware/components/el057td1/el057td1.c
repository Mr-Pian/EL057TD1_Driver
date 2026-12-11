#define EL057TD1_IMPLEMENTATION
#include "el057td1.h"
#include "waveforms.h"
#include <stdlib.h>

#define TRY(expr)                                                                                  \
    do {                                                                                           \
        el057_result_t err_ = (expr);                                                              \
        if (err_ != EL057_OK)                                                                      \
            return err_;                                                                           \
    } while (0)

static const el057_rect_t screen = {0, 0, EL057_WIDTH, EL057_HEIGHT};
typedef el057_result_t result;
typedef el057_panel_t panel;

const char *el057_result_name(result r)
{
    static const char *const names[] = {
        "ok",      "invalid argument",      "out of memory", "I/O error",
        "timeout", "invalid display state", "busy",          "invalid temperature"};
    return (unsigned)r < sizeof(names) / sizeof(names[0]) ? names[r] : "unknown error";
}

uint8_t el057_gray_to_partial(uint8_t f) { return f <= 2 ? 3 : f <= 7 ? 2 : f <= 11 ? 1 : 0; }

result el057_create(const el057_port_t *io, const el057_config_t *cfg, const uint8_t *a24,
                    size_t length, panel **out)
{
    if (!out)
        return EL057_ARGUMENT;
    *out = NULL;
    if (!io || !cfg || !a24 || !io->write || !io->reset || !io->ready || !io->ms || !io->delay_ms ||
        cfg->segment < -1 || cfg->segment > 9 || (cfg->segment < 0 && !io->read) ||
        cfg->vcom > 0x3f || length != 25031)
        return EL057_ARGUMENT;
    // LUT 偏移和温区表均按这一份转储解释，只接受已知长度和校验值。
    uint32_t crc = UINT32_MAX;
    for (size_t n = 0; n < length; ++n) {
        crc ^= a24[n];
        for (unsigned i = 0; i < 8; ++i)
            crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0);
    }
    if (~crc != UINT32_C(0xd862a1dc))
        return EL057_ARGUMENT;
    panel *p = calloc(1, sizeof(*p));
    if (!p)
        return EL057_MEMORY;
    p->io = *io;
    p->cfg = *cfg;
    p->a24 = a24;
    atomic_init(&p->locked, false);
    *out = p;
    return EL057_OK;
}

static result acquire(panel *p)
{
    if (!p)
        return EL057_ARGUMENT;
    if (atomic_exchange(&p->locked, true))
        return EL057_BUSY;
    if (p->fault) {
        atomic_store(&p->locked, false);
        return EL057_STATE;
    }
    return EL057_OK;
}

static result cmd(panel *p, uint8_t op) { return p->io.write(p->io.ctx, false, &op, 1); }
static result reg(panel *p, uint8_t op, const uint8_t *data, size_t len)
{
    TRY(cmd(p, op));
    return p->io.write(p->io.ctx, true, data, len);
}

static result wait_pin(panel *p, int level, unsigned timeout)
{
    uint64_t start = p->io.ms(p->io.ctx);
    for (;;) {
        int ready = p->io.ready(p->io.ctx);
        if (ready < 0)
            return EL057_IO;
        if (ready == level)
            return EL057_OK;
        if (p->io.ms(p->io.ctx) - start >= timeout)
            return EL057_TIMEOUT;
        p->io.delay_ms(p->io.ctx, 1);
    }
}
static result power(panel *p, bool on)
{
    if (on == p->powered)
        return EL057_OK;
    if (on)
        p->powered = true; // 即使 SPI 报错，开高压命令也可能已送达；清理路径仍须尝试关高压。
    TRY(cmd(p, on ? 0x04 : 0x02));
    p->io.delay_ms(p->io.ctx, 20);
    TRY(cmd(p, 0x71));
    TRY(wait_pin(p, 1, 30000));
    p->powered = on;
    return EL057_OK;
}
static result start(panel *p)
{
    if (!p->initialized) {
        TRY(p->io.reset(p->io.ctx, false));
        p->io.delay_ms(p->io.ctx, 1000);
        TRY(p->io.reset(p->io.ctx, true));
        p->io.delay_ms(p->io.ctx, 1000);
        TRY(cmd(p, 0x71));
        TRY(wait_pin(p, 1, 30000));
        p->io.delay_ms(p->io.ctx, 200);
        // 样屏初始化序列；0x82 使用配置的 VCOM，0x61 的两组大端数分别为 600 和 448。
        const struct {
            uint8_t op, len, data[4];
        } seq[] = {{1, 2, {0x37, 0}},
                   {0, 2, {0xef, 0x88}},
                   {0x30, 1, {0x3a}},
                   {0x82, 1, {p->cfg.vcom}},
                   {6, 3, {0xc7, 0xcc, 0x15}},
                   {0x50, 1, {0x77}},
                   {0x60, 1, {0x22}},
                   {0x65, 1, {0}},
                   {0x61, 4, {2, 0x58, 1, 0xc0}}};
        for (unsigned i = 0; i < sizeof(seq) / sizeof(seq[0]); ++i)
            TRY(reg(p, seq[i].op, seq[i].data, seq[i].len));
        p->initialized = true;
        TRY(power(p, true));
        p->io.delay_ms(p->io.ctx, 200); // 复位后的首次升压保留稳定时间。
        return EL057_OK;
    }
    return power(p, true);
}
static result temperature(panel *p, unsigned *segment)
{
    if (p->cfg.segment >= 0) {
        *segment = (unsigned)p->cfg.segment;
        return EL057_OK;
    }
    TRY(reg(p, 0x41, (const uint8_t[]){0x80}, 1));
    TRY(cmd(p, 0x40));
    int initial = p->io.ready(p->io.ctx);
    if (initial < 0)
        return EL057_IO;
    p->io.delay_ms(p->io.ctx, 11);
    int after = p->io.ready(p->io.ctx);
    if (after < 0)
        return EL057_IO;
    TRY(wait_pin(p, 1, 2000));
    uint8_t bytes[2];
    TRY(p->io.read(p->io.ctx, bytes, 2));
    unsigned word = (unsigned)bytes[0] << 8 | bytes[1];
    if (word == 0xffff || (!word && initial && after))
        return EL057_TEMPERATURE;
    // 高 11 位为有符号温度，单位 1/8 ℃；先作符号扩展再查温区。
    int eighths = (int)(word >> 5);
    if (eighths >= 1024)
        eighths -= 2048;
    *segment = full_segment(p->a24, eighths);
    return EL057_OK;
}

static result load_bank(panel *p, enum lut_bank bank, unsigned t)
{
    // 常规关高压不清 LUT。全刷按温区缓存；局刷八槽用固定时序。
    if (p->bank == bank && (bank == STEPS || p->bank_segment == t))
        return EL057_OK;
    uint8_t table[260];
    for (unsigned op = 0x20; op <= 0x29; ++op) {
        unsigned width = op == 0x20 ? 11 : op == 0x29 ? 10 : 13;
        const uint8_t *src = table;
        // 每表 20 个状态。0x29 沿用原厂温区数据；0x20 为 VCOM，0x21～0x28 为源极槽。
        if (op == 0x29)
            src = p->a24 + 23000 + 200 * t;
        else if (bank == FACTORY) {
            src = op == 0x20 ? p->a24 + 20800 + 220 * t : p->a24 + 2080 * t + 260 * (op - 0x21);
        } else if (bank == B_FULL) {
            const uint8_t *bw = op == 0x20   ? bw_vcom_lut
                                : op == 0x25 ? bw_black_lut
                                : op == 0x26 ? bw_white_lut
                                             : NULL;
            if (bw) {
                memcpy(table, bw, width * 20);
                full_bw_timing(table, width, full_factory_scans(p->a24, t));
            } else
                memset(table, 0, width * 20);
        } else {
            unsigned code = 0;
            if (op != 0x20)
                while (gray16_source_reg(code) != op)
                    ++code;
            step_table(width, code, table);
        }
        TRY(reg(p, op, src, width * 20));
    }
    p->bank = bank;
    p->bank_segment = t;
    return EL057_OK;
}

static result trigger(panel *p)
{
    // 以 0x11 结束数据传输并等待本轮刷新；先等 BUSY 拉低，避免把触发前的高电平当作完成。
    TRY(cmd(p, 0x11));
    TRY(wait_pin(p, 0, 1000));
    return wait_pin(p, 1, 30000);
}
static result send_row(panel *p) { return p->io.write(p->io.ctx, true, p->row, sizeof(p->row)); }
static result solid(panel *p, unsigned t, bool black)
{
    TRY(load_bank(p, B_FULL, t));
    memset(p->row, black ? 0x44 : 0x55, sizeof(p->row));
    TRY(cmd(p, 0x10));
    for (unsigned y = 0; y < EL057_HEIGHT; ++y)
        TRY(send_row(p));
    TRY(trigger(p));
    memset(p->shown, black ? 0xff : 0, sizeof(p->shown));
    p->image = MONO;
    return EL057_OK;
}

static unsigned gray2(const uint8_t *row, unsigned x)
{
    return (row[x / 4] >> (6 - 2 * (x % 4))) & 3;
}
static void put2(uint8_t *row, unsigned x, unsigned level)
{
    unsigned shift = 6 - 2 * (x % 4);
    row[x / 4] = (row[x / 4] & ~(3u << shift)) | (level << shift);
}

static result patch(panel *p, el057_rect_t r, const uint8_t *pixels, size_t stride)
{
    // 空目标表示归还到 P0 白。两轮都按同一份旧账选择动作，全部成功才提交新账。
    for (unsigned pass = 0; pass < STEP_PASSES; ++pass) {
        bool sending = false;
        for (unsigned y = r.y; y < r.y + r.height; ++y) {
            const uint8_t *old = p->shown + y * (EL057_WIDTH / 4);
            const uint8_t *target = pixels ? pixels + (y - r.y) * stride : NULL;
            memset(p->row, 0, sizeof(p->row));
            bool active = false;
            for (unsigned x = r.x; x < r.x + r.width; ++x) {
                unsigned code = step_code(gray2(old, x), target ? gray2(target, x - r.x) : 0, pass);
                p->row[x / 2] |= code << (x % 2 ? 0 : 4);
                active |= code != 0;
            }
            // 首个有效动作才开始发帧；此后必须补齐整帧，矩形外填保持码 0。
            if (active && !sending) {
                static const uint8_t blank[EL057_WIDTH / 2] = {0};
                TRY(start(p));
                TRY(load_bank(p, STEPS, p->bank_segment));
                TRY(cmd(p, 0x10));
                for (unsigned k = 0; k < y; ++k)
                    TRY(p->io.write(p->io.ctx, true, blank, sizeof(blank)));
                sending = true;
            }
            if (sending)
                TRY(send_row(p));
        }
        if (sending) {
            memset(p->row, 0, sizeof(p->row));
            for (unsigned y = r.y + r.height; y < EL057_HEIGHT; ++y)
                TRY(send_row(p));
            TRY(trigger(p));
        }
    }
    for (unsigned y = 0; y < r.height; ++y) {
        uint8_t *old = p->shown + (r.y + y) * (EL057_WIDTH / 4);
        for (unsigned x = 0; x < r.width; ++x)
            put2(old, r.x + x, pixels ? gray2(pixels + y * stride, x) : 0);
    }
    return EL057_OK;
}

static result repay(panel *p)
{
    if (p->image == PARTIAL) {
        TRY(patch(p, screen, NULL, 0));
        p->image = MONO;
    }
    return EL057_OK;
}
static result finish(panel *p, result err)
{
    // 每次绘制结束都关高压。传输中断后无法判断哪些像素已受驱动，旧账不可再用于差分。
    result off = power(p, false);
    if (off != EL057_OK || (err != EL057_OK && err != EL057_STATE)) {
        p->fault = true;
        p->image = UNKNOWN;
        p->io.reset(p->io.ctx, false);
    }
    atomic_store(&p->locked, false);
    return off != EL057_OK ? off : err;
}

static result white_or_black(panel *p, bool black)
{
    TRY(repay(p));
    TRY(start(p));
    unsigned t;
    TRY(temperature(p, &t));
    return solid(p, t, black);
}
result el057_clear(panel *p, bool black)
{
    TRY(acquire(p));
    return finish(p, white_or_black(p, black));
}
result el057_partial_begin(panel *p)
{
    TRY(acquire(p));
    result err = white_or_black(p, false);
    if (err == EL057_OK)
        p->image = PARTIAL;
    return finish(p, err);
}
result el057_partial(panel *p, el057_rect_t r, const uint8_t *pixels, size_t len, size_t stride)
{
    if (!pixels || !r.width || !r.height || r.width > EL057_WIDTH || r.height > EL057_HEIGHT ||
        r.x > EL057_WIDTH - r.width || r.y > EL057_HEIGHT - r.height)
        return EL057_ARGUMENT;
    size_t bytes = (r.width + 3) / 4;
    if (stride < bytes || len < bytes || (r.height - 1) > (len - bytes) / stride)
        return EL057_ARGUMENT;
    TRY(acquire(p));
    result err = EL057_OK;
    if (p->image != PARTIAL) {
        if (r.width != EL057_WIDTH || r.height != EL057_HEIGHT)
            err = EL057_STATE;
        else
            err = white_or_black(p, false);
    }
    if (err == EL057_OK) {
        p->image = PARTIAL;
        err = patch(p, r, pixels, stride);
    }
    return finish(p, err);
}
result el057_repay(panel *p)
{
    TRY(acquire(p));
    return finish(p, repay(p));
}
static result mono_frame(panel *p, el057_bw_mode_t mode, const uint8_t *bits)
{
    // 已知黑白底图时先判断整帧是否相同；相同则省去升压和发送。
    if (mode == EL057_BW_FACTORY_FAST && p->image == MONO) {
        size_t x = 0;
        for (; x < (size_t)EL057_WIDTH * EL057_HEIGHT; ++x)
            if (gray2(p->shown, x) != 3u * ((bits[x / 8] >> (7 - x % 8)) & 1u))
                break;
        if (x == (size_t)EL057_WIDTH * EL057_HEIGHT)
            return EL057_OK;
    }
    TRY(repay(p));
    TRY(start(p));
    unsigned t;
    TRY(temperature(p, &t));
    TRY(load_bank(p, mode == EL057_BW_FULL ? B_FULL : FACTORY, t));
    TRY(cmd(p, 0x10));
    for (unsigned y = 0; y < EL057_HEIGHT; ++y) {
        uint8_t *old = p->shown + y * (EL057_WIDTH / 4);
        memset(p->row, 0, sizeof(p->row));
        for (unsigned x = 0; x < EL057_WIDTH; ++x) {
            unsigned black = (bits[y * (EL057_WIDTH / 8) + x / 8] >> (7 - x % 8)) & 1;
            if (mode != EL057_BW_FACTORY_FAST || p->image != MONO || gray2(old, x) != black * 3)
                p->row[x / 2] |= (black ? 4 : 5) << (x % 2 ? 0 : 4);
            put2(old, x, black * 3);
        }
        TRY(send_row(p));
    }
    TRY(trigger(p));
    p->image = MONO;
    return EL057_OK;
}
result el057_bw(panel *p, el057_bw_mode_t mode, const uint8_t *bits, size_t len)
{
    if (!bits || len < EL057_BW_BYTES || (mode != EL057_BW_FULL && mode != EL057_BW_FACTORY_FAST))
        return EL057_ARGUMENT;
    TRY(acquire(p));
    return finish(p, mono_frame(p, mode, bits));
}

static result gray_photo(panel *p, const uint8_t *pixels)
{
    TRY(repay(p));
    TRY(start(p));
    unsigned t;
    TRY(temperature(p, &t));
    // 全刷灰度以统一白底为起点，不需要记录每个像素原先的灰度。
    TRY(solid(p, t, false));
    const unsigned n = full_factory_scans(p->a24, t);
    uint8_t table[260], pairs[256];
    p->bank = NO_BANK;
    full_gray_table(n, FULL_VCOM, table);
    TRY(reg(p, 0x20, table, 220));
    full_gray_table(n, FULL_HOLD, table);
    TRY(reg(p, GRAY16_HOLD_REG, table, 260));
    // 一个槽固定保持，七个槽装目标灰阶：三轮分别写 F0～6、F7～13、F14～15。
    // pairs 把两个输入灰阶译为两个动作码，不属于本轮的像素保持。
    for (unsigned pass = 0; pass < 3; ++pass) {
        unsigned first = pass * GRAY16_TARGET_SLOTS;
        for (unsigned f = first; f < 16 && f < first + GRAY16_TARGET_SLOTS; ++f) {
            full_gray_table(n, f, table);
            TRY(reg(p, gray16_source_reg(gray16_action(f, pass)), table, 260));
        }
        for (unsigned b = 0; b < 256; ++b)
            pairs[b] = gray16_pack_actions(b, pass);
        TRY(cmd(p, 0x10));
        for (unsigned y = 0; y < EL057_HEIGHT; ++y) {
            for (unsigned b = 0; b < sizeof(p->row); ++b)
                p->row[b] = pairs[pixels[y * sizeof(p->row) + b]];
            TRY(send_row(p));
        }
        TRY(trigger(p));
    }
    p->image = GRAY;
    return EL057_OK;
}
result el057_gray16(panel *p, const uint8_t *pixels, size_t len)
{
    if (!pixels || len < EL057_GRAY_BYTES)
        return EL057_ARGUMENT;
    TRY(acquire(p));
    return finish(p, gray_photo(p, pixels));
}

result el057_sleep(panel *p)
{
    TRY(acquire(p));
    result err = repay(p);
    if (err == EL057_OK)
        err = power(p, false);
    if (err == EL057_OK && p->initialized) {
        p->io.delay_ms(p->io.ctx, 200);
        err = reg(p, 7, (const uint8_t[]){0xa5}, 1);
        p->initialized = false;
        p->bank = NO_BANK;
    }
    return finish(p, err);
}
result el057_destroy(panel **handle)
{
    if (!handle || !*handle)
        return EL057_ARGUMENT;
    panel *p = *handle;
    result err = el057_sleep(p);
    if (err == EL057_BUSY)
        return err;
    free(p);
    *handle = NULL;
    return err;
}
