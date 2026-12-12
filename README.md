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
- **登录 Windows 时启动** 默认关闭，勾选后会随当前 Windows 用户登录启动到托盘。程序目录移动后，取消勾选再重新打开开关即可更新路径。
- 最小化或关闭窗口会收进托盘。点脚印图标可恢复窗口。右键菜单可打开窗口、切换键盘输出或选择 **退出程序**。
- JSON 导入和导出用于交换阈值、滤波、迟滞、安装轴、映射和输出设置。姿态零点需要按每台设备的实际安装校准，通过设备的 Flash 保存。

在 **录制方向键** 中点对应按钮，按下并松开一个实体键，再点 **应用设置**。录到另一个方向正在使用的键时，两边的键位会交换。点录制弹窗里的 **取消** 可以保留原键位。录制支持单键，包含方向键、功能键和小键盘。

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
