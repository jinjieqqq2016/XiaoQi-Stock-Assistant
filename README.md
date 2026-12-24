# 圆盯 DotWatch · 圆屏看盘固件

> **圆盯 DotWatch v1.1.1**：基于上游 [rhino918/XiaoQi-Stock-Assistant](https://github.com/rhino918/XiaoQi-Stock-Assistant) v1.0.0 的本地增强版，增加开机自检日志、美股分钟 K 分时兜底、涨跌提醒，并补充本地构建/烧录脚本、宣传物料与文档（[源码梳理](CODE-WALKTHROUGH.md) · [开发与烧录](DEV-SETUP.md) · [宣传册](promo/宣传册.md)）。

[选购、组装与使用](INSTALL.md) · [开发与烧录](DEV-SETUP.md) · [源码梳理](CODE-WALKTHROUGH.md) · [宣传册](promo/宣传册.md) · [English](README.en.md)

把微雪 **ESP32-S3-Touch-AMOLED-1.75C** 变成一台桌面看盘小圆屏。左右滑动浏览自选股，点开一只看分钟走势，也可以把三只股票放在同一屏。短按电源键，切换成时钟。

| 自选行情 | 分钟 K 线 | 待机时钟 |
| :---: | :---: | :---: |
| ![自选股列表](docs/watchlist.jpg) | ![个股分钟走势](docs/chart.jpg) | ![桌面时钟](docs/clock.jpg) |

### 从个股到新闻

打开个股，点「新闻」，上下滑动浏览标题和来源，点开查看摘要。以下为实机照片，行情和新闻为拍摄时的内容。

<img src="docs/headlines.jpg" alt="新闻列表" width="48%"> <img src="docs/news.jpg" alt="新闻近照" width="48%">

## 快速开始

1. 准备上述型号的 32 MB Flash 开发板和 USB-C 数据线，选购与组装见 [INSTALL.md](INSTALL.md)。
2. 安装 ESP-IDF 6.0.2 后按 [DEV-SETUP.md](DEV-SETUP.md) 执行 `./scripts/build.sh` 与 `./scripts/flash.sh`；也可以直接烧录 `dist/DotWatch-175C-1.1.1/` 里的 5 段镜像，或用 0x0 起的单文件合并镜像一次写完。
3. 圆屏顶部下滑，点「Wi-Fi 设置」连接 2.4 GHz 网络，进入「自选管理」添加股票。

> 上游官方网页安装器（`rhino918.github.io`）刷的是官方密钥签名的 v1.0.0；本仓库自编译固件使用自己的 OTA 签名，两者不通用，不要混用。

固件与网页管理工具均为开源提供。远程语音默认关闭，设备管理和 OTA 需要自行配置兼容服务。实机照片用于界面展示。

## 已包含的功能

- 466 × 466 圆屏股票列表，支持最多 20 只自选股
- A 股和美股代码查询、单股和三股 K 线界面
- 圆屏搜索附近 Wi-Fi 并输入密码，也支持手机网页配网和编辑自选股
- 屏幕亮度、音量、电池状态、待机时钟和开盘提示音
- 按实体按键录音。远程识别默认关闭
- OTA 客户端和升级回滚。需要用户自行提供兼容的服务器与签名密钥
- 到价提醒（本地增强）：在个股页设涨破 / 跌破价，命中响两声提示音并在屏幕顶部提示，只提醒一次
- 串口开机自检日志：打印固件版本、heap / PSRAM、自选清单与三股同屏选择

## 行情数据

当前数据适配代码直接访问腾讯、东方财富和新浪等第三方网站接口。接口内容、更新频率、可用范围及使用条款由各数据服务方决定。本项目不提供行情数据授权，也不承诺这些接口适合商业展示。公开发布或商用前，请自行核实并取得所需授权。

美股报价通过腾讯获取，分钟图通过东方财富获取，时间按美东时间显示。无需配置 Alpaca 账户。数据可能延迟。

## 远程功能和隐私

固件不会默认向任何远程服务器发送语音、设备状态或股票查看记录。

自行编译启用远程语音并完成配对后，设备会在用户按下语音键时，把录音发送到 `menuconfig` 中配置的 HTTPS 地址。语音识别默认关闭。

设备管理及 OTA 云端功能需要自行部署或配置兼容服务。仓库不含任何生产设备编号、管理令牌、数据库或签名私钥。

## 构建和烧录

构建环境为 ESP-IDF 6.0.2，目标为 ESP32-S3。首次构建时组件管理器会下载 `dependencies.lock` 固定的第三方组件。

1. 安装并激活 ESP-IDF 6.0.2 环境。
2. 仓库已包含字库和提示音，可直接进入第 3 步。如需重建资源，请将 Noto Sans CJK 简体中文 OTF 文件放到项目根目录，再执行以下命令。

```powershell
python -m pip install Pillow fonttools
python tools/make_public_assets.py
python tools/make_assets.py NotoSansCJKsc-Regular.otf
```

3. 在项目根目录生成本地签名密钥。不要将密钥加入版本控制。

```powershell
python -m espsecure generate-signing-key --version 2 .ota-signing.pem
```

4. 执行构建和烧录。

```powershell
idf.py set-target esp32s3
idf.py build
idf.py -p COMx flash monitor
```

把 `COMx` 换成实际串口。完整 Flash 擦除后设备会恢复出厂设置。自编译版本使用自己的签名密钥。发布包维护者可运行 `python tools/package_release.py` 更新网页镜像并在 `build/` 生成 ZIP，提交前核对版本和签名。

## 字体和生成资源

中文字体资源由 Noto Sans CJK 生成，采用 SIL Open Font License 1.1，许可文本见 `FONT-LICENSE.txt`。重建中文字库时需自行下载 Noto Sans CJK 简体中文字体文件。时钟数字和开盘提示音由 `tools/make_public_assets.py` 生成，GBK 映射表由 `tools/make_assets.py` 根据 Python 标准库生成。

## 第三方组件

第三方组件的版本和依赖来源见 `main/idf_component.yml` 与 `dependencies.lock`。各自许可证见 `licenses/` 和 `THIRD_PARTY_NOTICES.md`。微雪官方 1.75C 板级资料和 CST9217 触控组件按 Apache License 2.0 标注并在项目中保留来源说明。

## 许可证

本项目自有固件代码按 Apache License 2.0 发布。第三方组件和字体仍按其各自许可证使用。
