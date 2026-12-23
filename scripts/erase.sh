#!/bin/sh
# 整片擦除 Flash（会把 Wi-Fi、自选股、OTA 回滚信息一起清掉，恢复出厂状态）
# 用法： scripts/erase.sh [串口]
set -e
cd "$(dirname "$0")/.."
. scripts/env.sh

PORT="$1"
if [ -z "$PORT" ]; then
  PORT=$(ls /dev/cu.usbmodem* /dev/cu.wchusbserial* /dev/cu.SLAB_USBtoUART* 2>/dev/null | head -1 || true)
fi
[ -n "$PORT" ] || { echo "没找到串口。" >&2; exit 1; }

echo "将擦除 $PORT 上的整片 Flash，按 Ctrl+C 可在 5 秒内取消。"
sleep 5
python -m esptool --chip esp32s3 -p "$PORT" erase-flash
