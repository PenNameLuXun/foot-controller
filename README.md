# STM32 Foot Controller

用于《魔兽世界》正式服的脚控移动控制器。手持测试固件通过 Blue Pill 的原生 USB 提供标准 HID 键盘，按 GY-521 的倾斜方向保持或释放 WASD。ST-LINK 诊断可查看六轴、姿态、USB 和按键状态。

## 手持测试

1. 烧录后，先拔下 Blue Pill 上的 ST-LINK 四针插头，再用支持数据的 Micro USB 线把 Blue Pill 接到电脑。
2. 选定容易回到的起始姿态。插入 USB 或按一下板上 RESET，把模块放在绝缘桌面上并松手。板上标有 PC13 的状态灯亮起后，就可以开始倾斜。
3. 在 Windows 记事本中让光标保持激活。从零点姿态慢慢倾斜约 5°–10°，稍微保持，再回到零点。单轴应收到 W、A、S 或 D，斜向应同时按住两键。方向取决于手持时模块的朝向。回到零点后应停止输入。

触发角默认是 3°，回中释放角为 1.5°。通信或姿态异常会释放按键，恢复后和 USB 重新连接后需要先回中。Windows 文本输入可能在长按时重复字母，这是操作系统的键盘重复。

## Windows 上位机

首次使用，完整解压 `build/distribution/FootController-Windows-x64.zip`，运行 `FootController/foot-controller.exe`。后续在同一套 Qt 和运行库下更新时，关闭程序，用 `build/distribution/foot-controller.exe` 覆盖原目录里的同名文件。包内的 DLL 和子目录保留在程序旁。

使用带配置接口的固件，通过 Blue Pill 的 Micro USB 接到 Windows。USB 复合设备标识为 `0483:5711`。上位机自动连接独立的 Vendor HID 接口。游戏和记事本使用标准键盘接口。

- 左侧显示二维姿态、Pitch/Roll、六轴和方向键状态。内圈为释放角，虚线圈为触发角。
- **应用设置**将当前参数应用到设备 RAM。**保存到设备**将参数和手动校准零点写入 Flash。恢复默认或导入只改变待应用设置或设备 RAM，重启仍会加载上次显式保存的配置。
- **校准水平**要求传感器在安装坐标下接近水平。**以当前姿态回零**支持在当前静止位置设零点。改变安装轴会重新建立姿态参考。
- 右上角的 **禁用键盘／启用键盘** 是即时开关。禁用会释放所有方向键，监控数据继续显示。启用后须回中才会发键，开启 **仅监控** 时继续保持全键释放。点击 **保存到设备** 才会把当前键盘开关保留到下次上电。
- **程序 → 设备序列号** 显示当前连接控制器的 USB 序列号，可选中复制。
- **程序 → 检测到设备时启动** 默认关闭。打开后，Windows 登录仅启动同目录下的轻量监听程序。它接收 Windows USB 事件，检测到脚控设备才打开主窗口。登录时已经插着设备也会打开。手动启动照常可用。移动程序目录后，取消勾选再开启即可更新监听路径。
- 最小化或关闭窗口会收进托盘。点脚印图标可恢复窗口。右键菜单可打开窗口、切换键盘输出或选择 **退出程序**。
- JSON 导入和导出用于交换阈值、滤波、迟滞、安装轴、映射和输出设置。姿态零点需要按每台设备的实际安装校准，通过设备的 Flash 保存。

控制设置分为 **移动与键位**、**传感器** 和 **程序与配置** 三页。安装轴、Pitch/Roll 反转、滤波和校准集中在 **传感器** 页。应用、保存和配置状态固定显示在面板底部。

窗口顶部的配置栏显示当前配置，可通过下拉框切换。**默认** 显示设备最近上报的设置。设备在线时会立即应用选中的本机配置，离线时可先载入表单。用 **＋** 为当前表单命名并保存，用 **−** 删除当前配置，也可以点下拉列表中任一自定义配置右侧的垃圾桶直接删除。删除后保留当前表单及设备上的设置。更新、导入、导出和恢复默认设置的按钮也在同一行。设备的校准零点通过 **保存到设备** 单独保存。

传感器偏心安装时，进入 **传感器 → 传感器位置补偿**。先选择圆形、椭圆或长方形，再拖动圆点到实际位置。圆形填半径，椭圆和长方形分别填前后、左右实测尺寸的一半。例如前后 16.6 cm、左右 5.6 cm 的面包板，填 8.3 cm 和 2.8 cm。图的上方对应前轴，左侧对应左轴，百分比分别相对各轴的半尺寸。点 **应用设置** 后保持板面静止，等待姿态重新就绪。可以把位置写入本机配置，也可以显式 **保存到设备**。旧圆形配置的直径会自动换算成半径。

刚性板的静态倾角各处相同。固件按安装偏移补偿转动时的切向和向心加速度，以减小动态触发差异。板面弯曲、滑动和碰撞仍会影响实际脚感。 [杠杆臂补偿研究](https://pmc.ncbi.nlm.nih.gov/articles/PMC4934365/)

在 **移动与键位** 的 **录制基础键位** 中点对应按钮，按下并松开一个实体键，再点 **应用设置**。录到另一个方向正在使用的键时，两边的键位会交换。点录制弹窗里的 **取消** 可以保留原键位。录制支持单键，包含方向键、功能键和小键盘。

在 **方向顺时针旋转** 选择角度，再点 **应用设置**。旋转同时作用于四个主方向和四个斜方向。它调整方向键映射，姿态数值仍按传感器安装坐标显示。图中的方向标签显示当前实际键位。

| 旋转 | 原 W | 原 A | 原 S | 原 D |
| --- | --- | --- | --- | --- |
| 0° | W | A | S | D |
| 90° | D | W | A | S |
| 180° | S | D | W | A |
| 270° | A | S | D | W |

点 **保存到设备**可保留旋转角度。JSON 文件也包含角度，旧配置默认使用 0°。

使用 Qt 6.5.3 MSVC 2019 x64、CMake 和 HIDAPI 0.14.0 构建 Windows 应用。若 Qt 位于其他目录，可给脚本指定 `-QtRoot`。免安装包带 Qt DLL、插件和随应用部署的 MSVC 运行库。[Qt Windows 部署](https://doc.qt.io/qt-6.5/windows-deployment.html) · [MSVC 本地部署](https://learn.microsoft.com/en-us/cpp/windows/choosing-a-deployment-method?view=msvc-170)

```powershell
git clone --depth 1 --branch hidapi-0.14.0 https://github.com/libusb/hidapi.git .deps/hidapi
powershell -ExecutionPolicy Bypass -File scripts/package-desktop.ps1
# 保留现有运行库，只重新编译用于覆盖的 EXE
powershell -ExecutionPolicy Bypass -File scripts/build-desktop.ps1 -ExeOnly
```

Flash 最后 2 KiB 为两页轮换配置区。应用空间为 62 KiB，整片仍按 64 KiB Flash、20 KiB SRAM 布局。显式保存时，固件先等待键盘已确认释放，再写入另一页。写完校验字段后才写提交标记。相同配置无需再次擦页。

## 硬件

| 信号 | Blue Pill | 外设 |
| --- | --- | --- |
| I2C1 SCL | PB6 | GY-521 SCL |
| I2C1 SDA | PB7 | GY-521 SDA |
| 传感器电源 | 3.3 V / GND | GY-521 VCC / GND |
| SWD | PA13 / PA14 / GND | ST-LINK SWDIO / SWCLK / GND |
| 原生 USB | PA11 / PA12 | 板载 Micro USB |

烧录和 SWD 调试期间只使用一路板卡电源。使用板载 Micro USB 供电时，取下 ST-LINK 向板卡供电的连接，保留 SWD 和共地。阶段一使用板载 8 MHz HSE，系统时钟 72 MHz，I2C1 标准模式 100 kHz。

## 构建与板上验证

使用 Python 3.9+、CMake 3.22+、Ninja、Arm GNU Toolchain 和支持 ST-LINK 的 OpenOCD。脚本优先使用项目里的便携工具，也支持从 PATH 查找。

| 便携工具 | 当前版本 | 查找位置 |
| --- | --- | --- |
| [Arm GNU Toolchain](https://developer.arm.com/downloads/-/arm-gnu-toolchain-downloads) | 14.3.Rel1 | `.tools/bin` |
| [Ninja](https://github.com/ninja-build/ninja/releases/tag/v1.13.2) | 1.13.2 | `.tools/ninja` |
| [xPack OpenOCD](https://github.com/xpack-dev-tools/openocd-xpack/releases/tag/v0.12.0-7) | 0.12.0-7 | `.tools/xpack-openocd-0.12.0-7/bin` |

STM32CubeF1 默认从 `.deps/STM32CubeF1` 读取。首次使用新检出目录时获取固定版本及所需子模块。

```powershell
git clone --depth 1 --branch v1.8.6 https://github.com/STMicroelectronics/STM32CubeF1.git .deps/STM32CubeF1
git -C .deps/STM32CubeF1 submodule update --init --depth 1 Drivers/CMSIS/Device/ST/STM32F1xx Drivers/STM32F1xx_HAL_Driver Middlewares/ST/STM32_USB_Device_Library
python scripts/controller.py build
python scripts/controller.py probe
```

确认只有一路板卡供电后烧录，随后将板子静置并运行验证。

```powershell
python scripts/controller.py flash --confirmed-single-supply
python scripts/controller.py verify
```

烧录脚本先读取 MCU 设备 ID 和 Flash 容量，要求设备 ID 低 12 位为 `0x410`、Flash 为 64 KiB，然后擦写 ELF 占用的应用页，回读校验并启动。生成的 ELF 和链接映射表位于 `build/firmware/`，链接器限制为 62 KiB 应用 Flash、20 KiB SRAM，并预留 1 KiB 栈空间。

普通采样使用 `python scripts/controller.py sample --count 20`。输出包含 WHO_AM_I、三轴加速度、三轴陀螺仪、HAL I2C 错误码、累计样本、故障计数和系统时钟。加速度使用 16384 LSB/g。手持版陀螺仪 ±2000°/s，使用 16.4 LSB/(°/s)。固定安装版 ±250°/s，使用 131 LSB/(°/s)。`ACK` 的两项分别为主机确认的非零方向报告变化次数和全部释放次数。传感器以 200 Hz 更新，命令每约 250 ms 短暂停核，读取快照后立即恢复执行。验证命令检查 ID、六轴静置读数、采样速率和故障计数。

## 姿态验证

固定传感器后，先设定 `firmware/config/settings.h` 里的安装轴、方向符号和滤波系数。默认板坐标为前、左、上，对应传感器 +X、+Y、+Z。正 Pitch 表示前缘压低，正 Roll 表示右缘压低。安装轴可用带符号的 `1`、`2`、`3` 指定，但必须组成右手坐标系。

手持版在连续静止约 750 ms 后记录相对零点，USB 就绪并回中后会点亮 PC13 状态灯。固定安装时，可关闭 `FOOT_BENCH_ANY_NEUTRAL`，使用约 2 秒的静止校准并要求接近水平，或关闭 `FOOT_CAPTURE_LEVEL_AT_BOOT` 使用默认安装坐标的 0°。通过 SWD 手动校准时，让传感器保持水平，再执行以下命令。进度从 `calibrating` 变为 `ready` 后，可观察 `pitch` 和 `roll` 是否接近 0°。手动零点当前仅存于 RAM。

```powershell
python scripts/controller.py calibrate-level
python scripts/controller.py sample --count 20
```

姿态、方向映射和 HID 报告单元测试在本机可用以下命令运行，也可用其他支持 C11 的 CMake 生成器。

```powershell
cmake -S tests -B build/tests -G "Visual Studio 16 2019" -A x64
cmake --build build/tests --config Debug
ctest --test-dir build/tests -C Debug --output-on-failure
```

如果 OpenOCD 报 `open failed`，查看 Windows 是否能识别 `STM32 STLink`（`0483:3748`），并检查是否从有 USB 访问权限的桌面进程运行。本机从沙箱外启动 OpenOCD 后可以访问设备。

[开发进度与验证记录](docs/progress.md)

硬件参考资料包括 [ST STM32F103C8 产品资料](https://www.st.com/en/microcontrollers-microprocessors/stm32f103c8.html)、[ST RM0008](https://www.st.com/resource/en/reference_manual/cd00171190.pdf) 和 [InvenSense MPU-6050 寄存器表](https://www.olimex.com/Products/Modules/Sensors/MOD-MPU6050/resources/RM-MPU-60xxA_rev_4.pdf)。

USB 参考资料包括 [STM32Cube USB Device Library](https://www.st.com/resource/en/user_manual/um1734-stm32cube-usb-device-library-stmicroelectronics.pdf) 和 [USB HID 规范](https://usb.org/hid)。当前 USB 标识沿用 ST 示例，供本地原型调试使用。
