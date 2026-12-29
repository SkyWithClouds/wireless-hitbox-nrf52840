# Universal TX 交接记录

工作仓库为 skyzhang005/wireless-hitbox-nrf52840，分支为 feat/universal-webhid-config。上游起点为 7224a1da818d38a9cbd4c1c0dea8adf7769eeb65。继续开发前通过 gh auth status 和 gh api user 核对身份，检查 origin、upstream 和目标分支最新提交。仅向当前账号的功能分支正常推送。所有构建、测试、检查和打包均由 GitHub Actions ubuntu-latest 执行。

## 已实现

- 9311adc 完成独立链接脚本、配置页、掉电故障注入、双模式 TX 及 WebHID 基础。配置 A/B 为 0xE9000 / 0xEA000，独立配对区为 0xEB000 / 0xEC000。写非活动页，最后写 magic。保留原 RX、按键定义、协议和基线链接脚本。
- 44f949a 的运行 [52561063896](https://github.com/skyzhang005/wireless-hitbox-nrf52840/actions/runs/52561063896) 通过，包括双预设 C/JS 二进制比较、浏览器离线导出、四种 TX 构建和 RX 哈希检查。
- 8442692 加入七条命令的 JS 主机与 C 处理器联测、GPIO 稳定采样。主机测试使用模拟外设。
- 按用户最新要求取消 Pages 工作流。交付物为独立 HTML，包含完整 BIN、预设和 Schema，另有只含同一 HTML 的 ZIP。流水线在空目录中断网启动浏览器，生成两个配置版 UF2 并核对每个块。交付包 source-commit.txt 记录准确提交，SHA256SUMS 覆盖所有文件。

## 验证记录

[8deef57 的完整运行](https://github.com/skyzhang005/wireless-hitbox-nrf52840/actions/runs/52563186003) 通过。C 10/10、Node 9/9，含 1025 个模拟中断位置、双预设逐字节比较、0x01 至 0x07 命令、单文件断网 Chromium 导出两种 UF2。RX、基线 TX、Universal TX 的静态直接调用链分别为 316、516、760 字节，预算分别为 2048、2048、4096 字节。此检查不等于实测栈峰值。RX UF2 的固定 SHA-256 检查通过。

随后将圆键 GPIO 移到键内，增加标签重叠、JSON 导入导出、浏览器到 C 的模拟 WebHID 交互检查。USB 模式使用内部 LFRC，避免错误的外部低频晶振配置阻断修复。交付包中的本记录会由流水线附加本次提交、运行链接、测试结果和静态栈报告。最终状态以对应 Actions 页面为准。

## 兼容性决定及未验证项

- 固定 Neutral SOCD。USB 配置时暂停 RF，拔线复位。NFC 引脚切换推迟至无线启动以便完成写入回读。HID 写块使用 1 字节子命令、2 字节偏移、1 字节长度，故每帧最多 54 字节数据。开发 VID/PID 为 0xCAFE/0x5284，产品发布前需核实授权。
- 无真实硬件结果。按 UNIVERSAL_HARDWARE_ACCEPTANCE.md 在 SuperMini、20cm PCB 与 PCB4_1 上检查供电、弱上拉、NFC、USB 枚举与热插拔、实际 Flash 掉电、UF2 引导、配对、19 键、功耗及延迟。不要据模拟结果推断实机性能。
- 从 Fork 功能分支最近一次成功运行下载 universal-hitbox-delivery。用 gh run view -R skyzhang005/wireless-hitbox-nrf52840 核实当前提交对应的运行状态，失败时附加 --log-failed。实际交付清单和中文说明在交付目录根部。
