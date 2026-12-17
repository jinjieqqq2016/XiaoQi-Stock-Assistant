# 第三方声明

## 微雪 ESP32-S3-Touch-AMOLED-1.75C 板级资料

`main/board.c` 中的 CO5300 初始化序列基于微雪官方 `Waveshare-ESP32-components` 仓库中的 1.75C BSP，保留了官方许可并调整了启动亮度。微雪官方仓库采用 Apache License 2.0。上游源码地址如下。

- https://github.com/waveshareteam/Waveshare-ESP32-components/tree/master/bsp/esp32_s3_touch_amoled_1_75c
- https://github.com/waveshareteam/Waveshare-ESP32-components/blob/master/LICENSE

微雪 CST9217 触摸驱动通过 Espressif Component Registry 引入，组件自带许可证副本位于 `licenses/WAVESHARE-CST9217-LICENSE.txt`。

## Noto Sans CJK

`main/stock_font.bin` 是由 Noto Sans CJK 简体中文字体生成的字形数据。适用的 SIL Open Font License 1.1 位于 `FONT-LICENSE.txt`。该字形数据是生成字体资源，不包含原始 OTF 字体文件。

## Espressif 与 LVGL 组件

固件直接依赖组件的版本锁定在 `dependencies.lock`。项目副本中的许可证文本位于 `licenses/`。

- cJSON 1.7.19~2，MIT
- esp_lcd_co5300 2.2.0，Apache License 2.0
- esp_lvgl_port 2.9.2，Apache License 2.0
- esp_codec_dev 2.0.0-beta5，Espressif Modified MIT License，限用于 Espressif 产品
- esp-sr 2.4.7，Espressif MIT License
- LVGL 9.5.0，MIT
- esp_lcd_touch 1.2.1，Apache License 2.0
- esp-dsp 1.8.0，Apache License 2.0
- dl_fft 0.8.0，MIT
- esp_codec_dev 的其他芯片驱动和构建组件按各自依赖包中的许可证执行

ESP-IDF 自身及其依赖组件遵循各自上游许可。构建系统会根据锁定清单下载依赖包，重新分发时应同时保留相应声明。


## USB 与网页安装

- espressif/usb 1.6.1、usb_host_uac 1.5.1，Apache-2.0，见 `licenses/USB-LICENSE.txt` 和 `licenses/USB-HOST-UAC-LICENSE.txt`。
- 网页通过 jsDelivr 加载 [ESP Web Tools 10.5.2](https://github.com/esphome/esp-web-tools)，由浏览器提供 USB 串口授权。
