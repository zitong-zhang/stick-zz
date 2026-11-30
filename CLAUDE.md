# stick-zz

把 M5Stack StickS3 做成 zz 管家的桌面小终端。K2 切换小程序：zz 对讲、电子木鱼、沙子。

## 先读

- 设计：`docs/plans/2026-11-30-stick-zz-design.md`
- 实施计划：`docs/plans/2026-11-30-stick-zz.md`。开头的「开工前必读」是已经核实过的环境事实；消息协议、蓝牙 UUID、编译烧录用的 FQBN 也都在里面。

## 约定

- 固件：`firmware/zz_stick/`，Arduino，M5Unified + NimBLE-Arduino。
- 纯逻辑放 `firmware/zz_stick/src/core/`，与硬件无关，用 `firmware/test/run_host_tests.sh` 在 Mac 上测。
- 编译和烧录：`firmware/tools/build.sh [upload]`。
- Mac 端蓝牙桥：`mac/zz-stick-bridge/`，Swift。自测：`.build/release/zz-stick-bridge --selftest`。
- 字库和木鱼声由 `firmware/tools/` 下的脚本生成，不手改 `src/assets/`。
- 工具装在 `tools/`，不入库。

## 配合

设备屏幕、声音、按键、系统授权弹窗这些步骤自己验证不了，要请用户帮忙，等确认后再往下走。
