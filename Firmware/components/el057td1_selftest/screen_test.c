#include "el057td1_selftest.h"
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

extern const uint8_t wood[] asm("_binary_logs_photo_gray4_start");
extern const uint8_t wood_end[] asm("_binary_logs_photo_gray4_end");

el057_result_t el057_wood_photo(el057_panel_t *panel, bool four_gray)
{
    if ((uintptr_t)wood_end - (uintptr_t)wood != EL057_GRAY_BYTES)
        return EL057_ARGUMENT;
    if (!four_gray)
        return el057_gray16(panel, wood, EL057_GRAY_BYTES);
    uint8_t *partial = malloc(EL057_PARTIAL_BYTES);
    if (!partial)
        return EL057_MEMORY;
    // 两个 F 格式字节恰有四个像素；依光学标尺量化，按原左右顺序打包成一个 P 格式字节。
    for (unsigned i = 0; i < EL057_PARTIAL_BYTES; ++i) {
        unsigned a = wood[i * 2], b = wood[i * 2 + 1];
        partial[i] = (el057_gray_to_partial(a >> 4) << 6) | (el057_gray_to_partial(a & 15) << 4) |
                     (el057_gray_to_partial(b >> 4) << 2) | el057_gray_to_partial(b & 15);
    }
    el057_result_t r =
        el057_partial(panel, (el057_rect_t){0, 0, 600, 448}, partial, EL057_PARTIAL_BYTES, 150);
    free(partial);
    return r;
}

el057_result_t el057_screen_test(el057_panel_t *p)
{
    uint8_t *bw = malloc(EL057_BW_BYTES);
    if (!bw)
        return EL057_MEMORY;
    for (unsigned y = 0; y < 448; ++y)
        for (unsigned x = 0; x < 75; ++x)
            bw[y * 75 + x] = ((x / 5 + y / 40) & 1) ? 255 : 0;
    ESP_LOGI("screen", "B full: checkerboard");
    el057_result_t r = el057_bw(p, EL057_BW_FULL, bw, EL057_BW_BYTES);
    if (r == EL057_OK) {
        vTaskDelay(pdMS_TO_TICKS(2000));
        for (unsigned y = 112; y < 336; ++y)
            for (unsigned x = 20; x < 55; ++x)
                bw[y * 75 + x] ^= 255;
        ESP_LOGI("screen", "Factory fast: invert the central patch");
        r = el057_bw(p, EL057_BW_FACTORY_FAST, bw, EL057_BW_BYTES);
    }
    free(bw);
    if (r != EL057_OK)
        return r;
    vTaskDelay(pdMS_TO_TICKS(2000));
    ESP_LOGI("screen", "PARTIAL4 wood photo");
    r = el057_wood_photo(p, true);
    if (r != EL057_OK)
        return r;
    vTaskDelay(pdMS_TO_TICKS(4000));
    ESP_LOGI("screen", "FULL16 wood photo; repay previous partial image first");
    return el057_wood_photo(p, false);
}
