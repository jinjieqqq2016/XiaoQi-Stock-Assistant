# XiaoQi Stock Assistant

[中文](README.md) · [Install via USB](https://rhino918.github.io/XiaoQi-Stock-Assistant/) · [Download v1.0.0 preview](https://github.com/rhino918/XiaoQi-Stock-Assistant/releases/tag/v1.0.0) · [Hardware and setup](INSTALL.md)

A desk display for the **Waveshare ESP32-S3-Touch-AMOLED-1.75C** with a 466 × 466 round touchscreen and 32 MB flash. The firmware UI is in Chinese. The installer and guide are bilingual.

| Watchlist | Minute chart | Desk clock |
| :---: | :---: | :---: |
| ![Watchlist](docs/watchlist.jpg) | ![Chart](docs/chart.jpg) | ![Clock](docs/clock.jpg) |

Track up to 20 mainland Chinese and US stocks. Swipe between pages, tap a symbol to see its chart or select three stocks to compare. Scroll through related headlines and tap a story for its summary. Press POWER to display the time. The screen sleeps after 60 seconds in clock mode.

<img src="docs/headlines.jpg" width="48%" alt="Headlines"> <img src="docs/news.jpg" width="48%" alt="News close-up">

## Install

Use a USB data cable and open the installer in desktop Chrome or Edge. Click **English**, then **Connect device**. Select the new port and confirm installation. Flashing replaces the installed firmware. Erasing clears settings and pairing. The preview build awaits independent hardware testing. See the [guide](INSTALL.md) for Wi-Fi, gestures and offline installation.

## Data and services

The device queries Tencent, Eastmoney and Sina directly. Quotes can be delayed or unavailable. Data rights are governed by the providers. US quotes use Tencent and minute charts use Eastmoney. Remote voice recognition is off by default. Enabling it requires a custom build, a compatible HTTPS endpoint and pairing. Cloud management and signed OTA require your own services. The photos show example screens and historical values.

## Build from source

Activate ESP-IDF 6.0.2. Fonts and tones are included. Generate your own signing key once, keep it private, then replace COMx with your port.

```sh
python -m espsecure generate-signing-key --version 2 .ota-signing.pem
idf.py set-target esp32s3
idf.py build
idf.py -p COMx flash monitor
```

Original firmware code is licensed under [Apache-2.0](LICENSE). See [third-party notices](THIRD_PARTY_NOTICES.md) and the [font license](FONT-LICENSE.txt).
