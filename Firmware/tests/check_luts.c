// Feed this harness either the shipping waveforms or the laboratory reference headers.
// Emit tables in register order to compare even unused phases and track timing.
#ifdef BENCH
#include "full_refresh_temperature.h"
#include "gray_step.h"
#else
#include "waveforms.h"
#endif
#include <stdio.h>
#include <assert.h>

static void emit(const uint8_t *table, unsigned width)
{
    assert(fwrite(table, width, 20, stdout) == 20);
}
int main(void)
{
    const unsigned periods[] = {55, 43, 33, 28, 17, 17, 14, 13, 13, 13};
    uint8_t data[260];
    for (unsigned t = 0; t < 10; ++t) {
        for (unsigned track = 0; track < 18; ++track) {
            unsigned w = track == FULL_VCOM ? 11 : 13;
            full_gray_table(periods[t], track, data);
            emit(data, w);
            int net = 0;
            unsigned scans = 0;
            for (unsigned s = 0; s < 20; ++s) {
                const uint8_t *p = data + s * w;
                for (unsigned i = 0; i < 8; ++i) {
                    unsigned bits = w == 13 ? 4 : 2;
                    unsigned sel =
                        (p[1 + i * bits / 8] >> (8 - bits - (i * bits % 8))) & ((1u << bits) - 1);
                    unsigned duration = p[0] * p[w - 8 + i];
                    assert(!duration || sel <= 2);
                    if (track >= 16)
                        assert(!duration || !sel);
                    net += (int)duration * ((sel == 1) - (sel == 2));
                    scans += duration;
                }
            }
            assert(net == 0 && scans > 0);
        }
        for (unsigned i = 0; i < 3; ++i) {
            unsigned w = i == 2 ? 11 : 13;
            memcpy(data, i == 0 ? bw_black_lut : i == 1 ? bw_white_lut : bw_vcom_lut, w * 20);
            full_bw_timing(data, w, periods[t]);
            emit(data, w);
        }
    }
    for (unsigned w = 11; w <= 13; w += 2)
        for (unsigned code = 0; code < 8; ++code) {
            step_table(w, code, data);
            emit(data, w);
        }
    return 0;
}
