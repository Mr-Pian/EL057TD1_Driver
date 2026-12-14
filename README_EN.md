# EL057TD1 E-Paper Display Driver

<p align="center"><a href="README.md">简体中文</a> · <strong>English</strong></p>

This repository contains a standalone driver for the **EL057TD1 / VD1400-EGA** e-paper panel, touch examples, a [custom adapter board](#el057td1-adapter-board), and reverse engineering notes. The **600 × 448** panel uses SPI for the display and I²C for touch. The driver supports full and differential monochrome refresh, partial refresh with four gray levels, and full refresh with 16 gray levels.

**The `master` branch targets the ESP32-C5.** It includes a ready-to-build [ESP-IDF example](Firmware/README.md) with a Chinese firmware guide. The RK3506 driver is planned for a separate branch in this repository. See the [branch list](https://github.com/Mr-Pian/ESP32_C5_EL057TD1_Driver/branches) for availability.

## Photos and videos

The first row shows the same photo of stacked logs in two refresh modes. Select a photo to inspect the wood grain and shadows at full resolution, or select an animated preview to open the full video.

<table width="100%">
  <tr>
    <td width="50%" align="center" valign="top">
      <a href="Figures/Display_Demo/4G_Demo.png"><img src="Figures/Display_Demo/preview/4G_Demo.jpg" width="100%" alt="Stacked logs displayed with four gray levels"></a><br>
      <strong>Partial refresh · 4 gray levels</strong>
    </td>
    <td width="50%" align="center" valign="top">
      <a href="Figures/Display_Demo/16G_Demo.png"><img src="Figures/Display_Demo/preview/16G_Demo.jpg" width="100%" alt="Stacked logs displayed with 16 gray levels"></a><br>
      <strong>Full refresh · 16 gray levels</strong>
    </td>
  </tr>
  <tr>
    <td width="50%" align="center" valign="top">
      <a href="Figures/Display_Demo/16Gray.png"><img src="Figures/Display_Demo/preview/16Gray.jpg" width="100%" alt="Sixteen horizontal bands from black to white on the panel"></a><br>
      <strong>16-step grayscale test</strong>
    </td>
    <td width="50%" align="center" valign="top">
      <a href="Figures/Display_Demo/Driver_Board.png"><img src="Figures/Display_Demo/preview/Driver_Board.jpg" width="100%" alt="EL057TD1 adapter board with display and touch connectors and labeled header"></a><br>
      <strong>EL057TD1 adapter board</strong>
    </td>
  </tr>
  <tr>
    <td width="50%" align="center" valign="top">
      <a href="Figures/Display_Demo/inkpad.mp4"><img src="Figures/Display_Demo/preview/inkpad.gif" width="100%" alt="Writing with one finger and clearing the screen with two"></a><br>
      <strong>Touch handwriting and erase</strong><br>
      <a href="Figures/Display_Demo/inkpad.mp4">Full video · MP4 · 00:44</a>
    </td>
    <td width="50%" align="center" valign="top">
      <a href="Figures/Display_Demo/monochrome.mp4"><img src="Figures/Display_Demo/preview/monochrome.gif" width="100%" alt="Animated black silhouettes on the e-paper display"></a><br>
      <strong>Monochrome animation</strong><br>
      <a href="Figures/Display_Demo/monochrome.mp4">Full video · MP4 · 03:42</a>
    </td>
  </tr>
</table>

## EL057TD1 adapter board

I designed the [EL057TD1 TEST BOARD](Hardware/Elink_Test_Board/) to monitor power and bus activity while tuning refresh waveforms. It includes the panel’s boost circuit, a power switch, and a power LED. The display ribbon connects to **FPC1** (24 pins, upper left) and the touch ribbon to **FPC2** (8 pins, right). Both connectors have a 0.5 mm pitch.

Orient the board as shown in the [photo](Figures/Display_Demo/Driver_Board.png), with the switch on the left and the **H1** header at the bottom. H1 has two rows of 15 pins on a 2.54 mm pitch. Both pins in each column carry the same signal, so you can connect the development board to one row and a logic analyzer to the other. **Use the `RES` and `SDA` pins on the left for the display and those on the right for touch.**

[![H1 header with columns numbered 1 to 15 from 3V3 on the left to GND on the right](Figures/Display_Demo/preview/H1.jpg)](Figures/Display_Demo/Driver_Board.png)

| H1 columns from left | Silkscreen labels, left to right | Default ESP32-C5 connections, in order |
| --- | --- | --- |
| 1 and 15 · Power | `3V3`, `GND` | 3.3 V supply, common ground |
| 4–7 · Display control | `BUSY`, `RES`, `D/C`, `CS` | GPIO10, GPIO9, GPIO8, GPIO6 |
| 8–9 · Display SPI | `CLK`, `SDA` | GPIO4, GPIO5 (bidirectional data) |
| 11–14 · Optional touch | `RES`, `INT`, `SDA`, `SCL` | GPIO0, GPIO7, GPIO2, GPIO3 |

The default self-test only needs power and the display connections. Set `BSI Select` to low (`L`) for four-wire SPI. Leave H1 columns 2, 3, and 10 (`MFCSB`, `BSI`, and `FMSDO`) disconnected from the ESP32-C5.

The area marked `Optional` in the center of the board holds a **TCN75A** temperature sensor. By default, the firmware reads it through the display controller to select a waveform for the current temperature. The sensor and touch controller use separate buses. If you omit the sensor, set `cfg.panel.segment` in [main.c](Firmware/main/main.c) to the appropriate temperature band (`0`–`9`).

Eight test points expose the boost circuit (`TP1` RESE, `TP2` GDR), the gate supply rails (`TP3` VGH, `TP4` VGL), and the temperature sensor bus (`TP5` TSDA, `TP6` TSCL). `TP7` and `TP8` sit across the current sense resistor `R11` so you can measure how supply current changes during a refresh.

To inspect the board in EasyEDA Pro, keep the entire project directory together and open [Elink_Test_Board.eprj3](Hardware/Elink_Test_Board/Elink_Test_Board.eprj3). The directory includes the [schematic](Hardware/Elink_Test_Board/sch/Schematic1/P1.esch2) and [PCB layout](Hardware/Elink_Test_Board/pcb/PCB1.epcb2).

## LUT design and volt-second balance

A waveform lookup table (LUT) divides each pixel update into phases such as erase, activation, write, and hold. The controller outputs source-drive states frame by frame. In this repository's waveform notes, `H` and `L` denote positive and negative pixel-drive levels, while `0` means that the scan applies no effective drive. The sequence and frame count depend on the refresh mode: monochrome full refresh pairs erase and write pulses with bipolar activation; 16-gray full refresh first establishes a white background, then performs erase, activation, and target-gray writing; partial refresh selects a transition waveform from the old and target pixel values and holds unchanged areas.

LUT design must account for the **net volt-seconds** applied to each pixel over a complete update path. Using the effective voltage difference across the panel:

<p align="center"><strong>J = Σ (V<sub>effective,i</sub> × Δt<sub>i</sub>)</strong></p>

Here, `V_effective` is the effective voltage across the electrophoretic pixel after accounting for VCOM, and `Δt` is the duration of that drive state. Positive and negative drive contribute with opposite signs; a zero-drive frame contributes zero. A repeatable complete update loop should have zero net volt-seconds to prevent DC bias from accumulating over repeated refreshes. For monochrome partial refresh, white-to-black and black-to-white transitions should have equal and opposite net volt-seconds, while black-to-black and white-to-white should each sum to zero. Grayscale waveforms must include the erase, activation, write, and hold phases in the calculation. An individual pixel transition may have non-zero net volt-seconds; the goal is balance over the complete path that can be repeated.

For the sample panel's T6 temperature band (24 °C ≤ temperature < 30 °C), the B-group monochrome full-refresh waveform runs at 100 Hz for 69 frames. Writing black uses `L16 → (H3 L3)×6 → H16 → 0×1`; writing white swaps the positive and negative drive states. Each target therefore has 34 positive-drive scans, 34 negative-drive scans, and one zero-drive scan, for a nominal refresh time of 690 ms. The 16-gray full-refresh waveform uses the same 69-frame timing base. Under the nominal ±15 V model with label-specified VCOM compensation, each intermediate gray level has 32 H frames, 32 L frames, and 5 zero-drive frames per pixel; the black and white endpoints each have 34 H frames, 34 L frames, and one zero-drive frame. The nominal net volt-seconds are therefore zero for every level. This balance is a design calculation from nominal voltages and LUT timing, not a measured voltage integral at every pixel in the panel.

<table width="100%">
  <tr>
    <td width="50%" align="center" valign="top">
      <a href="Figures/T6-BW-activation.png"><img src="Figures/T6-BW-activation.png" width="100%" height="340" style="object-fit:contain" alt="T6 monochrome full-refresh waveforms and cumulative volt-seconds"></a><br>
      <strong>T6 monochrome full refresh</strong><br>
      Original A-group and finalized B-group waveforms, with cumulative volt-seconds below.
    </td>
    <td width="50%" align="center" valign="top">
      <a href="Figures/T6-gray16-full-sequence.png"><img src="Figures/T6-gray16-full-sequence.png" width="100%" height="340" style="object-fit:contain" alt="T6 16-gray full-refresh phases and cumulative volt-seconds for G1 and G8"></a><br>
      <strong>T6 16-gray full refresh</strong><br>
      Erase, activation, and write timing for each gray level, with cumulative volt-seconds for G1 and G8.
    </td>
  </tr>
</table>

Volt-second balance constrains the electrical drive history; by itself, it cannot predict optical behavior or guarantee that ghosting will not occur. See the [ghosting observations in the Chinese README](README.md#关于同一区域重复显示的残影问题), the [monochrome waveform notes](Reverse_Engineering/Eink显示驱动.md#t6-黑白全刷定版-2026-11-30), and the [16-gray full-refresh design notes](Reverse_Engineering/T6-16灰全刷设计.md) for observations and calculation details.

## Run the ESP32-C5 example

Check the crystal frequency and the VCOM value printed on your panel before powering it up. The default 24 MHz pixel clock requires a 48 MHz crystal. For a 40 MHz crystal, set `cfg.pixel_hz = 10000000;` before calling `el057_esp_open()`. See [wiring and configuration](Firmware/README.md#接线与配置) for details in Chinese. In VS Code, open `Firmware/` as the project folder.

With the ESP-IDF environment active, run the following commands from the repository root. The project already targets `esp32c5` and has been built with ESP-IDF v6.0.2.

```sh
cd Firmware
idf.py build
idf.py -p /dev/ttyACM0 flash monitor  # Replace with your board’s serial port
```

The default self-test draws a checkerboard, inverts its center, then displays the logs with four and 16 gray levels in sequence. The screen clears to white between modes and retains the final photo. The serial log prints `screen: result: ok` when the test finishes successfully.

To try touch input, connect the touch ribbon and signals, then run `idf.py menuconfig` from `Firmware/`. Under **EL057TD1 screen demonstration → On-board test**, select the handwriting pad or five-point calibration. Save, rebuild, and flash. On the pad, draw with one finger and clear the screen with two.

## Use the driver in your project

For display support, copy the entire [el057td1](Firmware/components/el057td1/) directory into your ESP-IDF project’s `components/` folder, including `panel_a24.bin` and `private/`. The display driver works independently of the [photo self-test](Firmware/components/el057td1_selftest/) and [touch examples](Firmware/main/).

| Use case | Refresh mode | What the driver does |
| --- | --- | --- |
| Clearing the screen or drawing a page of text | Full monochrome | Erases, activates, and writes the entire panel to establish a known image. |
| Menus and cursors | Fast monochrome | Accepts a full frame and drives only changed pixels when the previous monochrome image is known. |
| Handwriting and icons | Partial, 4 gray levels | Starts with a white canvas and updates rectangles while preserving the surrounding image. |
| Photos | Full, 16 gray levels | Clears to white and writes the 16 target levels in three passes. |

The [firmware guide](Firmware/README.md#接入显示组件) covers integration, pixel packing, and image retention after partial updates in Chinese. To port the driver, implement the I/O, reset, BUSY, and timing callbacks in [el057_port_t](Firmware/components/el057td1/include/el057td1.h). The [ESP-IDF port](Firmware/components/el057td1/esp_idf_port.c) provides a working example.

## Manuals and reverse engineering notes

The project manuals and lab notes are in Chinese.

| Resource | Contents |
| --- | --- |
| [User guide](Documents/How2Use/使用指南.docx) · [Implementation and porting](Documents/How2Use/实现与移植.docx) | API, controller timing, waveforms, and porting instructions in Word format |
| [Display notes](Reverse_Engineering/Eink显示驱动.md) · [Original waveform dump](Reverse_Engineering/Inner_waveform.A24.bin) | Panel identification, pixel commands, BUSY handshaking, and waveform experiments |
| [16-level refresh design](Reverse_Engineering/T6-16灰全刷设计.md) · [Monochrome waveform](Figures/T6-BW-activation.png) · [Grayscale waveform](Figures/T6-gray16-full-sequence.png) | Timing, gray level groups, and positive and negative pulse balance for temperature band T6 |
| [Touch notes](Reverse_Engineering/eKTF2536BWS触控驱动.md) | ELAN eKTF2536BWS pinout, coordinate reports, two-finger input, and five-point calibration |
| [Datasheets](Documents/Datasheet/) · [Papers](Documents/Papers/) | Panel, display controller, touch controller, and electrophoretic display waveforms |

The notes retain early register settings and project names. See the [driver core](Firmware/components/el057td1/el057td1.c) and [waveform tables](Firmware/components/el057td1/private/waveforms.h) for the current implementation. Command compatibility and die dimensions suggest the UC8159C as a reference controller. The chip ID remains unconfirmed.

## Offline tests

Run `./Firmware/tests/run.sh` from the repository root with a C11 compiler (`cc`) and `sha256sum`. The tests run without a board or ESP-IDF. They use a simulated bus to check image transfers, partial updates, shutdown, and error handling. They also verify the waveform lookup tables for all ten temperature bands.

The full monochrome and 16-level refresh waveforms were tuned on the sample panel in band T6 (24 °C ≤ temperature < 30 °C). Timings for other bands are scaled from the factory tables. Gray levels and ghosting still need to be checked on a physical panel at those temperatures.
