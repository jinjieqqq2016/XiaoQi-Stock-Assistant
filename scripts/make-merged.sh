#!/bin/sh
# 生成单文件合并镜像 build/DotWatch-175C-full-merged.bin（offset 0x0 起）
set -e
cd "$(dirname "$0")/.."
. scripts/env.sh
cd build
python -m esptool --chip esp32s3 merge-bin \
  -o DotWatch-175C-full-merged.bin \
  --flash-mode dio --flash-freq 80m --flash-size 32MB \
  0x0 bootloader/bootloader.bin \
  0x8000 partition_table/partition-table.bin \
  0x10000 stock_companion_175c.bin \
  0x810000 srmodels/srmodels.bin \
  0xb10000 ota_data_initial.bin
ls -lh DotWatch-175C-full-merged.bin
