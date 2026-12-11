#include "el057td1_esp.h"
#include <stdlib.h>
#include <string.h>
#include "esp_timer.h"
#include "esp_clk_tree.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

// 由组件链接进 MCU 固件的 A24 转储，核心直接读取此区并经 SPI 写 LUT。
extern const uint8_t a24[] asm("_binary_panel_a24_bin_start");
extern const uint8_t a24_end[] asm("_binary_panel_a24_bin_end");
struct el057_esp {
    el057_esp_config_t cfg;
    spi_device_handle_t spi;
    el057_panel_t *panel;
    bool bus, pixels;
    int current_hz;
    uint64_t gpios;
};

static el057_result_t translate(esp_err_t e)
{
    if (e == ESP_OK)
        return EL057_OK;
    ESP_LOGE("el057.spi", "%s", esp_err_to_name(e));
    if (e == ESP_ERR_NO_MEM)
        return EL057_MEMORY;
    if (e == ESP_ERR_TIMEOUT)
        return EL057_TIMEOUT;
    return e == ESP_ERR_INVALID_ARG ? EL057_ARGUMENT : EL057_IO;
}
static el057_result_t transfer(el057_esp_t *d, spi_transaction_t *tr, int hz)
{
    if (d->current_hz != hz)
        tr->override_freq_hz = hz;
    esp_err_t e = spi_device_transmit(d->spi, tr);
    d->current_hz = e == ESP_OK ? hz : 0;
    return translate(e);
}
static el057_result_t write_bus(void *ctx, bool data, const uint8_t *bytes, size_t len)
{
    el057_esp_t *d = ctx;
    esp_err_t e = gpio_set_level(d->cfg.dc, data);
    if (e != ESP_OK)
        return translate(e);
    // 用最新命令区分图像和寄存器载荷：仅 0x10 后的数据走 pixel_hz。
    if (!data)
        d->pixels = bytes[0] == 0x10;
    spi_transaction_t tr = {.length = len * 8};
    if (len <= sizeof(tr.tx_data)) {
        tr.flags = SPI_TRANS_USE_TXDATA;
        memcpy(tr.tx_data, bytes, len);
    } else
        tr.tx_buffer = bytes;
    return transfer(d, &tr, data && d->pixels ? d->cfg.pixel_hz : 1000000);
}
static el057_result_t read_bus(void *ctx, uint8_t *out, size_t len)
{
    el057_esp_t *d = ctx;
    if (len > 4)
        return EL057_ARGUMENT;
    esp_err_t e = gpio_set_level(d->cfg.dc, 1);
    if (e != ESP_OK)
        return translate(e);
    // 半双工读回复用 DATA，不接独立 MISO；返回前从事务内的小缓冲区复制结果。
    spi_transaction_t tr = {.rxlength = len * 8, .flags = SPI_TRANS_USE_RXDATA};
    el057_result_t r = transfer(d, &tr, 1000000);
    if (r == EL057_OK)
        memcpy(out, tr.rx_data, len);
    return r;
}
static el057_result_t reset_pin(void *ctx, bool high)
{
    return translate(gpio_set_level(((el057_esp_t *)ctx)->cfg.reset, high));
}
static int ready_pin(void *ctx) { return gpio_get_level(((el057_esp_t *)ctx)->cfg.busy); }
static uint64_t time_ms(void *ctx)
{
    (void)ctx;
    return (uint64_t)esp_timer_get_time() / 1000;
}
static void delay_ms(void *ctx, unsigned ms)
{
    (void)ctx;
    // 加一个 tick，避免短等待因向下取整变成零延时。
    vTaskDelay(pdMS_TO_TICKS(ms) + 1);
}
el057_panel_t *el057_esp_panel(el057_esp_t *d) { return d ? d->panel : NULL; }

static esp_err_t configure(el057_esp_t *d)
{
    const el057_esp_config_t *c = &d->cfg;
    gpio_config_t pins = {.mode = GPIO_MODE_OUTPUT,
                          .pin_bit_mask = (1ULL << c->reset) | (1ULL << c->dc)};
    esp_err_t e = gpio_set_level(c->reset, 1);
    if (e == ESP_OK)
        e = gpio_set_level(c->dc, 0);
    if (e == ESP_OK)
        e = gpio_config(&pins);
    if (e != ESP_OK)
        return e;
    d->gpios = pins.pin_bit_mask;
    pins.pin_bit_mask = 1ULL << c->busy;
    pins.mode = GPIO_MODE_INPUT;
    pins.pull_down_en = GPIO_PULLDOWN_ENABLE;
    e = gpio_config(&pins);
    if (e != ESP_OK)
        return e;
    d->gpios |= pins.pin_bit_mask;
    // 单行含 600 个 4 位动作码，最大事务为 300 字节；D/C 由独立 GPIO 控制。
    spi_bus_config_t bus = {.mosi_io_num = c->data,
                            .sclk_io_num = c->clk,
                            .miso_io_num = -1,
                            .quadwp_io_num = -1,
                            .quadhd_io_num = -1,
                            .data4_io_num = -1,
                            .data5_io_num = -1,
                            .data6_io_num = -1,
                            .data7_io_num = -1,
                            .max_transfer_sz = 300};
    e = spi_bus_initialize(c->host, &bus, SPI_DMA_CH_AUTO);
    if (e != ESP_OK)
        return e;
    d->bus = true;
    spi_device_interface_config_t spi = {
        .clock_source = c->pixel_hz > 10000000 ? SPI_CLK_SRC_XTAL : SPI_CLK_SRC_DEFAULT,
        .clock_speed_hz = 1000000,
        .spics_io_num = c->cs,
        .queue_size = 1,
        .cs_ena_pretrans = 1,
        .cs_ena_posttrans = 1,
        .flags = SPI_DEVICE_HALFDUPLEX | SPI_DEVICE_3WIRE | SPI_DEVICE_NO_DUMMY};
    return spi_bus_add_device(c->host, &spi, &d->spi);
}
el057_result_t el057_esp_close(el057_esp_t **handle)
{
    if (!handle || !*handle)
        return EL057_ARGUMENT;
    el057_esp_t *d = *handle;
    el057_result_t r = d->panel ? el057_destroy(&d->panel) : EL057_OK;
    if (r == EL057_BUSY)
        return r;
    if (d->spi) {
        esp_err_t e = spi_bus_remove_device(d->spi);
        if (e != ESP_OK)
            return translate(e);
        d->spi = NULL;
    }
    if (d->bus) {
        esp_err_t e = spi_bus_free(d->cfg.host);
        if (e != ESP_OK)
            return translate(e);
    }
    for (int i = 0; i < GPIO_NUM_MAX; ++i)
        if (d->gpios & (1ULL << i))
            gpio_reset_pin(i);
    free(d);
    *handle = NULL;
    return r;
}
el057_result_t el057_esp_open(const el057_esp_config_t *cfg, el057_esp_t **out)
{
    if (!out)
        return EL057_ARGUMENT;
    *out = NULL;
    if (!cfg || cfg->host != SPI2_HOST || cfg->pixel_hz <= 0 || cfg->pixel_hz > 24000000)
        return EL057_ARGUMENT;
    // 超过默认上限时仅允许样板试过的组合：48 MHz 晶振二分频得到 24 MHz。
    if (cfg->pixel_hz > 10000000) {
        uint32_t xtal = 0;
        if (esp_clk_tree_src_get_freq_hz(SOC_MOD_CLK_XTAL, ESP_CLK_TREE_SRC_FREQ_PRECISION_CACHED,
                                         &xtal) != ESP_OK ||
            xtal != 48000000 || cfg->pixel_hz != 24000000)
            return EL057_ARGUMENT;
    }
    gpio_num_t pins[] = {cfg->clk, cfg->data, cfg->cs, cfg->dc, cfg->reset, cfg->busy};
    uint64_t used = 0;
    for (unsigned i = 0; i < sizeof pins / sizeof pins[0]; ++i) {
        int pin = pins[i];
        if (!GPIO_IS_VALID_GPIO(pin) || (i < 5 && !GPIO_IS_VALID_OUTPUT_GPIO(pin)) ||
            (used & (1ULL << pin)))
            return EL057_ARGUMENT;
        used |= 1ULL << pin;
    }
    el057_esp_t *d = calloc(1, sizeof(*d));
    if (!d)
        return EL057_MEMORY;
    d->cfg = *cfg;
    el057_port_t io = {d, write_bus, read_bus, reset_pin, ready_pin, time_ms, delay_ms};
    el057_result_t r =
        el057_create(&io, &cfg->panel, a24, (uintptr_t)a24_end - (uintptr_t)a24, &d->panel);
    if (r == EL057_OK)
        r = translate(configure(d));
    if (r != EL057_OK) {
        el057_esp_close(&d);
        return r;
    }
    *out = d;
    return EL057_OK;
}
