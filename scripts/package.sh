#!/bin/sh
# 把构建产物打包成可直接烧录/分发的目录：dist/DotWatch-175C-<version>/
# 含 5 个分区镜像、SHA256SUMS.txt、manifest.json（esp-web-tools 格式）与烧录命令说明
set -e
cd "$(dirname "$0")/.."
. scripts/env.sh

VER=$(sed -n 's/^set(PROJECT_VER "\(.*\)")/\1/p' CMakeLists.txt)
OUT="dist/DotWatch-175C-$VER"
mkdir -p "$OUT"

cp build/bootloader/bootloader.bin          "$OUT/"
cp build/partition_table/partition-table.bin "$OUT/"
cp build/stock_companion_175c.bin            "$OUT/"
cp build/srmodels/srmodels.bin               "$OUT/"
cp build/ota_data_initial.bin                "$OUT/"
[ -f build/DotWatch-175C-full-merged.bin ] && cp build/DotWatch-175C-full-merged.bin "$OUT/"

(cd "$OUT" && shasum -a 256 bootloader.bin partition-table.bin stock_companion_175c.bin srmodels.bin ota_data_initial.bin > SHA256SUMS.txt)

cat > "$OUT/manifest.json" <<JSON
{
  "name": "DotWatch 1.75C (local build)",
  "version": "$VER",
  "new_install_prompt_erase": true,
  "builds": [
    {
      "chipFamily": "ESP32-S3",
      "parts": [
        { "path": "bootloader.bin", "offset": 0 },
        { "path": "partition-table.bin", "offset": 32768 },
        { "path": "stock_companion_175c.bin", "offset": 65536 },
        { "path": "srmodels.bin", "offset": 8454144 },
        { "path": "ota_data_initial.bin", "offset": 11599872 }
      ]
    }
  ]
}
JSON

cat > "$OUT/FLASH.txt" <<TXT
# 分地址烧录（esptool 5）
python -m esptool --chip esp32s3 -p /dev/cu.usbmodemXXXX -b 460800 \\
  write-flash --flash-mode dio --flash-freq 80m --flash-size keep \\
  0x0 bootloader.bin \\
  0x8000 partition-table.bin \\
  0x10000 stock_companion_175c.bin \\
  0x810000 srmodels.bin \\
  0xb10000 ota_data_initial.bin

# 单文件烧录
python -m esptool --chip esp32s3 -p /dev/cu.usbmodemXXXX -b 921600 \\
  write-flash --flash-mode dio --flash-freq 80m --flash-size keep \\
  0x0 DotWatch-175C-full-merged.bin
TXT

echo "已生成目录 $OUT"
ls -lh "$OUT"
