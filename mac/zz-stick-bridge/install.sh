#!/bin/zsh
# 把 zz-stick-bridge 装成常驻服务：登录自启，崩了由系统自动拉起，不用靠哪个终端会话在后台跑着。
# 用法: install.sh              构建，安装，启动
#       install.sh restart      重新构建并重启（改了代码之后用）
#       install.sh status       看服务的状态和最近的日志
#       install.sh uninstall    停止服务，删掉安装的文件
#
# 第一次装完，系统会弹两次授权窗，都要点允许：一次是蓝牙（服务一启动就弹），
# 一次是麦克风（第一次长按 StickS3 的 KEY1 说话时弹）。没弹的话去“系统设置 → 隐私与安全性”里找 zz-stick-bridge。
set -e
ROOT=${0:A:h}                              # mac/zz-stick-bridge
BIN_DIR=$ROOT/bin
BIN=$BIN_DIR/zz-stick-bridge
LABEL=com.yiyi.zz-stick-bridge
PLIST=$HOME/Library/LaunchAgents/$LABEL.plist
LOG=/tmp/zz-stick-bridge.log
DOMAIN=gui/$(id -u)                        # 登录进桌面之后才跑：要用蓝牙和麦克风
SERVICE=$DOMAIN/$LABEL
PATTERN='zz-stick-bridge --run$'      # 桥进程的命令行以 --run 结尾；跑着它的那个终端包装进程不以它结尾，不算

loaded() { launchctl print $SERVICE > /dev/null 2>&1; }           # launchd 管着这个服务吗
others_running() {                                                 # 有没有不是由 launchd 启动的桥在跑
    local pids
    pids=$(pgrep -f "$PATTERN" || true)
    [[ -z $pids ]] && return 1
    local pid
    for pid in ${=pids}; do
        launchctl print $SERVICE 2>/dev/null | command grep -q "^\s*pid = $pid$" || return 0
    done
    return 1
}

stop_service() {
    if loaded; then
        launchctl bootout $SERVICE
        echo "已停止服务 $LABEL"
    fi
}

build() {
    echo "构建…"
    # 把 Info.plist 嵌进可执行文件。桥由 launchd 启动，背后没有 App，系统给蓝牙、麦克风授权时要靠它认人
    ( cd $ROOT && swift build -c release \
        -Xlinker -sectcreate -Xlinker __TEXT -Xlinker __info_plist -Xlinker "$ROOT/Info.plist" )
}

write_plist() {
    mkdir -p $HOME/Library/LaunchAgents
    print -r -- "<?xml version=\"1.0\" encoding=\"UTF-8\"?>
<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">
<plist version=\"1.0\">
<dict>
    <key>Label</key>
    <string>$LABEL</string>
    <key>ProgramArguments</key>
    <array>
        <string>$BIN</string>
        <string>--run</string>
    </array>
    <key>RunAtLoad</key>
    <true/>
    <key>KeepAlive</key>
    <true/>
    <key>ThrottleInterval</key>
    <integer>5</integer>
    <key>ProcessType</key>
    <string>Interactive</string>
    <key>EnvironmentVariables</key>
    <dict>
        <key>PATH</key>
        <string>/usr/local/bin:$HOME/.local/bin:/opt/anaconda3/bin:/usr/bin:/bin:/usr/sbin:/sbin</string>
        <key>LANG</key>
        <string>en_US.UTF-8</string>
    </dict>
    <key>StandardOutPath</key>
    <string>$LOG</string>
    <key>StandardErrorPath</key>
    <string>$LOG</string>
</dict>
</plist>" > $PLIST
    plutil -lint $PLIST > /dev/null
}

show_status() {
    if loaded; then
        launchctl print $SERVICE | command grep -E '^\s*(state|pid|last exit code) =' | sed 's/^ */  /'
    else
        echo "服务没有加载：$LABEL"
    fi
    if [[ -f $LOG ]]; then
        echo "最近的日志（$LOG）："
        tail -8 $LOG | cut -c1-110 | sed 's/^/  /'
    fi
}

case "${1:-install}" in
install|restart)
    if others_running; then
        echo "有另一个桥在跑，不是由系统启动的。两个桥会抢设备，先把它停掉再来：" >&2
        pgrep -fl "$PATTERN" | cut -c1-120 >&2
        exit 1
    fi
    build                                          # 先构建。构建失败了，原来那个桥还在跑，设备不至于断线
    stop_service
    mkdir -p $BIN_DIR
    cp $ROOT/.build/release/zz-stick-bridge $BIN
    write_plist
    launchctl bootstrap $DOMAIN $PLIST
    echo "已安装并启动 $LABEL"
    echo "  程序：$BIN"
    echo "  服务配置：$PLIST"
    echo "  日志：$LOG"
    perl -e 'select(undef,undef,undef,1.5)'
    show_status
    ;;
status)
    show_status
    ;;
uninstall)
    stop_service
    rm -f $PLIST
    rm -rf $BIN_DIR
    echo "已卸载：服务配置和程序都删了。日志 $LOG 留着。"
    echo "“系统设置 → 隐私与安全性”里蓝牙、麦克风下面 zz-stick-bridge 的条目要自己删，留着也不碍事。"
    ;;
*)
    print -u2 -r -- "用法: install.sh [install|restart|status|uninstall]"
    exit 2
    ;;
esac
