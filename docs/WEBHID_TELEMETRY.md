# Universal TX WebHID 只读遥测（命令 0x08）v1

本约定为增量扩展：`0x01`–`0x07` 的请求/响应结构、长度和既有行为保持不变；配对页、RF 协议、`PCB4_1` 引脚和 `P0.13` 保护均未改动。`0x08` 只读，不改变设备状态。

## 请求

| 字段 | 值 |
| --- | --- |
| 报告 | HID 输出报告 ID 0，64 字节 |
| 命令 | `0x08` |
| payload 长度 | `0`（非 0 返回状态 `1` 长度或范围错误） |

## 响应 payload（固定 16 字节，小端序）

| 偏移 | 长度 | 字段 | 说明 |
| ---: | ---: | --- | --- |
| 0 | 1 | `version` | 遥测版本，当前为 `1` |
| 1 | 1 | `caps` | 能力位图，见下表 |
| 2 | 1 | `validity` | 样本有效性位图，见下表 |
| 3 | 1 | `source` | 采样来源：`0` 无，`1` 内部 VDDH/5，`2` 外部 AIN 分压 |
| 4 | 1 | `usb_present` | `1` 表示 nRF `VBUSDETECT` 检测到 USB 供电；不代表正在充电 |
| 5 | 1 | `percent` | 仅在 `VALID_ESTIMATE` 置位时为 0–100；否则为 `0xFF` |
| 6 | 2 | `raw_mv` | SAADC 引脚实测电压 mV（内部源为 VDDH/5；外部源为分压点） |
| 8 | 2 | `mv` | 按配置换算后的实际电压 mV（内部源 ×5；外部源 ×`divider_num/divider_den`），超过 65535 时钳位 |
| 10 | 2 | `seq` | 采样尝试序号，每次 5 秒采样周期递增（成功或失败） |
| 12 | 4 | `age_ms` | 距最近一次采样尝试的毫秒数；从未采样为 `0xFFFFFFFF` |

### `caps` 能力位

| 位 | 名称 | 含义 |
| ---: | --- | --- |
| 0 | `MV` | 支持返回真实电压 mV |
| 1 | `AGE` | 支持样本序号与年龄 |
| 2 | `USB` | 支持 USB VBUS 检测 |
| 3 | `CELL_SOURCE` | 当前有效配置使用外部 AIN 分压（可测电芯） |
| 4 | `RAIL_SOURCE` | 当前有效配置使用内部 VDDH/5 |
| 5 | `CONFIG_WRITE` | 支持既有 `0x01`–`0x07` 配置命令 |

能力位 `3/4` 仅在存在有效板卡配置时给出；配置无效时只返回基础能力位且无采样。

### `validity` 有效性位

| 位 | 名称 | 含义 |
| ---: | --- | --- |
| 0 | `SAMPLE` | 最近一次 ADC 转换成功，`raw_mv/mv/source` 有效 |
| 1 | `FRESH` | 样本年龄不超过 15000 ms |
| 2 | `CELL` | 样本代表电芯/电池端，而不是 USB 供电轨 |
| 3 | `ESTIMATE` | 可估算百分比：`SAMPLE + FRESH + CELL` 且 `percent` 有效 |

### 供电轨规则

- 内部 `VDDH/5` 在 `usb_present=1` 时跟随 USB 供电轨，`CELL` 与 `ESTIMATE` 必须清零，`percent=0xFF`，不得当作电芯电压或据此估算电量。
- 外部 AIN 分压（`CELL_SOURCE`）作为电芯采样来源；充电和负载仍会影响读数。
- 采样复用 `tx_io.c` 的 `adc_mv()` 与 `battery.h` 的七点曲线；旧命令 `0x01`/`0x04` 的 `battery` 百分比字段保持原结构和原刷新行为。
- 配置重新载入时清空遥测快照；新一轮的首次采样在 USB 首次枚举完成后进行（首次枚举前不采样），之后每 5 秒采样。ADC 等待同时受 RTC 和自旋计数限制，采样超时或失败只清空 `SAMPLE` 等有效位，不阻塞 USB 启动服务、配置命令或标准游戏接口。

## 旧设备兼容

旧固件对 `0x08` 返回状态 `5`（未知命令）。`web/webhid.mjs` 的 `HitboxHID.telemetry()` 此时返回 `null` 并置 `telemetrySupported=false`，不抛出异常；`0x01`–`0x07` 与旧设备交互不受影响。新固件收到 `0x08` 则返回上述 16 字节记录，置 `telemetrySupported=true`。

`parseTelemetry(bytes)` 为纯解析函数，校验长度、版本、来源枚举、供电标志与百分比范围，并返回：

`{ version, capabilities:{mv,age,usb,cellSource,railSource,configWrite}, valid, fresh, cell, estimateValid, source, usbPresent, rawMv, mv, percent, sampleSeq, ageMs }`

其中 `percent` 和 `ageMs` 在无有效值时为 `null`。
