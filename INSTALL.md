# 圆盯 DotWatch · 安装与使用 / Installation

[开发与烧录 / Build & flash](DEV-SETUP.md) · [源码梳理 / Source tour](CODE-WALKTHROUGH.md) · [上游官方网页安装器 / Upstream web installer](https://rhino918.github.io/XiaoQi-Stock-Assistant/)

> 本仓库（圆盯 DotWatch v1.1.1）的固件请按 [DEV-SETUP.md](DEV-SETUP.md) 用 `scripts/flash.sh` 烧录；下方「网页安装」一节针对上游官方安装器，刷入的是官方签名 v1.0.0，与本仓库自编译固件的 OTA 签名不通用。

## 选购和装机

1. 核对 [微雪产品页](https://www.waveshare.net/shop/ESP32-S3-Touch-AMOLED-1.75C.htm) 的完整型号 **ESP32-S3-Touch-AMOLED-1.75C**，466 × 466 圆屏、32 MB Flash。相似外观的其他型号可能使用不同的屏幕驱动和分区。照片中的外壳和挂绳按实际套装选购。
2. 初次使用推荐选装好外壳的成品。开发板已集成触控和显示，桌面使用只需 USB-C 数据线供电。裸板先用 USB 验证触摸、联网和显示，再断电装入匹配外壳，对准侧键、接口与开孔，避免夹住排线。选配电池前按[官方资料](https://docs.waveshare.net/ESP32-S3-Touch-AMOLED-1.75C/)核对接口、极性和规格。
3. 只连接目标板，关闭占用串口的工具。安装会覆盖固件、分区表和 OTA 启动记录。已有配对或定制服务的设备请先确认能恢复原版，记录自选股。公开版默认关闭远程语音，云端管理与 OTA 需自行配置。

## 网页安装

1. 在电脑 Chrome 或 Edge 打开网页安装链接，点击「连接设备」，选择插入后新增的串口，再点「连接」。
2. 选择 **Install XiaoQi 1.75C**（上游安装器按钮名）并确认。**Erase device** 会清除 Wi-Fi、自选股和配对信息，仅在确认需要清空时勾选。等待写入结束再拔线。若未自动启动，重新连接 USB。
3. 串口列表为空时，换支持数据传输的线，直接连接电脑 USB 口。仍无法连接时按住 BOOT 键接入 USB，松开后重新选端口。浏览器无法加载组件时可使用下方离线包。

## 第一次看盘

- 从屏幕顶部下滑 → Wi-Fi 设置 → 选择 2.4 GHz 网络 → 输入密码。也可使用手机热点的兼容模式。
- 点「查股票」，输入六位 A 股代码或美股字母代码。进入「自选管理」添加、置顶或移除股票，左右滑动翻页。
- 点股票看图或新闻，新闻可上下滚动。进入「三股K线」选择三只自选股。单股和三股图均可右滑返回。
- 短按 POWER 看时钟，再按一次或等 60 秒熄屏，触摸唤醒。设置中可调亮度、音量和开盘提示音。

## English quick start

1. Choose the [Waveshare ESP32-S3-Touch-AMOLED-1.75C](https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-1.75C/) with 32 MB flash. Use a USB-C data cable. The display and touch controller are integrated. Test on USB before fitting a case, then disconnect power and align the buttons and connector without pinching cables. Check the vendor's battery and polarity specifications before adding a battery.
2. Connect only the target board. Flashing replaces firmware, the partition table and OTA boot selection. Save your watchlist and check your recovery options first. **Erase device** also clears Wi-Fi and pairing data. Remote recognition is disabled. Cloud management and OTA require compatible services.
3. Open the web installer in desktop Chrome or Edge. Connect to the newly added port, choose **Install XiaoQi 1.75C** and confirm. Keep USB connected until completion. If needed, reconnect while holding BOOT, release it and select the port again.
4. The device UI is in Chinese. Swipe down from the top, choose **Wi-Fi 设置** and join a 2.4 GHz network. Tap **查股票** for search, **自选管理** for your watchlist or **三股K线** for three charts. Swipe right to leave charts. POWER shows the clock, which sleeps after one minute. Touch to wake.

## 本地烧录 / Local flashing

解压上游固件包 `XiaoQi-175C-v1.0.0.zip`（或本仓库 `dist/DotWatch-175C-1.1.1/`），核对 `SHA256SUMS.txt`。安装 esptool 5 后在解压目录执行，替换串口名。五个文件必须使用对应地址。

Extract the firmware ZIP, check SHA-256 hashes and run this from the extracted folder with esptool 5. Replace COMx with your serial port.

```sh
python -m esptool --chip esp32s3 -p COMx -b 460800 write-flash --flash-mode dio --flash-freq 80m --flash-size keep 0x0 bootloader.bin 0x8000 partition-table.bin 0x10000 stock_companion_175c.bin 0x810000 srmodels.bin 0xb10000 ota_data_initial.bin
```
