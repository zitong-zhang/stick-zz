#!/bin/zsh
# 用法: build.sh [upload] [其余参数原样传给 arduino-cli compile]   编译；带 upload 时编译完再烧录
set -e
ROOT=${0:A:h:h}
CLI=$ROOT/../tools/arduino-cli/arduino-cli
FQBN="esp32:esp32:esp32s3:FlashMode=qio,FlashSize=8M,PartitionScheme=default_8MB,PSRAM=opi,CDCOnBoot=cdc,USBMode=hwcdc"
PORT=$(command ls /dev/cu.usbmodem* 2>/dev/null | head -1)
UPLOAD=0
if [[ ${1:-} == upload ]]; then UPLOAD=1; shift; fi   # upload 是给本脚本的，不能传给 compile
$CLI compile --fqbn "$FQBN" --warnings none --output-dir "$ROOT/build" "$ROOT/zz_stick" "$@"
if (( UPLOAD )); then
  [[ -n $PORT ]] || { echo "没找到设备，请插上 USB 线" >&2; exit 1; }
  $CLI upload --fqbn "$FQBN" -p "$PORT" "$ROOT/zz_stick"
fi
