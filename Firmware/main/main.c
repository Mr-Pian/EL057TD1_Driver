#include "el057td1_esp.h"
#include "touch_demo.h"
#include "esp_log.h"
#include "sdkconfig.h"

// 使用menuconfig切换程序

void app_main(void)
{
    el057_esp_config_t cfg = EL057_ESP_DEFAULT;
    el057_esp_t *board = NULL;
    el057_result_t r = el057_esp_open(&cfg, &board);
    if (r == EL057_OK) {
#if CONFIG_EL057_DEMO_INKPAD
        r = touch_demo(el057_esp_panel(board), TOUCH_INKPAD);
#elif CONFIG_EL057_DEMO_CALIBRATE
        r = touch_demo(el057_esp_panel(board), TOUCH_CURSOR);
#else
        r = el057_screen_test(el057_esp_panel(board));
#endif
        el057_result_t off = el057_esp_close(&board);
        if (off != EL057_OK)
            ESP_LOGE("screen", "shutdown: %s", el057_result_name(off));
    }
    ESP_LOGI("screen", "result: %s", el057_result_name(r));
}
