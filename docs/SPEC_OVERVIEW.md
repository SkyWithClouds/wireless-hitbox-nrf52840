# V2 一体式 8kHz 无线 Hitbox — 冻结工程规范总览

> 本文档为 `wireless-hitbox-nrf52840` 与 `wireless-hitbox-at32f405` 双仓共用的冻结硬件与协议基线（V2 架构）。任何固件实现均需严格遵守本规范中的引脚分配、两条固件电气铁律及 12 字节通信帧定义。

## 1. 系统双仓架构

- **发射端仓 + 接收无线桥仓**：[`SkyWithClouds/wireless-hitbox-nrf52840`](https://github.com/SkyWithClouds/wireless-hitbox-nrf52840)
  - 产出 `v2_tx_nrf52840.uf2`（一体式发射端）与 `v2_rx_nrf52840_bridge.uf2`（8K 接收端无线桥）。
- **接收端 USB 8K 主控仓**：[`SkyWithClouds/wireless-hitbox-at32f405`](https://github.com/SkyWithClouds/wireless-hitbox-at32f405)
  - 产出 `v2_rx_at32f405_8k.uf2`（PC 8kHz USB HS / PS5 1kHz 降级 + USB-A 验证器透传）及 CherryUF2 支持。

```text
[V2 Integrated Wireless 8kHz + Passthrough]
Buttons -> nRF52840(TX) ==[2Mbps RF, 40us RU_Fast]==> nRF52840(RX SPIS <=8MHz) --[6-wire SPI]--> AT32F405(RX) --[USB HS 8kHz / PS5 FS 1kHz]--> Host
                                                                                                         ^
                                                                                                  [USB FS Host]
                                                                                                  Auth Dongle (PS4/PS5/Xbox)
```

---

## 2. 接收端已冻结硬件规范（`8K接收器` · `PCB4_1` · 51 器件）

`PCB4_1` 原理图与 4 层 PCB 已冻结通过严格 DRC 验收，**固件严禁改动任何 GPIO 引脚映射**：

### 2.1 `U3` (`AT32F405CCT7`, LQFP48) 引脚分配
| 物理引脚 | 芯片引脚名 | 网络名 | 目标连接器件 / 引脚 | 功能说明 |
| :---: | :--- | :--- | :--- | :--- |
| **1, 9, 28, 48** | `VDD, VDDA` | `+3V3` | `U2-22 (SuperMini 3.3V)` | 由模组板载 `ME6217` 统一供 `3.3V` |
| **8, 23, 47** | `VSSA, VSS` | `GND` | `GND` | 地 |
| **5, 6** | `PF0, PF1` | `HEXT_IN/OUT` | `Y1 (12MHz)` + `C7, C8 (30pF)` | **12 MHz 外部晶振（OTGHS 硬性要求）** |
| **7** | `NRST` | `NRST` | `R1 (10k)` 上拉, `SW1` 接地 | 硬件复位（双击进 CherryUF2） |
| **44** | `PF11/BOOT0` | `BOOT0` | `R2 (10k)` 下拉, `SW2` 接 `+3V3` | 出厂 ROM DFU 引导 |
| **25** | `OTGHS1_R` | `OTGHS1_R` | `R3 (12kΩ 1%)` 接地 | OTGHS PHY 精密参考电阻 |
| **26, 27** | `OTGHS1_D-/D+` | `USB_HS_DM/DP` | `U4 (USBLC6)` ↔ `J1` 主 Type-C | **PC 8kHz USB HS / PS5 1kHz USB FS** |
| **30** | `PA9` | `VBUS_DET` | `R18 (100k)` ↔ `VBUS_HS`, `R19 (100k)` ↔ `GND` | **主口 5V 1:1 分压检测（约 2.5V）** |
| **29** | `PA8` | `USB_HOST_EN` | `U6 (MT9700 EN)` + `R6 (10k)` 下拉 | USB-A 验证器 340mA 限流供电使能 |
| **32, 33** | `PA11, PA12` | `USB_FS_DM/DP` | `U5 (USBLC6)` ↔ `J2` USB-A | PS4/PS5/Xbox 引导验证器 USB FS Host |
| **14..17** | `PA4..PA7` | `SPI_CS_N/SCK/MISO/MOSI` | 经 `R12..R15 (470Ω)` → `U2-6..9` | SPI1 Master（时钟 ≤ 8 MHz） |
| **18, 19** | `PB0, PB1` | `RF_IRQ, SYNC_SOF` | 经 `R16, R17 (470Ω)` → `U2-10, 11` | 无线新包中断与 125µs SOF 同步 |
| **34, 37** | `PA13, PA14` | `SWDIO, SWDCLK` | `J4` SWD 4P | SWD 调试接口 |
| **10, 2, 22** | `PA0, PC13, PB12` | `BTN_MODE, LED_RF, LED_MODE` | `SW3`、`LED2 (绿)`、`LED3 (蓝)` | 模式按键（低有效）与状态灯（低亮） |

### 2.2 `U2` (`SuperMini_nRF52840_SMD`, 29P) 引脚分配
| 模组引脚 | 丝印 / GPIO | 网络名 | 连接说明 |
| :---: | :--- | :--- | :--- |
| **25, 26** | `RAW/BAT+, B+/BAT+` | `NRF_VIN` | 接 `D1 (B5819W)` 阴极 |
| **22** | `VCC/3V3 (EXTVCC)` | `+3V3` | **整板 3.3V 稳压输出（由 `ME6217` 提供）** |
| **6..9** | `P0.17/20/22/24 (D2..D5)` | `NRF_CS_N/SCK/MISO/MOSI` | 经 `470Ω` 接 `AT32 PA4..PA7`（`SPIS` 从机 ≤ 8 MHz） |
| **10, 11** | `P1.00, P0.11 (D6, D7)` | `NRF_IRQ, NRF_SOF` | 经 `470Ω` 接 `AT32 PB0, PB1` |
| **23** | `RST (P0.18)` | `NRF_RST` | 接 `SW4` 对地复位（双击进 Adafruit UF2） |
| **1, 4, 5, 24** | `B-/GND, GND` | `GND` | 共地 |

### 2.3 ⚠️ 两条固件电气铁律（绝对不可违反）
1. **`nRF52840` 严禁拉低 `P0.13`**：`P0.13` 控制模组板载 `ME6217` 使能端（内部 10MΩ 上拉默认开启），整板 `AT32` 与外设均由其 `U2-22` 供电。固件**严禁将 `P0.13` 设为输出低电平**（保持高电平或高阻输入）。
2. **`AT32` 仅插小口刷机时必须静默**：上电与运行期间读取 `PA9 (VBUS_DET)`。当 `VBUS_DET = LOW`（仅插 `SuperMini` 小口刷 UF2 固件）时，`AT32` **必须保持静默**：不挂接 `OTGHS1` 高速 USB Device，且保持 `PA8` 为低电平/高阻，不开启 USB-A 电源开关 `U6`。

---

## 3. 发射端基线（DSH-01 单大 PCB 一体式 TX）

- **主控**：单块 `SuperMini nRF52840` 焊装于 `272.50 × 143.80 × 1.60 mm` 单大主板。
- **按键输入**：
  - **18 颗 Kailh Choc V1 主键**：GPIO 独立直连接地触发，PCB 上配 `4.7kΩ - 10kΩ` 外部硬件上拉电阻；固件使用 **Eager 去抖（按下 0 ms 触发）**，禁止仅靠内部弱上拉。
  - **5 颗后右功能键（`EVQP1K05M`）**：通过同板 8 位 GPIO 扩展器（预留中断）接入。
  - **物理赛事锁开关（`TOURNAMENT_LOCK`）** 与 **电源开关**：硬件/固件屏蔽 `Start / Options / Home` 等系统键。
- **赛事与供电**：
  - 1S 3.7V 软包锂电池（3500–5000 mAh，JST PH 2P）+ 电量百分比采集。
  - 内置 **CPT 规范 SOCD 清洗**（左+右=回中，上+下=回中），**严禁硬件宏与连发（Turbo）**。
- **PS5 / 主机模式硬规则**：当切至 PS5 模式时，接收端 `AT32` 必须强制降级为 **USB Full-Speed (1000 Hz)** 描述符，严禁向 PS5 发送 8kHz 高速报告。

---

## 4. 统一 12 字节帧与无线/USB 协议规范

- **共享结构体（`common/protocol.h`）**：1 字节对齐小端序 `hitbox_packet_t`（`SPI_FRAME_SIZE = 12`）：
  - `magic (0xA5)`、`seq_id (0-255)`、`flags`（`bit0`: SOCD、`bit1`: 赛事锁、`bit2`: 心跳、`bit3`: 模式切换）、`battery_pct (0-100)`、`uint32_t buttons`、`int8_t lx/ly`、`reserved (0)`、`crc8`（CRC-8/MAXIM 覆盖前 11 字节）。
- **nRF52840 射频层**：
  - `RADIO_MODE_MODE_Nrf_2Mbit`（2 Mbps）+ `RADIO_MODECNF0_RU_Fast`（40 µs 快速起振）。
  - 空闲时维持低频心跳包并进入低功耗休眠；DSH-01 使用三个频点、三轮相同序号的事件突发，TXEN 间距 160 µs，详见[相位边界与台架](TX_FLASH_AND_BENCH.md)。
  - 接收端收到首帧 CRC8 通过且 `seq_id` 更新的包后立刻拉高 `RF_IRQ`，丢弃重复 `seq_id`。
- **AT32F405 USB 层**：
  - 采用 **CherryUSB Device (J1)**、**TinyUSB FIFO Host (J2)** 与 **CherryUF2**（首次可在 J4 通过 SWD 按 HEX 地址刷入 PCB4_1 专用 CherryUF2；J2 为 Host 口，日常双击 `NRST` 在主 Type-C 口拖拽 `.uf2` 更新）。
  - `gcc-arm-none-eabi` + CMake + Ninja 于 GitHub Actions (`ubuntu-latest`) 自动编译。

## PCB4_1 USB stack decision

J1 OTGHS1 uses CherryUSB Device. J2 OTGFS1 on PA11/PA12 uses TinyUSB Host with DWC2 FIFO interrupts and DMA disabled. PC mode gates the FS controller clock, disables its NVIC interrupt and holds PA8 low. Only console mode with PA9 high can enable J2. PA9 falling disconnects J1 and clears PA8. Initial bench acceptance uses a PC for both negotiated speeds. Console and authenticator compatibility require separate evidence.

发射端原理图使用 [DSH-01 完整引脚表](TX_PINOUT.md)。
