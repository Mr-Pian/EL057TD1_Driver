// Run from the project root using tests/run.sh. Records SPI data emitted through the public HAL.
#include "el057td1.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t frames[8][EL057_GRAY_BYTES], lut[10][260], dump[25031];
static uint8_t partial[EL057_PARTIAL_BYTES], photo[EL057_GRAY_BYTES], bw[EL057_BW_BYTES];
static const uint8_t reg_by_code[] = {0x21, 0x23, 0x24, 0x22, 0x25, 0x26, 0x27, 0x28};
static const int origin[] = {0, 3, 5, 8};
typedef struct {
    uint64_t now;
    unsigned op, offset, nf, status, lut_writes, ons, offs, resets, sleeps, delay_edge;
    bool on, stuck, fail_row;
    unsigned temp;
} mock;
static el057_result_t wr(void *ctx, bool data, const uint8_t *b, size_t n)
{
    mock *m = ctx;
    assert(n);
    if (!data) {
        assert(n == 1);
        m->op = *b;
        switch (*b) {
        case 0x04:
            m->on = true;
            ++m->ons;
            break;
        case 0x02:
            m->on = false;
            ++m->offs;
            break;
        case 0x07:
            ++m->sleeps;
            assert(!m->on);
            break;
        case 0x10:
            assert(m->on && m->nf < 8);
            m->offset = 0;
            break;
        case 0x11:
            assert(m->offset == EL057_GRAY_BYTES && m->on);
            ++m->nf;
            m->delay_edge = 1;
            break;
        case 0x71:
            ++m->status;
            break;
        }
    } else if (m->op == 0x10) {
        if (m->fail_row)
            return EL057_IO;
        assert(m->offset + n <= EL057_GRAY_BYTES);
        memcpy(frames[m->nf] + m->offset, b, n);
        m->offset += n;
    } else if (m->op >= 0x20 && m->op <= 0x29) {
        assert(m->on);
        assert(n == (m->op == 0x20 ? 220u : m->op == 0x29 ? 200u : 260u));
        memcpy(lut[m->op - 0x20], b, n);
        ++m->lut_writes;
    } else if (m->op == 7)
        assert(n == 1 && *b == 0xa5);
    return EL057_OK;
}
static el057_result_t rd(void *ctx, uint8_t *b, size_t n)
{
    mock *m = ctx;
    assert(m->op == 0x40 && n == 2);
    b[0] = m->temp >> 8;
    b[1] = m->temp;
    return EL057_OK;
}
static el057_result_t reset(void *ctx, bool high)
{
    if (!high)
        ++((mock *)ctx)->resets;
    return EL057_OK;
}
static int ready(void *ctx)
{
    mock *m = ctx;
    if (m->op == 0x11) {
        if (m->stuck)
            return 0;
        if (m->delay_edge) {
            --m->delay_edge;
            return 0;
        }
    }
    return 1;
}
static uint64_t ms(void *ctx) { return ((mock *)ctx)->now; }
static void delay(void *ctx, unsigned i) { ((mock *)ctx)->now += i; }
static el057_panel_t *open_test(mock *m, int t)
{
    el057_port_t port = {m, wr, rd, reset, ready, ms, delay};
    el057_config_t c = {t, 0x23};
    el057_panel_t *p = NULL;
    assert(el057_create(&port, &c, dump, sizeof dump, &p) == EL057_OK);
    return p;
}
// Integrate the actual source selectors (all supported modes use bipolar source rails).
static int dose(unsigned code)
{
    uint8_t *tab = lut[reg_by_code[code] - 0x20];
    int net = 0;
    for (unsigned s = 0; s < 20; ++s, tab += 13)
        for (unsigned i = 0; i < 8; ++i) {
            unsigned sel = (tab[1 + i / 2] >> (i % 2 ? 0 : 4)) & 15;
            if (tab[0] && tab[5 + i])
                assert(sel <= 2);
            net += tab[0] * tab[5 + i] * ((sel == 1) - (sel == 2));
        }
    return net;
}
static unsigned action(unsigned f, unsigned x, unsigned y)
{
    uint8_t b = frames[f][y * 300 + x / 2];
    return (b >> (x % 2 ? 0 : 4)) & 15;
}
static void transitions(void)
{
    mock m = {0};
    el057_panel_t *p = open_test(&m, 6);
    uint8_t buf[8];
    el057_rect_t r = {1, 5, 7, 4};
    assert(el057_partial(p, r, buf, sizeof buf, 2) == EL057_STATE && !m.ons);
    assert(el057_partial_begin(p) == EL057_OK && m.nf == 1 && !m.on);
    unsigned writes = 0;
    for (unsigned from = 0; from < 4; ++from) {
        memset(buf, from * 0x55, sizeof buf);
        m.nf = 0;
        assert(el057_partial(p, r, buf, sizeof buf, 2) == EL057_OK);
        for (unsigned to = 0; to < 4; ++to) {
            m.nf = 0;
            memset(buf, to * 0x55, sizeof buf);
            assert(el057_partial(p, r, buf, sizeof buf, 2) == EL057_OK && !m.on);
            unsigned count = from == to ? 0 : (!from || !to) ? 1 : 2;
            assert(m.nf == count);
            if (m.nf) {
                if (!writes)
                    writes = m.lut_writes;
                assert(m.lut_writes == writes);
                for (unsigned y = 0; y < 448; ++y)
                    for (unsigned x = 0; x < 600; ++x) {
                        bool inside = x >= 1 && x < 8 && y >= 5 && y < 9;
                        int net = 0;
                        for (unsigned f = 0; f < count; ++f) {
                            unsigned a = action(f, x, y);
                            if (!inside)
                                assert(!a);
                            if (inside)
                                assert(dose(a) == (!from || f ? origin[to] : -origin[from]));
                            net += dose(a);
                        }
                        assert(net == (inside ? origin[to] - origin[from] : 0));
                    }
            }
            memset(buf, from * 0x55, sizeof buf);
            m.nf = 0;
            assert(el057_partial(p, r, buf, sizeof buf, 2) == EL057_OK);
        }
    }
    assert(el057_partial(p, r, buf, sizeof buf, SIZE_MAX) == EL057_ARGUMENT);
    m.nf = 0;
    assert(el057_sleep(p) == EL057_OK && m.nf == 1 && m.sleeps == 1 && !m.on);
    assert(action(0, 1, 5) == 5 && !action(0, 8, 5));
    assert(el057_destroy(&p) == EL057_OK && !p);
}
static void modes(void)
{
    mock m = {.temp = 0x1900};
    el057_panel_t *p = open_test(&m, -1);
    memset(partial, 0x1b, sizeof partial);
    el057_rect_t all = {0, 0, 600, 448};
    assert(el057_partial(p, all, partial, sizeof partial, 150) == EL057_OK && m.nf == 2);
    for (unsigned x = 0; x < 600; ++x)
        assert(dose(action(1, x, 0)) == origin[x % 4]);
    m.nf = 0;
    assert(el057_gray16(p, photo, sizeof photo) == EL057_OK && m.nf == 5 && !m.on);
    for (unsigned i = 0; i < EL057_GRAY_BYTES; ++i) {
        assert(frames[0][i] == (i % 2 ? 0x75 : 0x06)); // P0,1,2,3 repayment
        assert(frames[1][i] == 0x55);
        for (unsigned pass = 0; pass < 3; ++pass)
            for (unsigned shift = 0; shift <= 4; shift += 4) {
                unsigned f = (photo[i] >> shift) & 15, code = (frames[pass + 2][i] >> shift) & 15;
                assert(code == (f / 7 == pass ? f % 7 + 1 : 0));
            }
    }
    m.nf = 0;
    bw[0] = 0x80;
    assert(el057_bw(p, EL057_BW_FACTORY_FAST, bw, sizeof bw) == EL057_OK && m.nf == 1);
    assert(frames[0][0] == 0x45 && frames[0][1] == 0x55);
    assert(!memcmp(lut[5], dump + 6 * 2080 + 4 * 260, 260));
    m.nf = 0;
    assert(el057_bw(p, EL057_BW_FACTORY_FAST, bw, sizeof bw) == EL057_OK && !m.nf);
    bw[0] = 0x40;
    assert(el057_bw(p, EL057_BW_FACTORY_FAST, bw, sizeof bw) == EL057_OK && frames[0][0] == 0x54 &&
           !frames[0][1]);
    m.nf = 0;
    assert(el057_bw(p, EL057_BW_FULL, bw, sizeof bw) == EL057_OK && frames[0][0] == 0x54 &&
           frames[0][1] == 0x55);
    m.nf = 0;
    assert(el057_clear(p, true) == EL057_OK && frames[0][0] == 0x44 && !m.on);
    assert(el057_destroy(&p) == EL057_OK && !p);
}
static void exit_paths(void)
{
    const el057_rect_t r = {599, 447, 1, 1};
    const uint8_t black = 0xc0;
    for (unsigned path = 0; path < 7; ++path) {
        mock m = {0};
        el057_panel_t *p = open_test(&m, 6);
        assert(el057_partial_begin(p) == EL057_OK);
        assert(el057_partial(p, r, &black, 1, 1) == EL057_OK);
        m.nf = 0;
        switch (path) {
        case 0:
            assert(el057_repay(p) == EL057_OK);
            break;
        case 1:
            assert(el057_clear(p, true) == EL057_OK);
            break;
        case 2:
            assert(el057_bw(p, EL057_BW_FACTORY_FAST, bw, sizeof bw) == EL057_OK);
            break;
        case 3:
            assert(el057_bw(p, EL057_BW_FULL, bw, sizeof bw) == EL057_OK);
            break;
        case 4:
            assert(el057_partial_begin(p) == EL057_OK);
            break;
        case 5:
            assert(el057_sleep(p) == EL057_OK);
            break;
        case 6:
            assert(el057_destroy(&p) == EL057_OK);
            break;
        }
        assert(!m.on && m.nf >= 1 && action(0, 599, 447) == 5);
        for (unsigned i = 0; i < EL057_GRAY_BYTES - 1; ++i)
            assert(frames[0][i] == 0);
        assert(frames[0][EL057_GRAY_BYTES - 1] == 5);
        if (p)
            assert(el057_destroy(&p) == EL057_OK);
    }
}
static void segments(void)
{
    static const int boundary[] = {3, 7, 11, 16, 20, 24, 30, 35, 60};
    mock m = {0};
    el057_panel_t *p = open_test(&m, -1);
    for (unsigned i = 0; i < 9; ++i)
        for (int side = -1; side <= 0; ++side) {
            unsigned t = i + (side == 0);
            m.temp = (boundary[i] * 8 + side) * 32;
            m.nf = 0;
            bw[1] ^= 1;
            assert(el057_bw(p, EL057_BW_FACTORY_FAST, bw, sizeof bw) == EL057_OK);
            for (unsigned slot = 0; slot < 8; ++slot)
                assert(!memcmp(lut[1 + slot], dump + t * 2080 + slot * 260, 260));
            assert(!memcmp(lut[0], dump + 20800 + t * 220, 220));
            assert(!memcmp(lut[9], dump + 23000 + t * 200, 200));
        }
    assert(el057_destroy(&p) == EL057_OK);
}
static void faults(void)
{
    for (unsigned k = 0; k < 3; ++k) {
        mock m = {.temp = 0x1900};
        el057_panel_t *p = open_test(&m, -1);
        m.fail_row = k == 0;
        m.stuck = k == 1;
        if (k == 2)
            m.temp = 0xffff;
        assert(el057_clear(p, false) == (k == 0   ? EL057_IO
                                         : k == 1 ? EL057_TIMEOUT
                                                  : EL057_TEMPERATURE));
        assert(m.offs && !m.on && m.resets >= 2);
        assert(el057_repay(p) == EL057_STATE && el057_destroy(&p) == EL057_STATE && !p);
    }
}
int main(int argc, char **argv)
{
    assert(argc == 3);
    FILE *f = fopen(argv[1], "rb");
    assert(f && fread(dump, 1, sizeof dump, f) == sizeof dump);
    fclose(f);
    f = fopen(argv[2], "rb");
    assert(f && fread(photo, 1, sizeof photo, f) == sizeof photo);
    fclose(f);
    transitions();
    modes();
    exit_paths();
    segments();
    faults();
    puts("PASS public API + wire frames: 16 transitions, odd-x ROI, residency, repayment, full "
         "photo, factory diff, shutdown and faults");
}
