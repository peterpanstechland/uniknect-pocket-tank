# UniKnect 桌面鱼缸

NUCLEO-F413ZH 在 1.8 英寸 ST7735 上养两条小鱼。中央键把食物撒在选中鱼的上方。鱼按自己的饥饿、精力、个性和周围环境决定是否游过来。鱼缸离线运行，EC200U 的本地文件系统负责存档，养鱼无需 SIM 卡。

![从 COM4 实板显示缓冲区读取的鱼缸，按整数倍放大](com4-frame.png)

## 在套件上运行

屏板叠接在 QADP-EC200UCNAA-Arduino 扩展板上。屏幕走 SPI1，SCK、MOSI、CS 和 D/C 分别接 PA5、PA7、PD14 和 PF12，五向键走 PC1/A3。需要存档时给 EC200U 供电并开机，J308 短接 1–3 和 2–4，让模组 UART 连到 STM32 的 USART6（PG14 发、PG9 收）。鱼缸启动时探测 115200、460800、230400 三种速率。

在本仓库根目录运行以下命令。串口枚举和回归脚本需要 pySerial，可用 `python -m pip install pyserial` 安装。查看目标 ST-LINK 虚拟串口的 `SER=`，把最后一行的 `YOUR_STLINK_SERIAL` 换成自己的序列号。这条命令会接管该板当前的 SRAM 程序。复位或断电重启后，底板从原有 Flash 固件启动。

```powershell
python stm32/build.py
python -m serial.tools.list_ports -v
python stm32/build.py --run YOUR_STLINK_SERIAL
```

仓库包含鱼缸代码、模型表和套件板级驱动。编译依赖 Arm GCC、STM32F4 CMSIS 和 FreeRTOS；加载到 SRAM 时还需要 OpenOCD。构建脚本默认在用户目录的 `.platformio/packages` 查找它们。本次使用的 PlatformIO 包为 `toolchain-gccarmnoneeabi 1.70201.0`、`framework-arduinopico 1.50600.0`（提供 CMSIS 和 FreeRTOS 源码）及 `tool-openocd 3.1200.0`。

| 环境变量 | 其他安装位置所需的目录 |
| --- | --- |
| `PLATFORMIO_PACKAGES_DIR` | PlatformIO 软件包根目录 |
| `ARM_GCC_BIN` | 含 `arm-none-eabi-gcc`、`arm-none-eabi-size` 和 `arm-none-eabi-objcopy` 的目录 |
| `STM32_CMSIS_DIR` | 含 `Core/Include` 与 `Device/ST/STM32F4xx` 的 CMSIS 目录，需要 F413 头文件及 GCC 启动汇编 |
| `FREERTOS_DIR` | 含 `tasks.c`、`portable/GCC/ARM_CM4F` 和 `portable/MemMang/heap_4.c` 的内核目录 |
| `OPENOCD_DIR` | 含 `bin/openocd` 与 `openocd/scripts` 的 OpenOCD 工具包 |

若要为专用板生成上电自启镜像，运行 `python stm32/build.py --target flash`。产物是 `build/flash/pocket-tank.elf` 和以 `0x08000000` 为起点的 `pocket-tank.bin`。本次实板运行的是 SRAM 版本，Flash 版本已完成编译和链接地址检查。[预编译固件](https://github.com/peterpanstechland/uniknect-pocket-tank/releases)

## 怎么养

| 屏板操作 | 鱼缸中的效果 |
| --- | --- |
| 向下拨一下 | 选下一条鱼。鱼头上方的小箭头对应下方的名字、当前行为、饥饿和信任数值。 |
| 向上拨一下 | 依次切换投喂、探访、擦玻璃、修水草和灯光。底行显示当前操作。 |
| 中央短按 | 执行底行操作。初始为 `FEED`，一次最多撒三粒。鱼实际吃到玩家投的食物才计入喂养进度。 |
| 切到 `HOLD TO VISIT` 后按住中央键 | 在鱼缸中央停留几秒，愿意靠近的鱼会游过来。 |

鱼群的运动、摄食、成长阶段、信任、里程碑和满足条件后的繁殖沿用上游 C 代码。初始名字和配色取自上游预设。这一版做了适合 128 × 160 屏的鱼缸和状态栏，原版商店、装饰布置、取名界面、联网互动和 OTA 尚未移植。

### 存档

鱼缸按上游节奏在养成事件发生后保存，写入间隔至少约 30 秒，另有约 10 分钟的周期保存。首次设置和主动保存会立即写入。两个文件 `UFS:ptank_a.sav`、`UFS:ptank_b.sav` 轮流使用，写完会关闭并重新读取，核对序号、长度和 CRC。启动时读最新有效副本。模组时钟有效时会按离开时长补算，采用上游七天的上限。

右上角显示 `RAM` 表示当前无法保存，鱼缸仍可游玩。检查模组供电、开机状态和 J308 后重新启动鱼缸。通过 ST-LINK 虚拟串口以 115200 波特发送一行 `SAVE` 可立即存档，成功回显 `TANK SAVE VERIFIED`。同一串口也接受 `UP`、`DOWN`、`PRESS`。串口的 `PRESS` 在探访模式模拟一次 4.5 秒的长按。

## 板上的鱼脑

移植基线为 Pocket Tank v0.3.9.2，提交 `6fa7d63f7e0a6a25ef95e5a460df795d4657f43b`。这个版本按 MIT 许可证发布。上游此后更换了许可证，工作区保留了所用版本的原许可证、鱼群与养成源码，以及从同版渲染器提取的字体。[固定版本](https://github.com/mediacutlet/pocket-tank/tree/6fa7d63f7e0a6a25ef95e5a460df795d4657f43b) · [本地许可证](upstream/LICENSE) · [上游版本许可说明](https://github.com/mediacutlet/pocket-tank/blob/main/NOTICE)

上游 4 位鱼脑权重占 7,557,640 字节。F413ZH 有 1.5 MB Flash 和 320 KB SRAM。为在现有套件上独立运行，电脑用上游原生 Q4 推理引擎标注场景，再把动作概率和紧迫度蒸馏为一棵决策树。板端使用 16 个数值或分档特征，并按叶节点的概率抽样。因此同一条鱼在相近场景下也可以做出不同选择。[STM32F413ZH 规格](https://www.st.com/en/microcontrollers-microprocessors/stm32f413zh.html) · [板端推理](stm32/advisor.c)

训练使用 4,096 个生成场景。在另一随机种子生成的 768 个留出场景上，量化后概率最高的动作有 582 个与原鱼脑一致（75.8%）。这是两个模型在模拟场景上的一致率。留出集里原模型仅 7 次把嬉戏选为第一，单项行为的覆盖程度不均。

固件构建直接使用随项目保存的模型表。需要重训时，先取得上面固定版本的完整源码，再在装有 NumPy、scikit-learn 和本机 C 编译器的环境中运行下列命令。脚本通过上游的场景生成器和模型文件重新标注、拟合并导出 `stm32/policy.inc`。

```powershell
python tools/distill.py <上游源码目录> --cc gcc --jobs 6
```

## 实板验证

2026-12-03 在 COM4 对应的 STM32F413 和 EC200U 上完成 SRAM 加载与逐字节校验。两条鱼在板端运行，局部刷新实测约 25 帧/秒。通过串口调用与屏板按键共用的操作，验证了投喂增加食粒、选鱼、切换并执行四种其他操作、主动保存，以及重新加载程序后从模组恢复。页首图片取自该板的显示缓冲区。实体键手感、鱼的完整生长繁殖周期及 Flash 冷启动尚未实测。

要复测，先编译 SRAM 镜像，再执行 `python tools/check_board.py COM4`（请用实际串口名）。回归会两次重载所选板的 SRAM 程序，操作并保存当前鱼缸，最后留下恢复后的鱼缸运行。
