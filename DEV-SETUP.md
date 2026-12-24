# 圆盯 DotWatch · 本地开发环境与烧录手册

> 目标板：**微雪 ESP32-S3-Touch-AMOLED-1.75C**（ESP32-S3 / 32 MB Flash / 466×466 圆屏 / CO5300 + CST9217 触摸）
> 项目位置：`~/Projects/XiaoQi-Stock-Assistant`
> 源码来源：<https://github.com/rhino918/XiaoQi-Stock-Assistant>（上游，Apache-2.0）
> 发布仓库：<https://github.com/jinjieqqq2016/XiaoQi-Stock-Assistant>（fork，固件版本 v1.1.1）
> 本机已完成：工具链安装 → 生成签名密钥 → `idf.py build` 全量编译通过 → 产物打包

---

## 1. 环境版本（已装好，可直接用）

| 项目 | 版本 / 路径 |
| --- | --- |
| ESP-IDF | **v6.0.2** → `~/esp/esp-idf-v6.0.2`（已含全部子模块） |
| 芯片目标 | esp32s3（`sdkconfig` 已生成） |
| Python（IDF 虚拟环境） | 3.13.18 → `~/.espressif/python_env/idf6.0_py3.13_env` |
| 系统 Python（Homebrew） | `/opt/homebrew/opt/python@3.13/libexec/bin/python3` |
| 交叉编译器 | xtensa-esp-elf 15.2.0 → `~/.espressif/tools/xtensa-esp-elf/esp-15.2.0_20251204` |
| 构建工具 | cmake 4.5.2、ninja（Homebrew） |

说明：本机原有一个 ESP-IDF v5.5.5（`~/esp/esp-idf`），本项目要求 **6.0.2**，因此单独装了一份，两者互不影响。

### 已锁定的第三方组件（来自 `dependencies.lock`，首次构建自动下载到 `managed_components/`）

`lvgl 9.5.0`、`esp_lvgl_port 2.9.2`、`esp_lcd_co5300 2.2.0`、`esp_lcd_touch_cst9217 1.0.4`、`esp_codec_dev 2.0.0-beta5`、`esp-sr 2.4.7`、`cjson 1.7.19~2`

---

## 2. 一键脚本

所有脚本都在 `scripts/`，已加执行权限，可在任意目录用绝对/相对路径调用。

| 脚本 | 作用 |
| --- | --- |
| `scripts/env.sh` | 激活环境（**必须 `. scripts/env.sh`** 方式 source，会设置 IDF_PATH / PATH） |
| `scripts/build.sh` | 增量编译 |
| `scripts/ports.sh` | 列出 `/dev/cu.*`，插板前后各跑一次，多出来的就是开发板 |
| `scripts/flash.sh [串口]` | 烧录 5 个分区镜像；加 `-m` 烧完直接进串口日志（Ctrl+] 退出） |
| `scripts/flash-merged.sh [串口]` | 用单文件合并镜像 `build/DotWatch-175C-full-merged.bin` 一次写完（恢复用） |
| `scripts/erase.sh [串口]` | 整片擦除（清 Wi-Fi、自选股、OTA 回滚信息） |
| `scripts/make-merged.sh` | 重新生成 11 MB 合并镜像 |
| `scripts/package.sh` | 打包 `dist/DotWatch-175C-<ver>/`（5 个镜像 + SHA256SUMS + manifest.json + FLASH.txt） |

手动操作等价命令：

```sh
cd ~/Projects/XiaoQi-Stock-Assistant
. scripts/env.sh          # 激活 ESP-IDF 6.0.2
idf.py build              # 编译
idf.py -p /dev/cu.usbmodemXXXX flash monitor
```

---

## 3. 明天拿到板子的烧录流程

1. 只插目标板（USB-C **数据线**，直连 Mac 的 USB 口），跑 `scripts/ports.sh` 看新出现的串口。
2. （建议首次）整片擦除，清掉出厂固件和旧 OTA 信息：
   ```sh
   scripts/erase.sh /dev/cu.usbmodemXXXX
   ```
3. 烧录 + 看日志：
   ```sh
   scripts/flash.sh /dev/cu.usbmodemXXXX -m
   ```
   期望看到 5 段写入（`0x0 / 0x8000 / 0x10000 / 0x810000 / 0xb10000`）全部 `Hash of data verified`，随后 `Hard resetting`。
4. 屏幕亮起进入自选股列表 → 顶部下滑 → **Wi-Fi 设置** → 连 **2.4 GHz** 网络（5 GHz 连不上）。
5. 「查股票」输入 6 位 A 股代码或美股字母代码 → 「自选管理」加自选（上限 20 只）。
6. 短按 POWER 键切时钟，触摸唤醒；设置里可调亮度、音量、开盘提示音。

### 串口连不上的排查顺序
1. 换一根**支持数据传输**的 USB-C 线（很多线只有供电）。
2. 按住 **BOOT** 键再插 USB，松开后重新选串口（强制进下载模式）。
3. 关掉占用串口的程序（串口助手、Arduino IDE、另一个 `idf.py monitor`）。
4. 板子若走 USB-Serial-JTAG，串口名形如 `/dev/cu.usbmodem*`；若带 CH343/CP210x 芯片则为 `/dev/cu.wchusbserial*` / `/dev/cu.SLAB_USBtoUART*`。

---

## 4. 关键配置与注意事项

- **OTA 签名密钥**：构建前已生成 `.ota-signing.pem`（RSA-3072，`sdkconfig.defaults` 里 `CONFIG_SECURE_BOOT_SIGNING_KEY` 指向它）。该文件已被 `.gitignore` 忽略。
  - **务必备份**：以后所有 OTA 升级包必须用同一把密钥签名，否则设备拒绝升级。
  - 换机器/删掉后重新生成 = 只能靠 USB 重新烧录。
- **远程语音默认关闭**：`idf.py menuconfig` → `DotWatch Stock Assistant` → `Enable a compatible remote voice recognition service`，填入自建 HTTPS 识别地址后才会上传录音。
- **OTA / 设备管理**需要自建兼容服务，仓库不含生产地址和私钥。
- **行情数据源**（代码硬编码，第三方公开接口，可能延迟或失效）：
  - A 股/美股实时报价：`qt.gtimg.cn`（腾讯）
  - 分钟/日 K：`ifzq.gtimg.cn`、`quotes.sina.cn`（新浪）、`push2his.eastmoney.com`（东财）
  - 新闻：`search-api-web.eastmoney.com`
- **分区布局**（`partitions.csv`）：factory app 8 MB @0x10000，语音模型 spiffs 3 MB @0x810000，otadata @0xb10000，ota_0/ota_1 各 10 MB。
- **Flash 参数**：32 MB、DIO、80 MHz（`CONFIG_ESPTOOLPY_FLASHSIZE_32MB`）。

### 构建产物（本次已验证）
| 文件 | 大小 |
| --- | --- |
| `build/stock_companion_175c.bin` | 6.8 MB（8 MB 分区剩余 16%） |
| `build/srmodels/srmodels.bin` | 2.6 MB |
| `build/bootloader/bootloader.bin` | 21 KB |
| `build/partition_table/partition-table.bin` | 3.0 KB |
| `build/ota_data_initial.bin` | 8.0 KB |
| `build/DotWatch-175C-full-merged.bin` | 11 MB（0x0 起单文件烧录） |

### 关于官方网页安装器
<https://rhino918.github.io/XiaoQi-Stock-Assistant/> 装的是**官方密钥签名**的 v1.0.0 固件；本机自编译固件用的是我们自己的 `.ota-signing.pem`，两者不能混用 OTA，也别用官方页面覆盖自编译版本，统一走上面的 esptool 脚本。

---

## 5. 代码结构（`main/`，共约 4.8k 行 C）
| 文件 | 职责 |
| --- | --- |
| `app.c` / `app.h` | 全局 `App` 状态、互斥锁、设置读写、自选股增删排序 |
| `board.c` | 板级初始化：SPI/CO5300 屏、CST9217 触摸、亮度、POWER 键、时钟休眠 |
| `screen.c` | 全部 LVGL 界面（列表、K 线、新闻、设置、配网页），约 1.6k 行，改 UI 主要在这里 |
| `market.c` | 行情/分时/K 线/新闻抓取与 JSON 解析（腾讯、新浪、东财） |
| `network.c` | Wi-Fi 扫描/连接、SoftAP 配网、内置 HTTP 服务（手机网页改自选） |
| `voice.c` | 按键录音（I2S + ES8311 类 codec）、远场识别请求 |
| `update.c` | HTTPS OTA 客户端、版本校验、回滚 |
| `usage.c` / `font.c` | 使用统计上报、字库加载 |
| `setup.html`、`stock_font.bin`、`clock_digits.bin`、`gbk_table.bin`、`morning.pcm`、`noon.pcm` | 内嵌资源（已随仓库提供，无需重新生成） |

如需重建资源（可选）：`python -m pip install Pillow fonttools` → 把 `NotoSansCJKsc-Regular.otf` 放项目根目录 → `python tools/make_public_assets.py && python tools/make_assets.py NotoSansCJKsc-Regular.otf`。

---

## 6. Git 说明

- `origin` 指向上游 GitHub（rhino918，只读）；`fork` 指向 <git@github.com:jinjieqqq2016/XiaoQi-Stock-Assistant.git>（可写）。本地开发在 `local-dev` 分支提交，发布时推到 `fork` 的 `main` 并打 tag（当前 `v1.1.1`）。
- 当前账号 jinjieqqq2016 对上游没有写权限，所以发布走 fork；要回馈上游可用 PR。
- 已被忽略、不会提交：`build/`、`managed_components/`、`sdkconfig`、`sdkconfig.old`、`*.pem`、`__pycache__/`。
- 新增的 `scripts/`、`dist/` 中，`dist/` 为本次烧录产物（体积较大，按需决定是否入库）。

---

## 7. 实机验证记录（2026-12-24）

板子实测：ESP32-S3 + 8 MB PSRAM + 32 MB Flash，MAC `cc:68:c7:91:29:e0`，USB-Serial/JTAG 免驱，串口 `usbmodem*`。

### 硬件自检（来自串口日志）
| 模块 | 结果 |
| --- | --- |
| 屏 CO5300 | `panel create success v2.2.0`，亮度 77% |
| 触摸 CST9217 | `Checkcode 0x204ECACA`，466×466 |
| 音频 ES8311 + ES7210 | 输出/麦克风就绪 |
| Wi-Fi | 连上 2.4 GHz，`192.168.101.25`，网页服务返回 200、`/config` 无密钥返回 403 |
| 运行 | 无 panic、无重启循环；heap 7.9 MB、PSRAM 7.7 MB 可用 |

### 数据链路实测（与设备同出口）
| 接口 | 用途 | 结果 |
| --- | --- | --- |
| `qt.gtimg.cn` | A 股/美股实时报价 | ✅ |
| `ifzq.gtimg.cn` | 日 K | ✅ |
| `quotes.sina.cn` | A 股分钟 K | ✅ |
| `search-api-web.eastmoney.com` | 新闻 | ✅ |
| `push2his.eastmoney.com` | 美股分钟 K | ❌ 服务端 TLS 后空回复（3/3 失败） |
| `push2.eastmoney.com` | 分时兜底 | ✅ |

### 本地改动
1. `main/app.c`：新增 `boot_report()` 开机自检日志（版本、heap/PSRAM、自选清单、三股K线选择）。
2. `main/app.c`：首次开机（NVS 为空）默认自选新增 `AAPL`，变成 4 只。
3. `main/market.c`：新增 `fetch_us_trends()`，`push2his` 的 1 分钟 K 失败时改用东财分时接口兜底，逐分钟点退化为同价 K 柱（折线走势），不再直接报错。


---

## 8. 本地新增功能：涨跌提醒（价格上下限）

**入口**：个股页（A 股 / 美股）点「提醒」→ 进入「涨跌提醒」页面。

**页面结构**（466×466 圆屏，自下而上）：
- 顶部：股票名 + 现价
- 中部两行：「涨破 ▸ 价格」与「跌破 ▸ 价格」，每行右侧 −/+ 各一个按钮
- 底部：「清除」「返回」两个按钮

**操作**：
- `+ / −` 每次按当前价的 1% 步进（最低 1 分）。某一边为 `0`（未设置）时，第一次点按以**当前价 ± 1 步**为起点，不会出现从 0 元起算的离谱值。
- 「清除」把该股上下限归零（并写盘）。
- 「返回」或右滑回到个股页。
- 未设置的边显示 `--`，只有设置过的一边参与判断。

**触发逻辑**（`main/market.c`，报价刷新线程内）：
- 现价（`strtod(price) * 100 + 0.5` 转成「分」）≥ 上限 → 触发「涨破」
- 现价 ≤ 下限 → 触发「跌破」
- 命中后：① 该股提醒清零并 `settings_save()` 落盘（只响一次，不重复骚扰）；② 记录到最多 4 条 `fired[][]`；③ **释放 `app_mutex` 之后**才调 `screen_alert()`（先 `alert_beep()` 播提示音，再取 `lvgl_port_lock` 显示 5 秒顶部提示「<代码> 涨破/跌破提醒」）。
- 锁顺序：`app_mutex` → 释放 → `lvgl_port_lock`，避免与 LVGL 线程形成 ABBA 死锁；改动时勿破坏。

**提示音**（`main/voice.c`）：`play_alert_tone()` 用 1046 Hz / 1319 Hz 两声、各 110 ms、10 ms 淡入淡出，`FRAME_SAMPLES = 320` 分块写 `esp_codec_dev_write`，全程持 `audio_lock`；由 `opening_task` 在播放队列最前面优先处理（`alert_pending` 原子标志），不会和开机播报串音。

**存储**：每只股票 2 个 `uint32`（单位＝分，`0` 表示未设置），随 `settings_v4` 一起写 NVS，并递增 `settings_revision`，网页侧配置同步逻辑不受影响。

**实测**：
- `./scripts/build.sh` 编译干净（无 error/warning），`build/stock_companion_175c.bin` 6.8 MB，分区余量 16%。
- 已烧录（460800，5 段 `Hash of data verified`），重启自检正常：heap 7989 KB / PSRAM 7737 KB、自选 4 只、Wi-Fi 连上、28 秒无 panic。
- 触摸交互（设上限 → 到价响铃 + 顶部提示）需在屏上手动点按确认。
