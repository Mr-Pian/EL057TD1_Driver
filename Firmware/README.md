# EL057TD1 · ESP32-C5 显示驱动

600 × 448 Rev A 样屏的独立 ESP-IDF 工程。库在 [components/el057td1](components/el057td1)，不需要旧的测试工程；显示组件本身不依赖触摸、示例照片或 UI 框架。公开函数是同步的，正常返回时最后一次 BUSY 已结束，高压已关。默认用 SPI 10 MHz、外部 TCN75A、样屏标签 VCOM −1.75 V。

**第一次运行：**在 ESP-IDF 中打开本目录，选择 ESP32-C5，使用 Build / Flash / Monitor。默认不需要触摸接线。应依次看到 **黑白棋盘 → 只有中部反相 → 四灰原木 → 16 灰原木留图**。后两步切模式时有清白过程，这是预期行为。要书写，在菜单里选择 Touch handwriting pad。

```sh
. /opt/esp-idf/export.sh
idf.py build
# 需要切换示例：Project configuration → EL057TD1 screen demonstration
idf.py menuconfig
# 板子接好后由操作者执行；替换为实际端口
idf.py -p /dev/ttyACM0 flash monitor
```

| 想做什么 | 入口 |
|---|---|
| 在自己的工程画第一张图，了解图像打包、矩形坐标、资源释放 | [API 使用手册（Word）](docs/使用指南.docx) · [Markdown](docs/使用指南.md) |
| 查接线、寄存器、温区、波形、状态机、异常和跨平台移植 | [控制器接口与驱动移植说明（Word）](docs/实现与移植.docx) · [Markdown](docs/实现与移植.md) |
| 找可编译的实际调用 | [主程序](main/main.c) · [显示自测和照片](components/el057td1_selftest/screen_test.c) · [手写板与校准](main/touch_demo.c) |
| 运行离线验收 | 在本目录执行 `./tests/run.sh`；需要 C11 编译器和 sha256sum，无需 ESP-IDF 或板卡 |

三种测试共用显示库。默认测试跑一次，最后一张全刷照片在深睡后保留。手写板模式使用已有样屏五点校准，横线下单指书写，双指清除笔迹，全部松开后可重新落笔。校准模式按左上、右上、右下、左下、中心依次点十字并松开，成功后可用一到两指显示十字。触摸上电先空手等待 5 秒；五点系数只在当次运行有效。

**实测范围：**实验工程在这块样屏上验证过各显示方案与双指输入；本工程已做 ESP-IDF 6.0.2 / ESP32-C5 构建和模拟总线回归。新二进制的上板自测、其他样屏和非 T6 温区的光学色准需分别确认。
