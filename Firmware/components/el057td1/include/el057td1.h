#pragma once
#ifdef EL057TD1_IMPLEMENTATION
#include <stdatomic.h>
#endif
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
// 整屏最小输入字节数分别按黑白 1 位、局刷四灰 2 位、全刷十六灰 4 位计算。
// 屏常量
enum {
    EL057_WIDTH = 600,
    EL057_HEIGHT = 448,
    EL057_BW_BYTES = 33600,
    EL057_PARTIAL_BYTES = 67200,
    EL057_GRAY_BYTES = 134400
};

// 返回值枚举
typedef enum {
    EL057_OK,
    EL057_ARGUMENT,
    EL057_MEMORY,
    EL057_IO,
    EL057_TIMEOUT,
    EL057_STATE,
    EL057_BUSY,
    EL057_TEMPERATURE
} el057_result_t;

typedef struct el057_panel el057_panel_t;

/** 移植接口：所有回调均在调用者上下文中同步完成。
 * write 的 data=false 表示命令，true 表示数据；返回前必须用完缓冲区，下一行会复用它。
 * read 从共享数据线读回字节，固定温区时可为空；reset(false) 拉低 RES#。
 * ready 返回 1 表示空闲、0 表示忙、负数表示出错；ms 提供单调递增的毫秒计时。
 */
typedef struct {
    void *ctx;
    el057_result_t (*write)(void *, bool data, const uint8_t *, size_t);
    el057_result_t (*read)(void *, uint8_t *, size_t);
    el057_result_t (*reset)(void *, bool high);
    int (*ready)(void *);
    uint64_t (*ms)(void *);
    void (*delay_ms)(void *, unsigned);
} el057_port_t;

// segment=-1：通过屏幕控制器读取外部 TCN75A；0～9：直接指定温区。
// vcom 是寄存器编码，默认 0x23 对应本样屏的 −1.75 V 标签。
typedef struct {
    int segment;
    uint8_t vcom;
} el057_config_t;

// 作者默认的屏幕温度计和VCOM配置
#define EL057_CONFIG_DEFAULT {-1, 0x23}

typedef struct {
    unsigned x, y, width, height;
} el057_rect_t;
typedef enum { EL057_BW_FULL, EL057_BW_FACTORY_FAST } el057_bw_mode_t;

// 下列布局仅供驱动核心使用，应用通过 el057_panel_t 指针持有面板。
#ifdef EL057TD1_IMPLEMENTATION
// 图像状态决定能否差分；bank 单独记录控制器当前装载的波形，两者不等价。
enum image_state { UNKNOWN, MONO, GRAY, PARTIAL };
enum lut_bank { NO_BANK, B_FULL, FACTORY, STEPS };
struct el057_panel {
    el057_port_t io;
    el057_config_t cfg;
    const uint8_t *a24;
    atomic_bool locked;
    bool initialized, powered, fault;
    enum image_state image;
    enum lut_bank bank;
    unsigned bank_segment;
    uint8_t row[EL057_WIDTH / 2];
    // 同一块 2 位/像素的 RAM：局刷时记名义剂量档位，黑白时缓存底图；其余状态不可据此差分。
    uint8_t shown[EL057_PARTIAL_BYTES];
};
#endif

/** 创建句柄并校验本样屏 A24 数据，不操作硬件。复制配置及回调表，但不复制
 * A24 数据或 ctx 指向的对象；两者均须有效至销毁句柄。 */

el057_result_t el057_create(const el057_port_t *, const el057_config_t *, const uint8_t *a24,
                            size_t length, el057_panel_t **out);
// 黑白全刷清屏：true 刷黑，false 刷白；先归还已有局刷剂量。
el057_result_t el057_clear(el057_panel_t *, bool black);
// 黑白整帧，每行 75 字节，高位在左，1 黑 0 白。全刷驱动所有像素；原厂快刷在已知黑白底图上仅驱动变化像素。
el057_result_t el057_bw(el057_panel_t *, el057_bw_mode_t, const uint8_t *bits, size_t length);
// 十六灰全刷：每行 300 字节，高半字节在左，F0 黑、F15 白；内部先清白再分组显示。
el057_result_t el057_gray16(el057_panel_t *, const uint8_t *pixels, size_t length);
/** 建立白底局刷画布；已有画布先归还剂量，再全刷白。连续画图只需建立一次。 */
el057_result_t el057_partial_begin(el057_panel_t *);
/** 四灰局刷：每字节四像素，最高两位是最左像素，P0 白、P3 黑。
 * pixels 从矩形左上角开始打包，stride 为相邻源行起点的字节间距，length 以字节计。
 * 整屏请求可自动建白底；子矩形要求已有局刷画布。返回后可释放输入。 */
el057_result_t el057_partial(el057_panel_t *, el057_rect_t, const uint8_t *pixels, size_t length,
                             size_t stride);
// 按像素以反向脉冲归还局刷的名义伏秒，目标为白；无局刷画布时无需动作。
el057_result_t el057_repay(el057_panel_t *);
// 归还局刷剂量、关闭高压并深睡；若要保留局刷图像，绘制返回后直接待机即可。
el057_result_t el057_sleep(el057_panel_t *);
// 调用者须独占句柄。尝试休眠后释放并置空；返回 BUSY 时仍保留句柄。
el057_result_t el057_destroy(el057_panel_t **);
// 将 F0～F15 按本样屏的目视标尺量化为 P0～P3；两个标尺的黑白方向相反。
uint8_t el057_gray_to_partial(uint8_t full_gray);
// 返回静态错误描述，无需释放。
const char *el057_result_name(el057_result_t);
#ifdef __cplusplus
}
#endif
