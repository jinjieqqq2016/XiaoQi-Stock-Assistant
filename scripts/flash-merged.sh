#!/bin/sh
# 用单文件合并镜像烧录（11MB，一次写完整个 Flash，适合恢复/快速刷机）
# 用法： scripts/flash-merged.sh [串口]
set -e
cd "$(dirname "$0")/.."
. scripts/env.sh

PORT="$1"
if [ -z "$PORT" ]; then
  PORT=$(ls /dev/cu.usbmodem* /dev/cu.wchusbserial* /dev/cu.SLAB_USBtoUART* 2>/dev/null | head -1 || true)
fi
[ -n "$PORT" ] || { echo "没找到串口，请插板或用 scripts/ports.sh 查看。" >&2; exit 1; }
[ -f build/DotWatch-175C-full-merged.bin ] || { echo "缺少合并镜像，先跑 scripts/make-merged.sh" >&2; exit 1; }

echo "使用串口：$PORT"
python -m esptool --chip esp32s3 -p "$PORT" -b 921600 \
  write-flash --flash-mode dio --flash-freq 80m --flash-size keep \
  0x0 build/DotWatch-175C-full-merged.bin
