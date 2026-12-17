# 小七股票助手 ESP32 固件

这是面向微雪 ESP32-S3-Touch-AMOLED-1.75C 圆屏的固件工程。项目提供圆屏看盘界面、股票列表、K 线、Wi-Fi 配置、按键语音采集和本地设备控制。

本仓库只包含 ESP32 固件，不包含小七语音识别服务器、设备管理后台、OTA 发布后台、生产设备数据库或签名私钥。

## 已包含的功能

- 466 × 466 圆屏股票列表，支持最多 20 只自选股
- A 股和美股代码查询、单股和三股 K 线界面
- 圆屏搜索附近 Wi-Fi 并输入密码，也支持手机网页配网和编辑自选股
- 屏幕亮度、音量、电池状态、待机时钟和开盘提示音
- 按实体按键录音。远程识别默认关闭
- OTA 客户端和升级回滚。需要用户自行提供兼容的服务器与签名密钥

## 行情数据

当前数据适配代码直接访问腾讯、东方财富和新浪等第三方网站接口。接口内容、更新频率、可用范围及使用条款由各数据服务方决定。本项目不提供行情数据授权，也不承诺这些接口适合商业展示。公开发布或商用前，请自行核实并取得所需授权。

美股报价通过腾讯获取，分钟图通过东方财富获取，时间按美东时间显示。无需配置 Alpaca 账户。数据可能延迟。

## 远程功能和隐私

固件不会默认向小七生产服务器发送语音、设备状态或股票查看记录。

开启兼容的语音识别服务后，设备会在用户按下语音键时，把录音发送到 `menuconfig` 中配置的 HTTPS 地址。语音识别默认关闭。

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

把 `COMx` 换成实际串口。完整 Flash 擦除后设备会恢复出厂设置。日常修改固件建议使用 OTA。

## 字体和生成资源

中文字体资源由 Noto Sans CJK 生成，采用 SIL Open Font License 1.1，许可文本见 `FONT-LICENSE.txt`。重建中文字库时需自行下载 Noto Sans CJK 简体中文字体文件。时钟数字和开盘提示音由 `tools/make_public_assets.py` 生成，GBK 映射表由 `tools/make_assets.py` 根据 Python 标准库生成。

## 第三方组件

第三方组件的版本和依赖来源见 `main/idf_component.yml` 与 `dependencies.lock`。各自许可证见 `licenses/` 和 `THIRD_PARTY_NOTICES.md`。微雪官方 1.75C 板级资料和 CST9217 触控组件按 Apache License 2.0 标注并在项目中保留来源说明。

## 许可证

本项目自有固件代码按 Apache License 2.0 发布。第三方组件和字体仍按其各自许可证使用。
