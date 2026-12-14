# EL057TD1 · ESP32-C5 固件

[返回仓库首页](../README.md) · [API 使用指南](../Documents/How2Use/使用指南.docx) · [实现与移植](../Documents/How2Use/实现与移植.docx)

本目录是完整的 ESP-IDF 工程。第一次点屏建议先运行默认的纯显示自测，确认黑白和灰阶都能显示，再接入触控。只想复用驱动可直接看[接入显示组件](#接入显示组件)。

## 接线与配置

下表对应 [Rev A 转接板的 H1 排针](../README.md#el057td1-专用转接板)和 [EL057_ESP_DEFAULT](components/el057td1/include/el057td1_esp.h)。GPIO 编号指 ESP32-C5 端。排针上有两组 `RES` 和 `SDA`，靠近 `3V3` 的一组接显示，靠近 `GND` 的一组接触控。裸屏所需的供电和升压电路见[转接板原理图](../Hardware/Elink_Test_Board/sch/Schematic1/P1.esch2)。

| 接口 | 转接板信号 | ESP32-C5 | 用途 |
| --- | --- | --- | --- |
| 显示 | SCL / CLK | GPIO4 | SPI2 时钟 |
| 显示 | SDA / DATA | GPIO5 | 半双工收发，读温度时复用此线，无独立 MISO |
| 显示 | CS# | GPIO6 | 片选，低有效 |
| 显示 | D/C# | GPIO8 | 低为命令，高为数据 |
| 显示 | RES# | GPIO9 | 屏幕复位，低有效 |
| 显示 | BUSY | GPIO10 | 低电平忙，高电平就绪 |
| 触控（可选） | SDA / SCL | GPIO2 / GPIO3 | I²C，100 kHz，7 位地址 `0x15` |
| 触控（可选） | INT / RESETB | GPIO7 / GPIO0 | 中断输入和开漏复位，均为低有效 |

在 [main/main.c](main/main.c) 中创建 `cfg` 后、调用 `el057_esp_open()` 前，可以按实际硬件修改配置。

- **SPI 时钟**。图像默认用 24 MHz，命令、LUT 数据及温度读回用 1 MHz。适配层只在 48 MHz 晶振上接受 24 MHz 高速配置。使用 40 MHz 晶振时可设置 `cfg.pixel_hz = 10000000;`。驱动独占 SPI2 总线。
- **面板电压**。`cfg.panel.vcom` 默认是寄存器值 `0x23`，对应这块样屏标签上的 −1.75 V。换屏时请先核对新面板的标签。
- **温区**。`cfg.panel.segment = -1` 时，驱动通过屏幕控制器读取外部 TCN75A。若转接板没有温度传感器，可根据实际温度指定 `0` 至 `9` 的温区编号。随附 A24 表的 T6 覆盖 24 °C 至不足 30 °C。

触控引脚在 [touch_demo.c](main/touch_demo.c) 中单独定义。测试板使用外部上拉，排线方向和电源脚见[触控接线记录](../Reverse_Engineering/eKTF2536BWS触控驱动.md#接口与启动)。

## 构建与切换例程

在已激活 ESP-IDF 环境的终端中，从本目录执行。已验证的构建环境为 ESP-IDF v6.0.2，默认目标为 `esp32c5`。

```sh
idf.py menuconfig    # 可选，首次运行可跳过
idf.py build
idf.py -p /dev/ttyACM0 flash monitor  # 替换为实际串口
```

在 **EL057TD1 screen demonstration → On-board test** 中选择例程。保存后重新构建并烧录。菜单由 [Kconfig.projbuild](main/Kconfig.projbuild) 定义，配置保存在 `sdkconfig`。

| 菜单选项 | 操作和预期结果 |
| --- | --- |
| Display-only screen self-test（默认） | 黑白棋盘 → 中央区域反相 → 四灰原木照片 → 十六灰原木照片。切换模式时有刷白过程，运行一次后屏幕深睡并保留最终照片。 |
| Touch handwriting pad | 出现 `INKPAD READY` 后，在横线下单指书写。双指清除笔迹，全部松开后再落笔。标题保留。 |
| Five-point touch calibration and two-contact cursor | 依次点按左上、右上、右下、左下、中心的十字，每点一次都松手。完成后可用一到两指显示十字光标。 |

两个触控例程在复位后都需要手离开屏幕 5 秒。五点校准仅在本次光标例程中有效，手写板使用 `run_inkpad()` 中预设的样屏校准点。

VS Code 用户请打开 `Firmware/`，用 **ESP-IDF: SDK Configuration Editor (Menuconfig)** 选择例程。命令行默认使用 `build/`，工程中的 VS Code 配置使用 `build-vscode/`。如果从其他目录复制了工程，旧的 CMake 缓存可能仍指向原路径，可在本目录用 `idf.py -B build-local build` 生成独立构建目录，后续命令也带上 `-B build-local`。

## 接入显示组件

将完整的 [components/el057td1/](components/el057td1/) 复制到自己工程的 `components/` 下。在调用它的组件的 `idf_component_register()` 中加入 `PRIV_REQUIRES el057td1`。组件的 [CMakeLists.txt](components/el057td1/CMakeLists.txt) 会把 `panel_a24.bin` 嵌入固件，无需单独烧写波形文件。

下面的最小示例将屏幕全刷为白色并释放资源。`el057_esp_panel()` 返回的面板句柄由 `board` 管理。打开成功后，即使绘图失败也应调用 `el057_esp_close()`。

```c
#include "el057td1_esp.h"
#include "esp_log.h"

void app_main(void)
{
    el057_esp_config_t cfg = EL057_ESP_DEFAULT;
    el057_esp_t *board = NULL;
    el057_result_t result = el057_esp_open(&cfg, &board);
    if (result == EL057_OK) {
        result = el057_clear(el057_esp_panel(board), false);
        el057_result_t off = el057_esp_close(&board);
        if (off != EL057_OK)
            ESP_LOGE("screen", "shutdown: %s", el057_result_name(off));
    }
    ESP_LOGI("screen", "result: %s", el057_result_name(result));
}
```

### 输入图像格式

像素从左往右、逐行打包，每个字节的高位对应左侧像素。下表列出 600 × 448 整屏紧密排列时的输入大小。**四灰和十六灰的黑白方向相反**，可用 `el057_gray_to_partial()` 将一个十六灰像素映射到四灰。

| 接口 | 每像素 | 黑白编码 | 每行 | 整屏 |
| --- | ---: | --- | ---: | ---: |
| `el057_bw()` | 1 bit | `0` 白，`1` 黑 | 75 B | 33,600 B |
| `el057_partial()` | 2 bit | `0` 白，`3` 黑 | 150 B | 67,200 B |
| `el057_gray16()` | 4 bit | `0` 黑，`15` 白 | 300 B | 134,400 B |

黑白全刷使用 `EL057_BW_FULL`，快刷使用 `EL057_BW_FACTORY_FAST`。两者都传完整帧。已有黑白底图时，快刷会跳过未变像素，整帧相同时可直接返回。

四灰局刷连续绘制时，先调用一次 `el057_partial_begin()` 建立白底，再调用 `el057_partial()` 提交矩形。首次提交整屏可自动建底。矩形数据从区域左上角开始打包，`stride` 是相邻源行起点的字节间距，最小为 `(width + 3) / 4`。局刷只改变目标像素，总线上仍可能发送整帧动作码。

绘制接口同步执行，成功返回时刷新已结束且面板高压已关闭，输入缓冲区可以复用。**要保留四灰局刷图像，请保持句柄并等待下次绘制。** `el057_sleep()` 和 `el057_esp_close()` 会先用反向脉冲将局刷画布恢复为白底。黑白全刷和十六灰全刷的图像可以在深睡后保留。

完整接口见 [el057td1.h](components/el057td1/include/el057td1.h)，照片量化和模式切换见 [screen_test.c](components/el057td1_selftest/screen_test.c)。在本目录运行 `./tests/run.sh` 可用主机 C11 编译器和 `sha256sum` 执行离线测试。
