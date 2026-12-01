# wireless-hitbox-nrf52840

V2 一体式 8kHz 无线 Hitbox 项目 **nRF52840 固件仓库**（与 [`wireless-hitbox-at32f405`](https://github.com/SkyWithClouds/wireless-hitbox-at32f405) 配套）。

## 仓库职责与最终产物

1. **`v2_rx_nrf52840_bridge.uf2`** —— 8K 无线接收器（已冻结 `PCB4_1`）无线接收桥固件：
   - 2 Mbps 私有 2.4GHz 射频（`RADIO_MODECNF0_RU_Fast` 40 µs 快速起振），CRC-8/MAXIM 校验与 `seq_id` 去重；
   - 收到有效新包立刻拉高 `RF_IRQ (P1.00 → AT32 PB0)`，经 ≤ 8 MHz `SPIS` 从机将 12 字节帧送给 `AT32F405`；
   - 接收 `SYNC_SOF (P0.11 ← AT32 PB1)` 125 µs 同步窄脉冲；
   - **电气铁律**：严禁将 `P0.13` 设为输出低电平（防止切断模组板载 `ME6217` 对整板 `+3V3` 供电）。

2. **`v2_tx_nrf52840.uf2`** —— DSH-01 一体式单大 PCB 发射端固件：
   - 单块 `SuperMini nRF52840`，18 路外部硬件上拉主键（Eager 0 ms 去抖）+ 5 路功能键（8 位 GPIO 扩展器 + 中断）+ `TOURNAMENT_LOCK` + 电量采集；
   - 内置 CPT 合规 SOCD（中立清洗），**严禁硬件宏与连发（Turbo）**；
   - 多频点突发冗余发包 + 空闲低频心跳与低功耗休眠。

## 目录结构

```text
├── .github/workflows/build-nrf52840.yml   # GitHub Actions 协议测试与固件构建
├── AGENTS.md                              # 面向自动化编码代理的仓内工程约束
├── common/protocol.h                      # 12 字节共享线格式与 CRC-8/MAXIM（与 AT32 仓完全一致）
├── docs/SPEC_OVERVIEW.md                  # 冻结版硬件引脚、电气铁律与协议规范
└── tests/test_protocol.c                  # 固定测试向量单元测试
```

详细硬件引脚表与协议定义见 [docs/SPEC_OVERVIEW.md](docs/SPEC_OVERVIEW.md)。

阶段 2 的交付是 [PCB4_1 接收桥](receiver/bridge.c)。Actions 中下载 v2_rx_nrf52840_bridge，按[模组烧录说明](docs/RX_FLASH.md)检查应用地址。[按键位分配](docs/BUTTONS.md)与 AT32 仓做逐字节比对。同一运行的 v2_tx_nrf52840 包用于 DSH-01。见[原理图引脚表](docs/TX_PINOUT.md)和[端到端台架步骤](docs/TX_FLASH_AND_BENCH.md)。
