# v3 离线配置器集成说明

本目录是正式离线配置器（默认入口）的源码与转换产物。分支基线为 `beb5211`，工作分支 `work/ui-v3`。

## 文件与生成方式

- `tables.mjs`：与 v1 兼容层共享的输入模式、固定输出表、默认逻辑动作表和仅预览模式表。
- `compat.mjs`：`hitbox-profile/v1` 与 v3 编辑布局的双向兼容层，以及 v1 固定输出表到逻辑 action 的转换、阻塞原因和 schema/保留引脚校验。
- `transport.mjs`：未修改 `web/webhid.mjs` 的 `V3Device` 串行适配层，包含真实读写、监控启停与遥测接入点。
- `overrides.js`、`prototype_convert.mjs`：从只读原型 `.review-input/Hitbox-PLAN.html` 脚本化提取样式、页面和交互，并套用产品化补丁，生成 `ui.mjs`、`v3.css`、`index.html`。生成物已提交，打包和 CI 不依赖 `.review-input`。重新生成时在仓库根目录执行 `node web/v3/prototype_convert.mjs`。
- `ui.mjs`、`v3.css`、`index.html`：由上述脚本生成，直接复用原型的界面、布局编辑、按键映射、模拟测试和硬件设置交互。

## 打包与兼容入口

`tools/package_web.mjs` 输出两个单文件离线页（均无外部样式/脚本、带同一 CSP）：

1. `hitbox-configurator-offline.html`：默认 v3 配置器，内联产物并内嵌旧版兼容工具。
2. `hitbox-advanced-configurator-offline.html`：原版高级配置器（硬件引脚、射频、擦除/UF2 等工具）的独立兼容副本。

v3 菜单的“打开高级配置器（兼容）”通过内嵌的旧版 HTML 创建 blob 新窗口；若内嵌数据缺失则回退打开同目录的独立兼容文件。旧版配置器的本地存储键与 v3 分离。两个页面共用 `web/webhid.mjs`：除有线 `CAFE:5285/5286` 与旧版 `CAFE:5284` 外，还识别无线 XInput 接收器 `CAFE:5287`（接口 0 XUSB，接口 1 为用法页 `0xFF00` usage 1 的 64 字节无 report id WebHID）。

## 无线 XInput 接收器（测试版）

- `CAFE:5287` 接收器输出固定为 XInput，网页不能更改；`usb_mode` 设置只影响键盘直连 USB（TX 直连）时的协议。TX 直连可选 `CAFE:5286` XInput 或 `CAFE:5285` Generic HID，写入后重新插拔生效；两者与无线接收器在界面提示中明确区分。
- 接收器仅透明转发有线协议的 `0x01` 信息、`0x02` 读配置、`0x03` 写配置、`0x04` 按键监控、`0x08` 遥测；`0x05` 重启、`0x06` 擦除、`0x07` 读取/修改无线配对在 `HitboxHID` 本地即被拒绝且不会发送，设备管理页对应按钮同步禁用。
- 键盘无需接 USB：在 NORMAL 模式下同时按住物理 左+右+上（第 2、3、0 位）3 秒激活配置（游戏暂停），60 秒无新命令或键盘接 USB 重启后退出，退出后新配置生效。写入沿用整页写入 + 逐字节回读 + CRC/代数核对，回读通过后才标记为已生效。
- 无线命令的网页信令超时为 5000 ms（严格大于 3 秒；有线仍为 3000 ms）。超时错误提示会复述激活组合与 60 秒退出规则，并持久显示在状态提示条。
- 连接无线接收器时不启动 5 秒遥测轮询，避免后台命令悄悄延长 60 秒配置会话；遥测在连接、写入后读取，也可在「连接与电源设置」点击「刷新遥测」手动读取。需要长时间监控时使用真机监测，停止后不再发送命令。
- 该功能为近距离实验功能，无加密。

## 真实设备与 v1 语义

- 顶部连接按钮使用真实 WebHID。连接后只读刷新设备信息；设备已配置时自动读取并回读解码，作为“生效/已确认”快照，不改写编辑稿；未配置时清空生效快照。
- 本地编辑稿、本地保存版本和上次设备确认/当前设备生效版本在底栏与核对对话框中分开显示。
- v1 设备仅保存物理键到固定逻辑 action 的映射。有线 CAFE:5285 的 Generic HID 固定表与固件 `wired_usb.c` 对齐：方向键是 USB 方向帽，A1–A14 为 Button 1–14，F1–F5 为 Button 15–19；CAFE:5285 实机连接时醒目显示实际有线协议为 Generic HID。`hid` 编辑表按这张有线表处理。PCB4_1 的默认 8K HID 接收器（AT32 仓 `receiver/device.c`，7d0ea8e）是另一套 23 按钮固定编号：方向上/下/左/右为 Button 1–4，A1–A14 为 Button 5–18，F1–F5 为 Button 19–23，不按有线方向帽表输出。XInput 仅作映射参考；固定输出表内可表示的改键会转换为对应逻辑 action，界面明确说明不会更改接收器 USB 输出模式或切换有线协议。旧版 CAFE:5284 仅显示 WebHID 配置接口，不宣称具备标准 HID 控制器模式。其它模式绑定由逻辑 action 推导并标明预览。
- 旧 v3 本地存储的 `hid` 绑定按 `hidMappingVersion` 一次性迁移（旧 `hid` 表即方向 Button 1–4、A1–A14/F1–F5 Button 5–23，与接收器 23 按钮编号相同；迁移后逻辑 action 不变），保持各布局、草稿和已确认快照的逻辑 action 不变且不会重复迁移。
- 无法表示的内容不会被静默丢弃：PS3/PS4/PS5/Switch/键盘、键鼠混合、摇杆方向、赛事锁、启动输入模式、单键键盘映射、弯豆键、外壳偏移、缺失 GPIO、禁用槽位不足、逻辑动作冲突等都会作为阻塞原因显示，并阻止写入、导出 JSON 与离线 UF2。
- 天刃星 Pro 缺接线（无 GPIO 且含弯豆键）按机械参考布局仅预览，禁止写入或导出固件。
- 写入使用固件 WebHID 的整页写入、逐字节回读与 CRC/代数核对；回读后会再次解码并执行 schema 与 `PSELRESET`/保留引脚/冲突校验。只有校验通过才更新“已生效”，失败回滚本地并尝试回读真实配置。配对、射频与保留引脚（含 `P0.13` 电源使能、`P0.18` 复位、`PSELRESET` 报告位与 LF 晶振占用）由现有校验保护。
- 离线 UF2 复用内置 Universal TX BIN，生成应用区 + 配置 Slot A；离线缺少真实设备的 `PSELRESET` 掩码，写入设备时按设备报告的掩码最终校验。20cm 旧外部晶振配置仍保留确认提示；20cm 板生成完整离线 UF2 前还会提示 nice!nano 0.6.0 引导盘可写范围不含 `0xE9000/0xEA000` 配置页，推荐先刷普通 UF2 再用网页写入配置（仍可确认继续生成）。

## 遥测接入

旧 0x01..0x07 WebHID 接口只提供 `GET_INFO` 的电池百分比。界面不会据此虚构电压、曲线、有效性或样本年龄，只显示百分比并在缺少 mV 时显示 `—` 和说明文字。

现已接入 Universal TX 命令 `0x08`（见 `docs/WEBHID_TELEMETRY.md`）。`V3Device.readTelemetry()` 直接调用 `HitboxHID.telemetry()`；旧固件返回“未知命令”时 `telemetry()` 返回 `null`，适配层回退为 `version: 0, source: 'legacy_percent'`，mV、有效性和样本年龄保持 `null`。

`normalizeTelemetry` 将 v1 遥测归一为：

- 来源：`external_ain` → `battery`；`internal_vddh` 且 `usbPresent` → `vddh_rail`（否则 `battery`）；`none` 保持 `none`，同时保留 `rawSource`；
- 电压：`millivolts`（实际换算 mV）与 `rawMillivolts`（SAADC 引脚 mV），无效样本为 `null`；
- 状态：`valid`、`fresh`、`cell`、`estimateValid`、`percent`（仅有效估算时为数字，否则 `null`）、`sampleAgeSec`/`sampleAgeMs`、`sampleSeq`、`usbPresent`、`capabilities`；
- v1 遥测的 `percent` 不回退到旧 `GET_INFO` 百分比，避免 USB 供电轨或过期样本被当成电芯电量。

界面仅对有效、未过期、`cell` 为真且 `estimateValid` 为真的样本绘制曲线与显示百分比；供电轨、过期和无效样本均不估算。连接期间每 5 秒只读刷新一次遥测（无线 `CAFE:5287` 不自动轮询，改为连接时、写入后和手动「刷新遥测」读取，以免后台命令延长 60 秒配置会话）。

仍可选用 `registerTelemetryProvider(async ({ device, hid, info }) => ({ ... }))` 或注入 `globalThis.__hitboxTelemetryProvider` 覆盖数据源。可提供字段：`version`、`available`、`source`、`rawSource`、`valid`、`fresh`、`cell`、`estimateValid`、`percent`、`rawMillivolts`/`rawMv`、`millivolts`/`mv`/`raw_mv`、`calibratedMillivolts`/`calibrated_mv`、`sampleAgeMs`/`ageMs`、`sampleAgeSec`/`sample_age_sec`、`sampleSeq`/`sample_seq`、`usbPresent`、`powered`/`power`、`capabilities`、`error`。

## 局限

- v1 固件只理解逻辑 action；主机模式、键盘模式、键鼠混合、摇杆方向、赛事锁、启动输入模式及单键键盘映射仅能做本地预览，不能写入或进入离线 UF2。
- 天刃星 Pro 未接线前只能预览；分配真实 GPIO 并核对保留引脚/物理布局前不会放行写入。
- 离线 UF2 无法包含当前设备的 `PSELRESET` 掩码，最终引脚校验以 WebHID 连接设备后写入时为准。
- 旧 WebHID 固件仅返回电池百分比，不显示 mV、样本年龄和估算曲线；需刷入含 `0x08` 遥测的 Universal TX 固件后才有真实遥测。
- 内部 VDDH/5 配置在 USB 配置模式下测得的是供电轨，不提供电芯电压或电量估算；实际电芯采样需使用外部 AIN 分压配置并核对硬件分压比。
- 电量估算仅基于电压曲线，不能替代库仑计；充电、负载和大电流无线发送都会影响读数。
- 兼容高级配置器以独立旧版状态运行，不共享 v3 的布局草稿；两者的 WebHID 操作不会同时进行。
