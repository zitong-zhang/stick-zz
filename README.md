# stick-zz

把 M5Stack StickS3 做成 zz 管家的桌面小终端。固件里有三个小程序，按侧面的 K2 轮换。

| 小程序 | 做什么 | K1 |
|---|---|---|
| zz 对讲 | 按住对设备说话，Mac 转写成文字发给管家；管家的回复显示在屏幕上，同时在电脑上朗读 | 长按（按住满半秒，右上角出现红色「录音中」）开始录音，松开发送。短按一下：正文往下挪一行，挪到头回到开头 |
| 电子木鱼 | 敲一下响一声，计数加一。左边是木鱼，右边是「今日」和「总计」。计数存在设备里，断电不丢 | 敲 |
| 沙子 | 一屏沙。倾斜就往低处流，颠倒过来整层散着落下，晃一晃就散开，平放不动。动的时候有沙沙声，动得越多越响，停稳就没声 | 没有功能 |

K1 是正面屏幕旁边的条形键（和 USB 口在同一边）。K2 是侧面的小方块键，短按换下一个小程序，顺序是 zz 对讲 → 电子木鱼 → 沙子。

zz 对讲右上角的状态：`就绪`、`录音中`、`转写中`、`思考中`、`管家忙`、`管家不在线`、`未连接`。

## Mac 端要准备什么

设备自己不联网，说话、转写、收回复都靠这台 Mac 上的桥（`mac/zz-stick-bridge/`）通过蓝牙代劳。桥用到的几样东西不在仓库里，原来就在：

- tmux 会话 `zz`，里面跑着管家
- `~/.local/bin/zz-voice`：录音、用 whisper 转写、把文字发进 `zz` 会话
- 管家的 Stop hook：朗读语音轮的回复，并把回复的摘要和正文写到 `/tmp/zz-last-reply.json`，桥从这里读回来发给设备

装桥（第一次）：

```sh
mac/zz-stick-bridge/install.sh            # 构建、安装成常驻服务、启动。登录自启，崩了系统拉起
mac/zz-stick-bridge/install.sh status     # 状态和最近的日志。日志也在 /tmp/zz-stick-bridge.log
mac/zz-stick-bridge/install.sh restart    # 改了桥的代码之后
mac/zz-stick-bridge/install.sh uninstall
```

装完之后系统会弹两次授权，都要点允许：蓝牙（服务一启动就弹），麦克风（第一次长按 K1 说话时弹）。没弹的话去「系统设置 → 隐私与安全性」里找 `zz-stick-bridge`。设备名叫 `zz-stick`，不用配对，桥会自己连。

桥的逻辑有自测，不碰蓝牙、不开麦克风：

```sh
cd mac/zz-stick-bridge && .build/release/zz-stick-bridge --selftest
```

## 编译和烧录

第一次要先装工具链（都不入库，放在仓库的 `tools/` 下）：

```sh
mkdir -p tools/arduino-cli && cd tools/arduino-cli
curl -fL -o ../arduino-cli.tar.gz https://downloads.arduino.cc/arduino-cli/arduino-cli_latest_macOS_ARM64.tar.gz
tar xzf ../arduino-cli.tar.gz && ./arduino-cli version
cd ../..
/opt/anaconda3/bin/python3 -I firmware/tools/prefetch_arduino.py    # 先把支持包下好。arduino-cli 自己下不走代理，从 GitHub 直连只有几十 KB/s
cd tools/arduino-cli
./arduino-cli config add board_manager.additional_urls file://$PWD/../package_esp32_index_mirror.json
./arduino-cli core update-index && ./arduino-cli core install esp32:esp32
./arduino-cli lib install M5Unified "NimBLE-Arduino@2.6.0" ArduinoJson
```

以后编译提示缺哪个工具，也是用 `prefetch_arduino.py` 补。

日常：

```sh
firmware/tools/build.sh            # 只编译
firmware/tools/build.sh upload     # 编译并烧录。设备用 USB 线接着，烧完自己重启
```

烧录前先停掉串口监听，它占着端口。烧录失败、设备停在下载模式时：长按电源键，等绿色灯闪烁后再烧；刷完屏幕不亮，按一下电源键。电源键是设备上另外的那个键（单击开机、双击关机、长按进下载模式），不是 K2。

改纯逻辑（`firmware/zz_stick/src/core/`）不用上板，在 Mac 上测：

```sh
firmware/test/run_host_tests.sh                      # 几秒
python3 firmware/test/mutate_sand.py                 # 沙子的变异测试，两三分钟；带一个筛选词只跑其中几处
```

## 看设备在做什么

```sh
firmware/tools/monitor.py            # 读串口，默认 10 秒；给个秒数就一直读
```

它只能读到开始监听之后设备打出来的东西。烧完想看开机的日志，先开着监听，再按一下电源键重启设备。

## 常见问题

| 现象 | 多半是 | 怎么办 |
|---|---|---|
| 屏幕右上角是「未连接」 | 桥没在跑，或者蓝牙没连上 | `install.sh status` 看日志。桥停在「桥已启动，等设备…」、日志里没有「蓝牙：已打开」：多半在等人点蓝牙的授权窗。重新构建过的桥，系统会当成新程序，要再点一次允许 |
| 屏幕上是「管家不在线」 | tmux 里没有 `zz` 会话 | 把管家开起来 |
| 说了话，屏幕提示「太短了」「没听到声音」「没听清」 | 没按满半秒就开口、没出声，或者 whisper 没听出来 | 按住 K1 数到半秒，看到「录音中」再说话。短句、一两个词 whisper 的小模型容易听错 |
| 屏幕上有的字是个方框 | 字库里没有这个字 | 字库收的是 ASCII 和 GB2312 的全部汉字、符号，生僻字、 emoji 和一些特殊符号没有。要加就改 `firmware/tools/make_font.py` 重新生成，不手改 `src/assets/` |
| 电子木鱼的「今日」过了午夜不清零 | 没连着 Mac，设备不知道日期 | 日期是桥每分钟通过蓝牙告诉设备的；连上之后会改正 |
| 木鱼声、沙沙声不响，或者很小 | 音量 | 木鱼声的音量在 `zz_stick.ino` 的 `kVolume`，沙沙声在 `core/sand_sound.h` 的 `ceiling`。用电池的时候主音量不要超过 190，再大会重启 |
| 烧录报 `device reports readiness to read but returned no data` | 串口被监听占着 | 先停掉 `monitor.py` |
| 烧录报找不到设备 | USB 线没接，或者换了口之后串口号变了 | 脚本找的是 `/dev/cu.usbmodem*`。`ls /dev/cu.usbmodem*` 看一眼，没有就换根线或换个口 |
| 切到沙子，原来堆好的沙没了 | 是这样设计的 | 沙子的数组占内部内存 64KB，退出小程序时就放掉，留给别的程序；再进来重新洒一屏 |

## 真机上测过的

2026-12-01 整机测试，七项都通过：

| 测什么 | 结果 |
|---|---|
| 重启设备，屏幕从「未连接」变「就绪」 | 约 2 秒 |
| 长按 K1 说一句话，松开：听到朗读，屏幕显示摘要和正文，短按 K1 能翻正文 | 通过 |
| 按了一下马上松开：提示「太短了」，不发送 | 通过。第一遍提示一闪而过，修了两处之后复验通过 |
| 不出声按一轮：屏幕有提示，管家收不到东西 | 通过，提示「没听到声音」。第一遍 whisper 编了一句发给管家，`zz-voice` 里加了两道闸：录音里没出声就不转写；转写结果撞上编出来的那几类句式就当作没听清 |
| 录音中按 K2，不切换小程序 | 通过 |
| 在电脑上正常打字对话，不受影响 | 通过 |
| 关掉 Mac 蓝牙再打开，桥自动重连 | 约 1 秒 |

电子木鱼（2026-11-30）和沙子（2026-12-01 到 12-05）是分开试的，用户在真机上看过、听过：木鱼敲 11 下计数 11，重启后仍是 11；沙子的掉落、倾斜、晃动、沙沙声都看过听过。

没在真机上试到的：

- 出了声、whisper 没听出话的「没听清」。只验过「没听到声音」那一种。
- 录音刚起几十毫秒就喊停。出过一次录音进程卡死的事（麦克风开了 13 分钟），之后两层都修了，但只拿冒充的进程验证过。桥的日志里要是有「⚠️ 桥喊停的录音进程 … 已经停掉」，就是碰上了。
- 短句、一两个词 whisper 的小模型会听错（「只回复：收到」听成「指挥副收到」）。没有处理，换模型或者加提示都行，得自己定。

## 更多

- 目录约定和给接手的人看的说明在 `CLAUDE.md`。
- 设计和实做的经过在 `docs/plans/`：`2026-11-30-stick-zz-design.md` 是设计，`2026-11-30-stick-zz.md` 是实施计划（设备、Mac、协议、蓝牙 UUID、烧录参数都在里面，每个任务后面记着和计划不一样的地方）。沙子后来又改过两次，各有一份设计和计划：`2026-12-03-sand-fall-speed`（掉落加快）和 `2026-12-03-sand-sound`（沙沙声）。
- 设备规格：<https://docs.m5stack.com/zh_CN/core/StickS3>

## 许可证和致谢

- 这个仓库里的代码用 [MIT 许可证](LICENSE)。
- 固件里的字库（`firmware/zz_stick/src/assets/font_cn_12.h`）是用[缝合像素字体](https://github.com/TakWolf/fusion-pixel-font)（Fusion Pixel Font，12px 等宽简体中文）生成的点阵。它用的是 SIL Open Font License 1.1，版权声明和许可证原文在 `third_party/fusion-pixel/`。
- 落沙的做法参考了 Adafruit 的 [PixelDust](https://github.com/adafruit/Adafruit_PixelDust)：每粒沙有自己的位置和速度。代码是照着这个思路自己写的，和原版有几处不同，写在 `firmware/zz_stick/src/core/sand.h` 的开头。
- 编译要用的库（M5Unified、M5GFX、NimBLE-Arduino、ArduinoJson）另外安装，不在仓库里。
