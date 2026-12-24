#!/bin/sh
# 激活圆盯 DotWatch 固件的构建环境（ESP-IDF v6.0.2 + Python 3.13 + cmake/ninja）
# 用法：  . scripts/env.sh      （必须用 source/. 执行，不要直接运行）

export IDF_PATH="$HOME/esp/esp-idf-v6.0.2"
export PATH="/opt/homebrew/opt/python@3.13/libexec/bin:/opt/homebrew/bin:$PATH"

if [ ! -f "$IDF_PATH/export.sh" ]; then
  echo "找不到 ESP-IDF：$IDF_PATH" >&2
  return 1 2>/dev/null || exit 1
fi

. "$IDF_PATH/export.sh" >/dev/null

echo "ESP-IDF: $(idf.py --version 2>/dev/null)"
echo "Python : $(python --version 2>&1)"
echo "目标板 : ESP32-S3-Touch-AMOLED-1.75C (ESP32-S3 / 32MB Flash / 466x466)"
