# Universal nRF52840 固件与配置器使用说明

## 使用网页配置器

1. 双击交付目录中的 `hitbox-configurator-offline.html`。也可解压 `web-configurator-offline.zip` 获得同一文件。单独复制 HTML 到任意电脑即可使用，内含样式、脚本、Schema、两份预设和 Universal TX BIN。无需网络或本地服务器。请将 HTML 留在电脑上，只有 UF2 需要拖入开发板。
2. 选择 `20cm_nrf` 或 `promicro_17key`，也可以导入 `hitbox-profile/v1` JSON。
3. 在布局图中选中按键，编辑 GPIO、动作、层绑定、尺寸和坐标。外设与系统页可设置 OLED、RGB、电池、选择器、去抖、SOCD 和休眠时间。
4. 导出 JSON 以保存编辑结果。连接设备后可以写入 Flash 并读取回完整布局验证。
5. 离线 UF2 导出会包含应用区、配置 Slot A 和擦除状态 Slot B。该文件适合空白设备配置。普通固件升级 UF2 不包含配置页，适合保留板卡配置和无线配对数据的升级。

## 首次烧录与升级

1. 确认发射板已有匹配的 Adafruit UF2 Bootloader 和应用起始地址 0x26000。先核对板号及引脚表，尤其是供电、NFC 和晶振。首次验证建议先刷普通版，接 USB 检查接线。
2. 按开发板说明进入 Bootloader，或在已连接的配置器里点击“重启至 UF2 Bootloader”。把所需的一个 UF2 拖入 NICENANO / SUPERMINI 盘，等待写入完成。不要把 RX Bridge 文件烧到发射器。
3. 普通升级用 `v2_tx_nrf52840_universal.uf2`，不改变配置页。初次写入预设可选 `configured/20cm_nrf_configured.uf2` 或 `configured/promicro_configured.uf2`。自定义板在“设备”页生成完整离线 UF2。所有完整 UF2 均会覆盖原来的两页板卡配置，请先导出 JSON。两种升级方式均不写入配对页。
4. 页面已内置同批固件，无需选择 BIN。可选替换仅接受带 Universal TX v1 标识和匹配长度的 BIN。标识用于防止选错型号，请另用 SHA256SUMS 验证文件来源和完整性。

## WebHID 连接

用桌面 Chrome 或 Edge 打开本地文件并允许浏览器访问 HID 设备。若浏览器策略禁止 WebHID，可继续离线编辑和导出 UF2。插入 USB 后点“连接设备”，在浏览器对话框中选择 Universal Hitbox TX。

连接后会自动读取设备中已有的布局，建议先导出本地修改。USB 供电时进入配置模式，暂停无线发送。拔线并用电池供电后重启进入无线模式。使用 P0.09/P0.10 的配置可能会在无线启动时修改 UICR 的 NFC 引脚保护并复位，清除板卡配置不会恢复此位。

“捕获 GPIO”会在实时监控下记录原始 GPIO 电平变化。点击一个键后，按下其实体开关，确认界面显示的 GPIO 与 PCB 连线一致，再保存配置。监控期间空闲且允许探测的引脚使用临时弱上拉。无法自动识别的引脚请按原理图手动录入。

无线网络编辑会写入独立配对 Flash 页。更改 ID 或信道后应同步确认 TX 与 PCB4_1 RX 端配置一致。清除板卡配置不会清除无线配对页。

## 预设和安全说明

- `20cm_nrf.json` 对应 19 键和 200 × 100 mm 板框，默认 Neutral SOCD。
- `promicro_17key.json` 对应 17 键参考布局。
- `P0.18` 以及设备 UICR 中被选为 RESET 的 GPIO 不允许分配给功能。
- `P0.00/P0.01` 在使用外部 LF 晶振时不能分配给 GPIO。
- P0.13 被配置为 EXTVCC_EN 时，Universal TX 不会将其拉低。
- 未配置时固件隔离可用 GPIO、停止 RF 发送，仅在检测到 VBUS 时开放 USB 配置接口。
- 配置与预设的实物映射仍须按真实 PCB 核验。无硬件连接时，无法验证无线延迟、功耗、按键功能、热插拔或配对表现。
