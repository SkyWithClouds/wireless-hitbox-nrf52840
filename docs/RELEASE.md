# 固件资源检查与发布

每次 CI 使用 arm-none-eabi-size 列出各 ELF 的 text、data 和 bss；Flash 计 text+data，静态 RAM 计 data+bss。GCC -fstack-usage 的帧大小结合最终 ELF 的直接调用边计算最长静态链，预留 384 字节异常栈空间后检查预算。日志列出间接调用、无帧数据的库函数和递归分量；中断嵌套、函数指针和递归重入的运行时峰值需另外测量。

main 和 PR 生成与发布相同的 release-assets，并校验每个固件包及总 SHA256SUMS。推送 v* tag 时，仅在同一提交的全部门禁通过后建立草稿，上传各应用的 UF2/HEX/BIN/ELF 与清单，资产齐全后公开 GitHub Release。已有正式版本重跑会逐字节核对，发布资产随 Release 保存。
