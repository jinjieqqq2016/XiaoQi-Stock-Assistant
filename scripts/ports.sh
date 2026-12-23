#!/bin/sh
# 列出当前 Mac 上可用的串口（插板前后各跑一次，多出来的那个就是开发板）
ls /dev/cu.* 2>/dev/null || echo "没有任何串口设备"
