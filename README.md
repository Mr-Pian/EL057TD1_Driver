# EL057TD1 墨水屏驱动

<p align="center"><strong>简体中文</strong> · <a href="README_EN.md">English</a></p>

这个仓库是 **EL057TD1 / VD1400-EGA** (COG_IC为UC8159) 墨水屏的显示驱动、触控例程、[专用转接板](#el057td1-专用转接板)和逆向记录。样屏分辨率为 **600 × 448**，显示为 SPI，触控为 I²C。原厂波形只支持黑白快刷, 本仓库主要实现部分是自定义了四灰局刷和十六灰全刷到波形. 目前支持黑白全刷与差分快刷、四灰局刷和十六灰全刷。

**`master` 主分支面向 ESP32-C5**，可直接运行 [ESP-IDF 示例工程](Firmware/README.md)。作者有计划移植到RK3506上的打算，届时作为独立分支发布，发布情况见[分支列表](https://github.com/Mr-Pian/ESP32_C5_EL057TD1_Driver/branches)。

## 实屏效果

第一行用同一张原木照片对比四灰局刷与十六灰全刷。点击照片可放大查看木纹和阴影，点击下方动图可打开完整视频。

<table width="100%">
  <tr>
    <td width="50%" align="center" valign="top">
      <a href="Figures/Display_Demo/4G_Demo.png"><img src="Figures/Display_Demo/preview/4G_Demo.jpg" width="100%" alt="四灰局刷显示的原木照片"></a><br>
      <strong>四灰局刷</strong>
    </td>
    <td width="50%" align="center" valign="top">
      <a href="Figures/Display_Demo/16G_Demo.png"><img src="Figures/Display_Demo/preview/16G_Demo.jpg" width="100%" alt="十六灰全刷显示的原木照片"></a><br>
      <strong>十六灰全刷</strong>
    </td>
  </tr>
  <tr>
    <td width="50%" align="center" valign="top">
      <a href="Figures/Display_Demo/16Gray.png"><img src="Figures/Display_Demo/preview/16Gray.jpg" width="100%" alt="从黑到白的十六级灰阶测试卡实拍"></a><br>
      <strong>十六级灰阶测试卡</strong>
    </td>
    <td width="50%" align="center" valign="top">
      <a href="Figures/Display_Demo/Driver_Board.png"><img src="Figures/Display_Demo/preview/Driver_Board.jpg" width="100%" alt="显示与触控转接板及接口丝印"></a><br>
      <strong>EL057TD1 专用转接板</strong>
    </td>
  </tr>
  <tr>
    <td width="50%" align="center" valign="top">
      <a href="Figures/Display_Demo/inkpad.mp4"><img src="Figures/Display_Demo/preview/inkpad.gif" width="100%" alt="单指写下你好，双指清除笔迹"></a><br>
      <strong>触控手写与清屏</strong><br>
      <a href="Figures/Display_Demo/inkpad.mp4">完整视频 · MP4 · 00:44</a>
    </td>
    <td width="50%" align="center" valign="top">
      <a href="Figures/Display_Demo/monochrome.mp4"><img src="Figures/Display_Demo/preview/monochrome.gif" width="100%" alt="墨水屏连续播放黑白剪影动画"></a><br>
      <strong>黑白动画演示</strong><br>
      <a href="Figures/Display_Demo/monochrome.mp4">完整视频 · MP4 · 03:42</a>
    </td>
  </tr>
</table>

## EL057TD1 专用转接板(专用硬件)

我为这块裸屏设计了 [EL057TD1 TEST BOARD](Hardware/Elink_Test_Board/)，方便在调试刷新波形时观察供电和总线信号。板上集成了屏幕升压电路、电源开关和指示灯。显示排线接左上方的 **FPC1**（24 针），触控排线接右侧的 **FPC2**（8 针），两个插座的针距均为 0.5 mm。

按[实拍图](Figures/Display_Demo/Driver_Board.png)的方向摆放转接板，开关在左，**H1** 排针在下。H1 是 2×15、间距 2.54 mm 的双排排针，每列上下两针相通，一排接开发板，另一排可以接逻辑分析仪。**左侧的 `RES`、`SDA` 属于显示接口，右侧的 `RES`、`SDA` 属于触控接口。**

[![H1 排针实拍，按列从左侧 3V3 到右侧 GND 编号 1 至 15](Figures/Display_Demo/preview/H1.jpg)](Figures/Display_Demo/Driver_Board.png)

| H1 位置（从左数） | 板上丝印（从左到右） | ESP32-C5 默认接法（同序） |
| --- | --- | --- |
| 第 1、15 列 | `3V3`、`GND` | 3.3 V 供电、共地 |
| 第 4–7 列 · 显示控制 | `BUSY`、`RES`、`D/C`、`CS` | GPIO10、GPIO9、GPIO8、GPIO6 |
| 第 8–9 列 · 显示 SPI | `CLK`、`SDA` | GPIO4、GPIO5（数据线兼作读回） |
| 第 11–14 列 · 可选触控 | `RES`、`INT`、`SDA`、`SCL` | GPIO0、GPIO7、GPIO2、GPIO3 |

默认自测只需接电源和显示信号。板上 `BSI Select` 选低电平（`L`）使用四线 SPI，第 2、3、10 列的 `MFCSB`、`BSI`、`FMSDO` 无需接到 ESP32-C5。

板中央标有 `Optional` 的区域用于安装 **TCN75A**。默认固件通过屏幕控制器读取它的温度来选择波形，温感总线与触控 I²C 相互独立。若未安装温感，请在 [main.c](Firmware/main/main.c) 中按实际温度设置 `cfg.panel.segment`（`0`–`9`）。

板上还留了 8 个测试点。`TP1`、`TP2` 接升压电路的 `RESE`、`GDR`，`TP3`、`TP4` 接正负栅极电源 `VGH`、`VGL`，`TP5`、`TP6` 接温感总线 `TSDA`、`TSCL`。`TP7`、`TP8` 跨接在电流采样电阻 `R11` 两端，方便测量刷新时的电流变化。

用嘉立创 EDA 专业版打开 [Elink_Test_Board.eprj3](Hardware/Elink_Test_Board/Elink_Test_Board.eprj3) 时，请保留整个工程目录，其中包含[原理图](Hardware/Elink_Test_Board/sch/Schematic1/P1.esch2)和 [PCB 布局](Hardware/Elink_Test_Board/pcb/PCB1.epcb2)。

## LUT设计标准

波形查找表（LUT）把每次像素更新拆成擦除、激活、写入和保持等阶段。控制器按扫描帧依次输出源极驱动状态；在本仓库的波形记录中，`H`、`L` 分别表示选择正、负驱动电平，`0` 表示该扫描不向像素施加有效驱动。具体阶段和帧数取决于刷新模式：黑白全刷使用成对的擦除与写入脉冲，中间穿插双极激活；十六灰全刷在统一白底上分别执行擦除、激活和目标灰阶写入；局刷则根据旧像素和目标像素选择对应转场波形，并为未变化区域安排保持动作。

LUT 的设计需要核算每个像素在一次完整更新路径上的**净伏秒**。按面板两侧的有效电压差计算：

<p align="center"><strong>J = Σ (V<sub>effective,i</sub> × Δt<sub>i</sub>)</strong></p>

其中 `V_effective` 是电泳像素两端的有效电压，已经考虑 VCOM；`Δt` 是该驱动状态持续的时间。正、负驱动的贡献符号相反，零驱动贡献为零。对会重复执行的完整更新闭环，设计目标是净伏秒为零，避免同一像素的直流偏置随刷新次数累积。黑白局刷还应满足：白→黑与黑→白的净伏秒互为相反数，黑→黑与白→白各自为零；灰阶波形则要把擦除、激活、写入和保持阶段一并计入。单次像素转场可以有非零净伏秒，关键是可重复的完整路径能够平衡。

以样屏 T6 温区（24 °C ≤ 温度 < 30 °C）的黑白全刷为例，B 组波形在 100 Hz 下共 69 帧：写黑为 `L16 → (H3 L3)×6 → H16 → 0×1`，写白为其正负驱动互换。两种目标各包含 34 个正驱动扫描、34 个负驱动扫描和 1 个零驱动扫描，单次名义刷新时间为 690 ms。十六灰全刷沿用同一 69 帧时基；在按标签 VCOM 补偿的 ±15 V 标称模型中，中间灰每像素有 32 个 H、32 个 L 和 5 个零驱动帧，黑白端点各有 34 个 H、34 个 L 和 1 个零驱动帧，因此各档的名义净伏秒为零。这里的“守恒”是基于标称电压和 LUT 时序的设计核算，并非对屏内每个像素的电压积分实测。

<table width="100%">
  <tr>
    <td width="50%" align="center" valign="top">
      <a href="Figures/T6-BW-activation.png"><img src="Figures/T6-BW-activation.png" width="100%" height="340" style="object-fit:contain" alt="T6 黑白全刷 A、B 波形及累计伏秒对比"></a><br>
      <strong>T6 黑白全刷</strong><br>
      A 组原厂波形与 B 组定版波形；下方曲线展示累计伏秒的变化。
    </td>
    <td width="50%" align="center" valign="top">
      <a href="Figures/T6-gray16-full-sequence.png"><img src="Figures/T6-gray16-full-sequence.png" width="100%" height="340" style="object-fit:contain" alt="T6 十六灰全刷各阶段及 G1、G8 累计伏秒曲线"></a><br>
      <strong>T6 十六灰全刷</strong><br>
      各灰阶的擦除、激活、写入时序，以及 G1、G8 的累计伏秒示意。
    </td>
  </tr>
</table>

伏秒配平用于约束电气驱动历史，不能单独预测墨水的光学表现，也不能保证画面不会出现残影。关于同一区域长时间重复刷新后的观察记录，见下方[残影问题](#关于同一区域重复显示的残影问题)；设计说明和计算细节见[黑白波形记录](Reverse_Engineering/Eink显示驱动.md#t6-黑白全刷定版-2026-11-30)及[十六灰全刷设计](Reverse_Engineering/T6-16灰全刷设计.md)。

## 一些发现
### 关于极限刷新率的探索
我在做这块屏相关局刷波形的时候,对屏幕的快速刷新边界进行了探索. 全黑也就是G4我采用了80ms的显色时间, 这基本是极限了, 80ms其实都不足以使本面板的黑色墨水完全饱和, 所以局刷的G4其实并不等于全刷的黑(但是G2和G3是标定过的, G4我没管). 但是80ms这个值已经能在视频播放里产生足够好的效果(见上面的坏苹果).

想要让这块串口墨水屏达到最高刷新率, 主要要从两个方向下手, 一是缩短波形, 二是加块传输速度并减少一些其他的不重要命令. UC8159一共有8个可操作的LUT寄存器, 对于全刷波形来说(我都是从同一的白建立的灰度, 本驱动库没有考虑从不同灰度直接过渡到其他灰度, 这个后文也会提), 除开透明的保持波形, 也就是要把16种灰度都刷满, 中途必然要填充两次LUT寄存器装入后续的波形.

这就是我为何没有做G8局刷或者G16局刷的主要原因 --- G4能在8个LUT寄存器下装下所有要用的波形而不用中间填充, 这减少了局刷这种专门为快而生的刷新模式的额外损耗. 当然, 局刷也有相应代价, 理论上来说, 针对不同的灰度采用不同的波形是最优的, 然而我发现, 暂且不提一些灰度的固有偏移, G1->G2和G3->G2这两个不同的刷新方向产生的灰度在本面板上会有明显视觉差异,

所以本驱动库最后都采用先顶到一个方向饱和再建立灰度的思路, 要做到最高刷新率, **请只使用局刷G1和G4**. 实测UC8159 SPI传图频率在24Mhz和26.5Mhz之间, 采用24Mhz黑白局刷最后跑出了大概**6.25Hz**的成绩, 对于本面板而言已经接近极限了.
### 关于同一区域重复显示的残影问题
虽然本仓库设计的LUT波形严格遵循电伏秒守恒, 但是我发现同一个区域即使电伏秒守恒, 如果连续刷新, 依旧会留下难以清除的残影, 这个和使用哪种刷新模式无关, 不管是我自定义的局刷LUT还是原厂的快刷LUT, 都能复现. 具体的, 当笔者尝试一个秒表Demo时, 采用的时钟是段码字体, 因此秒位(快刷测试)和十分之一秒位(局刷测试), 每一段会在短时间内频繁刷新. 在连续跑了, 40min以

后, 该区域的段码出现了全刷难以清除的情况. 现象是, 如果有残影没有被全刷清除, 它会一直存在. 但是全刷把他们清除掉的概率, 随着该区域不再被重复刷新而提高, 大概静止3min后, 一次全刷可以完全消除段码区域的差异. 综上所述. **应用时应该避免设计同一区域高频长时间重复刷新, 否则该区域的残影将会很难清除!**, 目前没有直接证据可以证明这些操作对屏幕造成了损坏, 毕竟可以

自恢复, 我也没有深究了. 举两个例子 --- 可能很难清除的残影: 连续十几分钟的段码数字秒表. 没有明显影响的应用: 播放3min的badapple.


## 在 ESP32-C5 上运行

先按[接线与配置说明](Firmware/README.md#接线与配置)核对晶振和屏幕标签上的 VCOM。默认像素时钟为 24 MHz，需要 48 MHz 晶振。若开发板使用 40 MHz 晶振，请在 `el057_esp_open()` 前设置 `cfg.pixel_hz = 10000000;`。使用 VS Code 时，直接打开 `Firmware/` 目录。

在已激活 ESP-IDF 环境的终端中，从仓库根目录执行以下命令。工程已将目标设为 `esp32c5`，在 ESP-IDF v6.0.2 下构建通过。

```sh
cd Firmware
idf.py build
idf.py -p /dev/ttyACM0 flash monitor  # 换成开发板的实际串口
```

默认自测先显示黑白棋盘，再将中央区域反相，随后依次显示上面的两幅原木图，最后保留十六灰照片。切换模式时会先刷白。串口输出 `screen: result: ok` 表示自测流程正常结束。

接好触控后，在 `Firmware/` 下运行 `idf.py menuconfig`，进入 **EL057TD1 screen demonstration → On-board test**，选择手写板或五点校准，保存后重新构建并烧录。手写板支持单指书写、双指清除笔迹。

## 在自己的项目中使用

只需显示功能时，将整个 [el057td1](Firmware/components/el057td1/) 目录复制到 ESP-IDF 工程的 `components/` 下，保留其中的 `panel_a24.bin` 和 `private/`。显示组件可以独立使用，示例照片和触控程序分别放在 [el057td1_selftest](Firmware/components/el057td1_selftest/) 和 [main](Firmware/main/) 中。

| 使用场景 | 刷新方式 | 驱动行为 |
| --- | --- | --- |
| 清屏、显示整页文字 | 黑白全刷 | 对整屏执行擦除、激活和写入，建立已知底图 |
| 菜单、光标 | 黑白快刷 | 提交完整黑白帧，已有黑白底图时只驱动变化的像素 |
| 手写、局部图标 | 四灰局刷 | 建立白底画布后，可按矩形提交更新，保留区域外的图像 |
| 静态照片 | 十六灰全刷 | 先刷白，再分三批写入 16 个目标灰阶 |

接入示例、像素打包和局刷留图规则见[固件说明](Firmware/README.md#接入显示组件)。移植到其他平台时，从 [el057_port_t](Firmware/components/el057td1/include/el057td1.h) 的读写、复位、BUSY 和计时回调入手，可参考 [ESP-IDF 适配层](Firmware/components/el057td1/esp_idf_port.c)。

## 手册与逆向资料

| 资料 | 内容 |
| --- | --- |
| [使用指南](Documents/How2Use/使用指南.docx) · [实现与移植](Documents/How2Use/实现与移植.docx) | Word 手册，涵盖 API、控制器时序、波形和跨平台移植 |
| [显示逆向记录](Reverse_Engineering/Eink显示驱动.md) · [原始波形转储](Reverse_Engineering/Inner_waveform.A24.bin) | 样屏识别、像素操作码、BUSY 握手和波形实验 |
| [十六灰设计](Reverse_Engineering/T6-16灰全刷设计.md) · [黑白波形图](Figures/T6-BW-activation.png) · [十六灰波形图](Figures/T6-gray16-full-sequence.png) | T6 温区的驱动时序、灰阶分组和正负脉冲配平 |
| [触控逆向记录](Reverse_Engineering/eKTF2536BWS触控驱动.md) | ELAN eKTF2536BWS 排线、坐标报告、双指识别和五点校准 |
| [参考手册](Documents/Datasheet/) · [相关论文](Documents/Papers/) | 面板、控制器、触控及电泳显示波形资料 |

逆向记录保留了早期实验的寄存器设置和测试工程名称。当前驱动以 [显示核心](Firmware/components/el057td1/el057td1.c) 和 [波形表](Firmware/components/el057td1/private/waveforms.h) 为准。UC8159C 是依据指令兼容性和裸片尺寸选用的参考型号，尚未通过芯片 ID 确认。

## 离线验证

在仓库根目录运行 `./Firmware/tests/run.sh`。需要 C11 编译器 `cc` 和 `sha256sum`，无需开发板或 ESP-IDF。测试用模拟总线检查图像传输、局刷转换、关断和异常处理，并核对十个温区的波形表（LUT）。

黑白与十六灰全刷以样屏的 T6 温区（24 °C ≤ 温度 < 30 °C）为调试基准。其余温区的全刷时序按原厂表缩放，实际灰阶和残影仍需在对应温度下用实屏确认。
