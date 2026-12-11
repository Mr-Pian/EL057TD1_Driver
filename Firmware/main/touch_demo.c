// Optional Rev A touch example. Kept outside the portable display component.
#include "touch_demo.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include <stdatomic.h>
#include "esp_log.h"
#include "freertos/task.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { SDA = 2, SCL = 3, INTB = 7, RSTB = 0 };
typedef struct {
    int x, y;
} point;
typedef struct {
    unsigned n;
    point pt[2];
} contacts;
typedef struct {
    i2c_master_bus_handle_t bus;
    i2c_master_dev_handle_t dev;
} touch;
static const point targets[] = {{42, 42}, {557, 42}, {557, 405}, {42, 405}, {300, 224}};

static esp_err_t touch_open(touch *t)
{
    gpio_config_t irq = {.pin_bit_mask = 1ULL << INTB, .mode = GPIO_MODE_INPUT};
    esp_err_t e = gpio_config(&irq);
    gpio_config_t rst = {.pin_bit_mask = 1ULL << RSTB, .mode = GPIO_MODE_INPUT_OUTPUT_OD};
    if (e == ESP_OK)
        e = gpio_set_level(RSTB, 0);
    if (e == ESP_OK)
        e = gpio_config(&rst);
    if (e != ESP_OK)
        return e;
    vTaskDelay(pdMS_TO_TICKS(21));
    e = gpio_set_level(RSTB, 1);
    if (e != ESP_OK)
        return e;
    ESP_LOGI("touch", "Keep fingers off for 5 seconds");
    vTaskDelay(pdMS_TO_TICKS(5000));
    if (!gpio_get_level(RSTB))
        return ESP_ERR_INVALID_STATE;
    i2c_master_bus_config_t b = {.i2c_port = I2C_NUM_0,
                                 .sda_io_num = SDA,
                                 .scl_io_num = SCL,
                                 .clk_source = I2C_CLK_SRC_DEFAULT,
                                 .glitch_ignore_cnt = 7};
    e = i2c_new_master_bus(&b, &t->bus);
    if (e != ESP_OK)
        return e;
    i2c_device_config_t dev = {.dev_addr_length = I2C_ADDR_BIT_LEN_7,
                               .device_address = 0x15,
                               .scl_speed_hz = 100000,
                               .scl_wait_us = 1500000};
    return i2c_master_bus_add_device(t->bus, &dev, &t->dev);
}

static el057_result_t poll_contacts(touch *t, contacts *f, const atomic_bool *stop)
{
    for (;;) {
        if (stop && atomic_load(stop))
            return EL057_STATE;
        if (gpio_get_level(INTB)) {
            vTaskDelay(1);
            continue;
        }
        uint8_t b[21];
        if (i2c_master_receive(t->dev, b, sizeof(b), 1800) != ESP_OK)
            return EL057_IO;
        if (b[0] != 0x5a || b[7] > 3) {
            vTaskDelay(1);
            continue;
        }
        f->n = 0;
        for (unsigned slot = 0; slot < 2; ++slot)
            if (b[7] & (1 << slot)) {
                const uint8_t *v = b + 1 + slot * 3;
                f->pt[f->n++] = (point){((v[0] & 0xf0) << 4) | v[1], ((v[0] & 15) << 8) | v[2]};
            }
        return EL057_OK;
    }
}
static el057_result_t read_contacts(touch *t, contacts *f)
{
    return poll_contacts(t, f, NULL);
}

static void mark(uint8_t *bw, point c)
{
    for (int d = -12; d <= 12; ++d) {
        int x = c.x + d, y = c.y + d;
        if (x >= 0 && x < 600)
            bw[c.y * 75 + x / 8] |= 0x80 >> (x % 8);
        if (y >= 0 && y < 448)
            bw[y * 75 + c.x / 8] |= 0x80 >> (c.x % 8);
    }
}
static point map_point(const double coeff[2][3], point raw)
{
    int xy[2];
    for (unsigned j = 0; j < 2; ++j) {
        int limit = j ? 447 : 599;
        double v = coeff[j][0] + raw.x * coeff[j][1] + raw.y * coeff[j][2];
        xy[j] = (int)(fmin(fmax(v, 0), limit) + 0.5);
    }
    return (point){xy[0], xy[1]};
}
static bool fit(const point raw[5], double coeff[2][3])
{
    double mx = 0, my = 0, xx = 0, yy = 0, xy = 0;
    for (int i = 0; i < 5; ++i) {
        mx += raw[i].x / 5.;
        my += raw[i].y / 5.;
    }
    for (int i = 0; i < 5; ++i) {
        double x = raw[i].x - mx, y = raw[i].y - my;
        xx += x * x;
        yy += y * y;
        xy += x * y;
    }
    double det = xx * yy - xy * xy;
    if (xx < 4096 || yy < 4096 || det < 0.04 * xx * yy)
        return false;
    for (int j = 0; j < 2; ++j) {
        double xt = 0, yt = 0, mean = 0;
        for (int i = 0; i < 5; ++i) {
            int v = j ? targets[i].y : targets[i].x;
            xt += (raw[i].x - mx) * v;
            yt += (raw[i].y - my) * v;
            mean += v / 5.;
        }
        coeff[j][1] = (yy * xt - xy * yt) / det;
        coeff[j][2] = (xx * yt - xy * xt) / det;
        coeff[j][0] = mean - mx * coeff[j][1] - my * coeff[j][2];
    }
    for (int i = 0; i < 5; ++i) {
        double dx = coeff[0][0] + coeff[0][1] * raw[i].x + coeff[0][2] * raw[i].y - targets[i].x;
        double dy = coeff[1][0] + coeff[1][1] * raw[i].x + coeff[1][2] * raw[i].y - targets[i].y;
        if (dx * dx + dy * dy > 900)
            return false;
    }
    return true;
}
enum { HEADER_ROWS = 72, STRIDE = EL057_WIDTH / 4 };
extern const uint8_t pad_header[] asm("_binary_inkpad_mono_start");
extern const uint8_t pad_header_end[] asm("_binary_inkpad_mono_end");

typedef struct {
    touch *input;
    QueueHandle_t queue;
    SemaphoreHandle_t done;
    atomic_bool stop;
} pad_reader;

typedef struct {
    contacts frame;
    el057_result_t result;
} pad_report;

// 显示等待 BUSY 时仍须读取触点，包括抬手包，否则两笔会被连在一起。
static void sample_pad(void *arg)
{
    pad_reader *reader = arg;
    while (!atomic_load(&reader->stop)) {
        pad_report report = {0};
        report.result = poll_contacts(reader->input, &report.frame, &reader->stop);
        while (!atomic_load(&reader->stop) &&
               !xQueueSend(reader->queue, &report, pdMS_TO_TICKS(20) + 1)) {
            // 保留事件顺序，退出时允许写满的队列被取消。
        }
        if (report.result != EL057_OK)
            break;
    }
    xSemaphoreGive(reader->done);
    vTaskDelete(NULL);
}

// 连续采样点之间画实线。只写入 P3，标题区受保护。
static bool draw_stroke(uint8_t *image, point a, point b)
{
    bool changed = false;
    int dx = abs(b.x - a.x), dy = -abs(b.y - a.y);
    int sx = a.x < b.x ? 1 : -1, sy = a.y < b.y ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        for (int y = -2; y <= 2; ++y) {
            for (int x = -2; x <= 2; ++x) {
                int px = a.x + x, py = a.y + y;
                if (x*x + y*y > 4 || px < 0 || px >= EL057_WIDTH ||
                    py < HEADER_ROWS || py >= EL057_HEIGHT)
                    continue;
                uint8_t *byte = image + py * STRIDE + px / 4;
                uint8_t mask = 3u << (6 - 2 * (px % 4));
                changed |= (*byte & mask) != mask;
                *byte |= mask;
            }
        }
        if (a.x == b.x && a.y == b.y)
            return changed;
        int twice = 2 * err;
        if (twice >= dy) { err += dy; a.x += sx; }
        if (twice <= dx) { err += dx; a.y += sy; }
    }
}

static el057_result_t paint_pad(el057_panel_t *p, QueueHandle_t queue, uint8_t *image,
                                const double coeff[2][3])
{
    bool down = false, clearing = false;
    point last = {0};
    const el057_rect_t area = {0, HEADER_ROWS, EL057_WIDTH, EL057_HEIGHT - HEADER_ROWS};
    for (;;) {
        pad_report msg;
        xQueueReceive(queue, &msg, portMAX_DELAY);
        bool changed = false;
        do {
            if (msg.result != EL057_OK)
                return msg.result;
            if (msg.frame.n == 2 && !clearing) {
                memset(image + HEADER_ROWS * STRIDE, 0, area.height * STRIDE);
                down = false;
                clearing = changed = true;
                break;
            }
            if (!msg.frame.n)
                clearing = false;
            if (msg.frame.n != 1 || clearing) {
                down = false;
                continue;
            }
            point at = map_point(coeff, msg.frame.pt[0]);
            if (at.y < HEADER_ROWS) {
                down = false;
                continue;
            }
            changed |= draw_stroke(image, down ? last : at, at);
            last = at;
            down = true;
        } while (xQueueReceive(queue, &msg, 0));
        if (changed) {
            // 清笔迹也是一次 P3→P0 的差分，驱动按像素归还，标题保持。
            el057_result_t r = el057_partial(p, area, image + HEADER_ROWS * STRIDE,
                                             area.height * STRIDE, STRIDE);
            if (r != EL057_OK)
                return r;
        }
    }
}

static el057_result_t run_inkpad(touch *t, el057_panel_t *p)
{
    static const point anchors[] = {{1273,91},{1278,1779},{124,1804},{91,117},{710,930}};
    double coeff[2][3];
    if (!fit(anchors, coeff) ||
        (uintptr_t)pad_header_end - (uintptr_t)pad_header != HEADER_ROWS * EL057_WIDTH / 8)
        return EL057_ARGUMENT;

    uint8_t *image = calloc(1, EL057_PARTIAL_BYTES);
    pad_reader reader = {.input = t};
    atomic_init(&reader.stop, false);
    reader.queue = xQueueCreate(64, sizeof(pad_report));
    reader.done = xSemaphoreCreateBinary();
    el057_result_t r = EL057_MEMORY;
    if (image && reader.queue && reader.done) {
        for (unsigned i = 0; i < HEADER_ROWS * EL057_WIDTH; ++i)
            if (pad_header[i / 8] & (0x80u >> (i % 8)))
                image[i / 4] |= 3u << (6 - 2 * (i % 4));
        r = el057_partial(p, (el057_rect_t){0, 0, EL057_WIDTH, EL057_HEIGHT},
                          image, EL057_PARTIAL_BYTES, STRIDE);
        if (r == EL057_OK) {
            if (xTaskCreate(sample_pad, "ink_input", 4096, &reader, 4, NULL) == pdPASS) {
                ESP_LOGI("touch", "INKPAD READY: one finger draws; two fingers clear");
                r = paint_pad(p, reader.queue, image, coeff);
                atomic_store(&reader.stop, true);
                xSemaphoreTake(reader.done, portMAX_DELAY);
            } else {
                r = EL057_MEMORY;
            }
        }
    }
    if (reader.done) vSemaphoreDelete(reader.done);
    if (reader.queue) vQueueDelete(reader.queue);
    free(image);
    return r;
}

static el057_result_t calibrate_cursor(touch *t, el057_panel_t *p, uint8_t *bw)
{
    point raw[5];
    double coeff[2][3];
    for (unsigned i = 0; i < 5; ++i) {
        memset(bw, 0, EL057_BW_BYTES);
        mark(bw, targets[i]);
        el057_result_t r = el057_bw(p, EL057_BW_FACTORY_FAST, bw, EL057_BW_BYTES);
        if (r != EL057_OK)
            return r;
        ESP_LOGI("touch", "Target %u/5: tap cross and release", i + 1);
        bool held = false, invalid = false;
        for (;;) {
            contacts f;
            r = read_contacts(t, &f);
            if (r != EL057_OK)
                return r;
            if (f.n == 1) {
                raw[i] = f.pt[0];
                held = true;
            }
            if (f.n == 2)
                invalid = true;
            if (!f.n) {
                if (held && !invalid)
                    break;
                held = invalid = false;
            }
        }
    }
    if (!fit(raw, coeff)) {
        ESP_LOGE("touch", "Bad five-point fit; reset to retry");
        return EL057_ARGUMENT;
    }
    ESP_LOGI("touch", "Calibrated. Touch to display one or two crosses.");
    for (;;) {
        contacts f;
        el057_result_t r = read_contacts(t, &f);
        if (r != EL057_OK)
            return r;
        if (!f.n)
            continue;
        memset(bw, 0, EL057_BW_BYTES);
        for (unsigned i = 0; i < f.n; ++i)
            mark(bw, map_point(coeff, f.pt[i]));
        r = el057_bw(p, EL057_BW_FACTORY_FAST, bw, EL057_BW_BYTES);
        if (r != EL057_OK)
            return r;
    }
}

el057_result_t touch_demo(el057_panel_t *p, touch_demo_mode_t mode)
{
    touch t = {0};
    esp_err_t e = touch_open(&t);
    el057_result_t r = EL057_IO;
    if (e == ESP_OK) {
        if (mode == TOUCH_INKPAD)
            r = run_inkpad(&t, p);
        else {
            uint8_t *bw = malloc(EL057_BW_BYTES);
            r = bw ? calibrate_cursor(&t, p, bw) : EL057_MEMORY;
            free(bw);
        }
    }
    if (t.dev)
        i2c_master_bus_rm_device(t.dev);
    if (t.bus)
        i2c_del_master_bus(t.bus);
    gpio_reset_pin(RSTB);
    gpio_reset_pin(INTB);
    return r;
}
