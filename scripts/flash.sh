#!/bin/sh
# 烧录全部 5 个分区镜像（bootloader / 分区表 / 应用 / 语音模型 / otadata）
# 用法：
#   scripts/flash.sh             自动找串口后烧录
#   scripts/flash.sh /dev/cu.usbmodem11401   指定串口
#   scripts/flash.sh -m          烧录后直接进串口监视器（Ctrl+] 退出）
set -e
cd "$(dirname "$0")/.."
. scripts/env.sh

MONITOR=0
PORT=""
for arg in "$@"; do
  case "$arg" in
    -m|--monitor) MONITOR=1 ;;
    *) PORT="$arg" ;;
  esac
done

if [ -z "$PORT" ]; then
  PORT=$(ls /dev/cu.usbmodem* /dev/cu.wchusbserial* /dev/cu.SLAB_USBtoUART* 2>/dev/null | head -1 || true)
fi
if [ -z "$PORT" ]; then
  echo "没找到串口。请插上开发板后重试，或用 scripts/ports.sh 查看可用串口。" >&2
  exit 1
fi
echo "使用串口：$PORT"

idf.py -p "$PORT" flash

if [ "$MONITOR" = "1" ]; then
  idf.py -p "$PORT" monitor
fi
