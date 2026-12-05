# stick-zz

把 M5Stack StickS3 做成 zz 管家的桌面小终端。K2 切换小程序：zz 对讲、电子木鱼、沙子。怎么用、怎么装、常见问题在 `README.md`。

## 先读

- `README.md`：用法、装法、常见问题。
- 设计和实施计划在 `docs/plans/`。`2026-11-30-stick-zz.md` 开头的「开工前必读」是核实过的环境事实，消息协议、蓝牙 UUID 也在里面；每个任务后面记着和计划不一样的地方，「工作方式」一节是踩过的坑，动固件之前读一遍。沙子后来又改过两次，各有设计和计划：`2026-12-03-sand-fall-speed`（掉落加快）、`2026-12-03-sand-sound`（沙沙声）。

## 目录

```
firmware/zz_stick/zz_stick.ino        Arduino 工程：小程序注册表、按键、收 Mac 发来的消息
firmware/zz_stick/src/apps/           各小程序（zz_talk、muyu、sand）和它们碰硬件的部分
firmware/zz_stick/src/core/           纯逻辑，与硬件无关，可在 Mac 上测试
firmware/zz_stick/src/assets/         字库、木鱼声、沙沙声（由脚本生成，不手改）
firmware/zz_stick/src/                ui（画字）、ble_link（蓝牙）
firmware/tools/                       串口监控、素材生成、编译烧录、预取下载的脚本
firmware/test/                        在 Mac 上跑的纯逻辑测试、沙子的变异测试
mac/zz-stick-bridge/                  Mac 端蓝牙桥（Swift Package）
docs/plans/                           设计和实施计划
third_party/                         随代码一起分发的第三方许可证（缝合像素字体）
tools/                                arduino-cli 等工具（不入库）
```

## 约定

- 固件：`firmware/zz_stick/`，Arduino 工程。库：M5Unified 0.3.1（含 M5GFX）、NimBLE-Arduino 2.6.0、ArduinoJson 7。
- 纯逻辑放 `firmware/zz_stick/src/core/`，与硬件无关；碰硬件的在 `src/apps/` 里。
- 主机测试：`firmware/test/run_host_tests.sh`，几秒。改了 `core/sand.h` 或 `core/sand_sound.h` 再跑变异测试：`python3 firmware/test/mutate_sand.py [名字里的词]`，整套两三分钟；没抓到的要弄清原因。
- 编译烧录：`firmware/tools/build.sh [upload]`，`upload` 必须是第一个参数。板型（FQBN）写在脚本里。
- 串口：`firmware/tools/monitor.py <秒>`。烧录前先停监听；烧录和开始监听放同一个后台任务里，开机的输出才不漏。
- `src/assets/` 下的字库、木鱼声、沙沙声都由 `firmware/tools/` 下的脚本生成（`make_font.py`、`make_muyu.py`、`make_sand_sound.py`），不手改。
- 扬声器：主音量不超过 190，电池供电再大会重启。沙沙声独占第 7 路，别的声音让它自动挑通道。
- Mac 端桥：`mac/zz-stick-bridge/`。自测 `.build/release/zz-stick-bridge --selftest`；装成常驻服务用 `install.sh`。
- 工具装在 `tools/`，不入库。

## 配合

自己验证不了、要请用户帮忙并且等确认之后再往下走的：

- 看屏幕、听声音、按键（进小程序要按 K2）。
- 系统授权弹窗：重新装的桥要点蓝牙的允许，第一次录音要点麦克风的允许。
- 听感、手感上的参数（音量、音色、快慢）在 Mac 上量不出来。做一个临时的切换（按 K1 换一档，屏幕上写着当前是哪一档），请用户在设备上挑，挑完把切换删掉。

开麦录音之前先问用户。
