#pragma once
#include "el057td1.h"
#include "driver/spi_master.h"
#include "driver/gpio.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct el057_esp el057_esp_t;

// 按照下面这个结构体定义屏幕对象
typedef struct {
    spi_host_device_t host;
    gpio_num_t clk, data, cs, dc, reset, busy;
    // 图像载荷时钟；命令、LUT 数据及温度读回均使用 1 MHz。
    int pixel_hz;
    el057_config_t panel;
} el057_esp_config_t;

// 作者的默认配置
#define EL057_ESP_DEFAULT                                                                          \
    {SPI2_HOST,  GPIO_NUM_4,  GPIO_NUM_5, GPIO_NUM_6,          GPIO_NUM_8,                         \
     GPIO_NUM_9, GPIO_NUM_10, 24000000,   EL057_CONFIG_DEFAULT}

/** 独占配置的 SPI2 总线并创建面板句柄；即使绘制失败，也应调用 close 释放资源。 */
el057_result_t el057_esp_open(const el057_esp_config_t *, el057_esp_t **out);
// 借用核心句柄供绘图使用，其生命周期由 ESP 适配器管理。
el057_panel_t *el057_esp_panel(el057_esp_t *);
// 在 SPI/GPIO 仍可用时先销毁核心句柄，再释放硬件资源。
el057_result_t el057_esp_close(el057_esp_t **);
#ifdef __cplusplus
}
#endif
