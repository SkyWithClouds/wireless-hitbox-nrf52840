# DSH-01 单大 PCB 原理图与 BOM

适配 272.50 × 143.80 × 1.60 mm 主板。U1 采用 P1 机械基线的 SuperMini 29P，以下编号供原理图标号及 ERC 使用。[固件引脚表](TX_PINOUT.md)

## 主键

K 为可更换 Choc V1 键轴，X 为同轴安装的 B 面热插拔座。X 的一个触点接表中信号，另一个接 GND；每根信号经本行 4.7 kΩ 电阻独立上拉至 EXTVCC。定位孔和塑件无电气连接。

| 键轴 / 座 | 信号 | 模组焊盘 | 上拉 | 协议 bit / 动作 |
|---|---|---|---|---|
| K07 / X07 | KEY_K07 | U1-2 P0.06 | R1 | 0 / Up |
| K02 / X02 | KEY_K02 | U1-3 P0.08 | R2 | 1 / Down |
| K01 / X01 | KEY_K01 | U1-8 P0.22 | R3 | 2 / Left |
| K03 / X03 | KEY_K03 | U1-9 P0.24 | R4 | 3 / Right |
| K04 / X04 | KEY_K04 | U1-10 P1.00 | R5 | 4 / A1 |
| K05 / X05 | KEY_K05 | U1-11 P0.11 | R6 | 5 / A2 |
| K06 / X06 | KEY_K06 | U1-12 P1.04 | R7 | 6 / A3 |
| K08 / X08 | KEY_K08 | U1-13 P1.06 | R8 | 7 / A4 |
| K09 / X09 | KEY_K09 | U1-14 P0.09 | R9 | 8 / A5 |
| K10 / X10 | KEY_K10 | U1-15 P0.10 | R10 | 9 / A6 |
| K11 / X11 | KEY_K11 | U1-16 P1.11 | R11 | 10 / A7 |
| K12 / X12 | KEY_K12 | U1-17 P1.13 | R12 | 11 / A8 |
| K13 / X13 | KEY_K13 | U1-18 P1.15 | R13 | 12 / A9 |
| K14 / X14 | KEY_K14 | U1-19 P0.02 | R14 | 13 / A10 |
| K15 / X15 | KEY_K15 | U1-20 P0.29 | R15 | 14 / A11 |
| K16 / X16 | KEY_K16 | U1-27 P1.01 | R16 | 15 / A12 |
| K17 / X17 | KEY_K17 | U1-28 P1.02 | R17 | 16 / A13 |
| K18 / X18 | KEY_K18 | U1-29 P1.07 | R18 | 17 / A14 |

## 其余网络

| 网络 | 器件与端子 |
|---|---|
| GND | U1-1/4/5/24、U2-1/2/3/8、U3-2、J1 地脚与屏蔽壳、J2 电池负、去耦回路。U2 地址为 0x20。 |
| EXTVCC | U1-22 输出 → U2-16、U3-5、C1/C2 各 100 nF 至地及各上拉。U1 内部 P0.13 保持高阻。 |
| SDA / SCL | U1-6 P0.17 → U2-15，U1-7 P0.20 → U2-14；R19/R20 各 4.7 kΩ 上拉。 |
| F1/F2/F3/F4/F5 | U2-4/5/6/7/9 各接一个 EVQP1K05M 的 A 侧，B 侧接地；同一端子的两焊脚同网。R21–R25 各 10 kΩ 上拉，依次对应 bit 18–22。 |
| TOURNAMENT_LOCK | U2-10 经 R26 10 kΩ 上拉。SW1 公共端接该网，解锁端接地，锁定端悬空。 |
| EXP_INT_N | U2-13、U3-3 NC，R27 10 kΩ 上拉。 |
| ADC_SELECT | U2-11 → U3-6 IN，R29 100 kΩ 下拉。U2-12 保留输入，经 R28 10 kΩ 下拉。 |
| INT_AIN | U3-4 COM → U1-21 P0.31。U3-1 NO 接 VBAT_HALF。 |
| VBAT_HALF | VBAT_SW → R30 100 kΩ → VBAT_HALF → R31 100 kΩ → GND，C3 10 nF 从中点至地。 |
| 受保护 1S / 电源拨钮 | J2 BAT+ → Q1 漏极；Q1/Q2 源极相连，Q2 漏极 → VBAT_SW → U1-25/26。两管栅极相连，R32 100 kΩ 从公共源极接栅极。SW2 公共端接栅极，ON 端接地，OFF 端悬空。背靠背 P 管构成负载开关，开启后可双向通过模块充电电流。J2 极性按实际线束标注。 |
| USB-C 烧录与充电 | J1 VBUS 全部并接 U1 原 USB VBUS 焊点及 D1-5；A6/B6 合并后经 D1 的 1/6 通道到 U1 原 USB D+，A7/B7 经 3/4 通道到 D−，D1-2 接地。CC1/CC2 经 R33/R34 各 5.1 kΩ 独立接地，SBU 悬空。模组去原母座或采用经验证的焊盘转接，主板 CC 网络终止在 J1。预留差分测试点，避免长支线。 |
| RST / 调试 | U1-23 P0.18 → SW3 瞬时接地，两次短按进入 UF2。SWDIO/SWCLK 取模块测试点，配 GND 和目标参考电压，预留 VBAT_SW、EXTVCC、INT_AIN、SDA、SCL 焊点。 |

供电选型假设为采用带 PCM 的 1S 软包、沿用模组内置充电器。SW2 开启时充电，关闭时隔离电池；接 USB 时模组仍可工作及刷写。主板不并联第二个充电器。选定模组批次后核对充电设定、电池允许充电电流、模块焊点与 USB 差分极性。天线面向 +Y，全层净空沿用 P1。中央 27–29 号焊点及母座外壳脚需与实物顶视、底视转换复核。

## 采购清单

| 位号 | 数量 | 型号 / 封装 | LCSC 目录 |
|---|---:|---|---|
| U1 | 1 | NoLogo SuperMini / ProMicro nRF52840，中央三焊盘，带 Adafruit UF2 | 指定模组外购，按[原厂图](https://www.nologo.tech/product/otherboard/NRF52840.html)验批次 |
| U2 | 1 | TI TCA9534PWR，TSSOP-16 | [C783615](https://www.lcsc.com/product-detail/C783615.html) |
| U3 | 1 | TI TS5A3159DBVR，SOT-23-6 | [C92485](https://www.lcsc.com/product-detail/C92485.html) |
| K01–K18 | 18 | 推荐 Kailh CPG135001D01，Choc V1 红轴 | [C400229](https://www.lcsc.com/product-detail/C400229.html) |
| X01–X18 | 18 | Kailh CPG135001S30，Choc V1 热插拔座 | [C5333465](https://www.lcsc.com/product-detail/C5333465.html) |
| F1–F5 | 5 | Panasonic EVQP1K05M，5.0 mm 高，1.0 mm 行程 | 厂家料号锁定；LCSC 同型号编号未核实，可按[原厂料号](https://industry.panasonic.com/global/en/products/control/switch/light-touch/number/evqp1k05m)外购 |
| SW1/SW2 | 2 | C&K JS102011SAQN，SPDT 侧拨 | [C221660](https://www.lcsc.com/product-detail/C221660.html) |
| SW3 | 1 | XKB TS-1187A-B-A-B，复位轻触 | [C318884](https://www.lcsc.com/product-detail/C318884.html) |
| J1 / J2 | 各 1 | GCT USB4105-GF-A / JST S2B-PH-SM4-TB(LF)(SN) | [C3020560](https://www.lcsc.com/product-detail/C3020560.html) / [C295747](https://www.lcsc.com/product-detail/C295747.html) |
| D1 | 1 | ST USBLC6-2SC6，SOT-23-6 | [C7519](https://www.lcsc.com/product-detail/C7519.html) |
| Q1/Q2 | 2 | AOS AO3401A，SOT-23，1=G、2=S、3=D | [C15127](https://www.lcsc.com/product-detail/C15127.html) |
| R1–R20 | 20 | 4.7 kΩ 1% 0603，0603WAF4701T5E | [C23162](https://www.lcsc.com/product-detail/C23162.html) |
| R21–R28 | 8 | 10 kΩ 1% 0603，0603WAF1002T5E | [C25804](https://www.lcsc.com/product-detail/C25804.html) |
| R29–R32 | 4 | 100 kΩ 1% 0603，0603WAF1003T5E | [C25803](https://www.lcsc.com/product-detail/C25803.html) |
| R33/R34 | 2 | 5.1 kΩ 1% 0603，0603WAF5101T5E | [C23186](https://www.lcsc.com/product-detail/C23186.html) |
| C1/C2 | 2 | 100 nF X7R 0603，CC0603KRX7R9BB104 | [C14663](https://www.lcsc.com/product-detail/C14663.html) |
| C3 | 1 | 10 nF X7R 0603，0603B103K500NT | [C57112](https://www.lcsc.com/product-detail/C57112.html) |
| BAT1 | 1 | 带保护及匹配 PH2P 线束的 1S 3500–5000 mAh 软包，按 P1 仓高验尺寸与极性 | 按成品包外购 |
