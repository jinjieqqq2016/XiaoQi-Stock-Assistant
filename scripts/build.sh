#!/bin/sh
# 编译固件（增量编译，改了 main/ 下的代码直接重跑即可）
set -e
cd "$(dirname "$0")/.."
. scripts/env.sh
idf.py build
echo
echo "产物："
ls -lh build/stock_companion_175c.bin build/srmodels/srmodels.bin
