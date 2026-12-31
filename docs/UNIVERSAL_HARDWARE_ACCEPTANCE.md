# Universal TX 实体硬件验收清单

本清单用于真实 SuperMini nRF52840、目标 PCB 和 PCB4_1 RX Bridge。勾选结果前应记录板号、固件 SHA-256、配置 JSON SHA-256、供电方式、测试日期和接收器版本。

## 安全与启动

- [ ] 空白配置启动后进入 SAFE_UNCONFIGURED，RF 无发送。
- [ ] 未配置时除 RESET 与 SWD 外 GPIO 为隔离输入，无意外短路或外设供电。
- [ ] P0.13 未被驱动为低电平。配置 EXTVCC 时测得电源轨正常。
- [ ] PSELRESET 冲突配置被拒绝。P0.00/P0.01 与 LF 晶振冲突配置被拒绝。
- [ ] NFC GPIO 配置按需清除 UICR NFC 保护并仅复位一次。

## WebHID 与 Flash

- [ ] 电池供电且 VBUS=0 时 NRF_USBD 保持关闭，RF 与低功耗运行正常。
- [ ] 从 UF2 盘升级普通固件，盘消失后保持接线，无需按复位键即可枚举为 `CAFE:5285`。分别验证双击复位和网页重启进引导盘两种入口。
- [ ] 接口 0 为 64 字节 Vendor HID，GET_INFO 和完整配置可读。升级前后逐字节比对布局、硬件配置和配对参数。
- [ ] 接口 1 为 HID 游戏手柄。在网页连接期间用 `joy.cpl` 测试方向帽、19 个按钮的映射及松键回中。
- [ ] 成功枚举后保持连接至少 10 秒，挂起再恢复，无意外重连。接入仅供电 USB 时不得周期性重启。
- [ ] USB 热拔插后 USBD、HFCLK 和 RF 状态按预期切换，反复插拔无死锁。
- [ ] 写入配置后逐字节回读匹配。覆盖配置最大长度和空布局长度。
- [ ] 在擦除、payload、header 和 commit marker 写入阶段切断供电，重启后始终恢复旧配置或完整新配置。
- [ ] 配置损坏、CRC 错误、越界长度、缺失 chunk、重复 GPIO 与非法 AIN 均被拒绝。
- [ ] 擦除配置后进入 SAFE_UNCONFIGURED，网络配对页保持不变。
- [ ] REBOOT_UF2 进入 UF2 Bootloader，不覆盖配置外的 Bootloader/SoftDevice 区域。

## 输入、SOCD 与无线

- [ ] 依据该 PCB 的 GPIO 表逐个验证所有物理按键及布局高亮。
- [ ] 验证 4 个方向、A1..A14、F1..F5 位定义和冻结接收器兼容。
- [ ] Neutral SOCD 下 Left+Right、Up+Down 均输出 Neutral。
- [ ] 验证设置的去抖时间、锁定输入、特殊层输入和 selector 电压边界。
- [ ] 验证无线配对、手动 Pairing ID/信道写入、重新上电恢复和 TX/RX 参数匹配。
- [ ] 测量连续按键延迟、三信道 burst 时序、丢包恢复和 150 ms link-loss release。
- [ ] 分别测量有线 VBUS、无线空闲、持续按键、OLED/RGB 开启时的电流。
- [ ] 验证 19 键完整功能只对真实 20cm PCB 记录通过。

## UF2

- [ ] 普通 Universal TX UF2 只覆盖 `0x26000..0xE8FFF`，保留配置和无线配对页。
- [ ] 离线完整 UF2 的 Slot A 位于 `0xE9000`，Slot B 位于 `0xEA000` 且全部为 `0xFF`。
- [ ] UF2 Family ID 为 `0xADA52840`，在目标 Bootloader 上升级并回读布局。
- [ ] 20cm 和 ProMicro 预设分别烧录到对应硬件并核对尺寸、位置和 GPIO。
