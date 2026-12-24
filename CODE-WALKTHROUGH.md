# 源代码梳理（圆盯 DotWatch · ESP32-S3 圆屏看盘固件）

面向想读代码、改代码的人：这份文档说明仓库里每个文件负责什么、开机后代码怎么跑起来、行情数据从哪来、状态存在哪、本地相对上游改了什么。更偏操作的构建与烧录步骤见 [DEV-SETUP.md](DEV-SETUP.md)，宣传口径见 [promo/宣传册.md](promo/宣传册.md)。

## 1. 一览

| 项 | 内容 |
| --- | --- |
| 平台 | ESP32-S3（8 MB PSRAM / 32 MB Flash），微雪 ESP32-S3-Touch-AMOLED-1.75C |
| 框架 | ESP-IDF 6.0.2 + LVGL（`espressif/esp_lvgl_port`）+ `esp_lcd_co5300` 面板驱动 |
| 语言 | C，`main/` 下 9 个源文件约 4.8k 行 + 6 个内嵌二进制资源 |
| 入口 | `main/app.c` 的 `app_main()` |
| 界面 | 466×466 圆形 AMOLED，CO5300（QSPI），电容触控 CST9217，一个实体电源键 |

```
main/
├── app.c / app.h        全局状态、锁、设置读写、自选股增删、开机自检
├── board.c              板级：SPI 屏、LVGL 端口、触摸、电源键、电池、亮度
├── network.c            Wi-Fi 扫描/连接/重连、SoftAP 配网、内置 HTTP 服务
├── market.c             行情：报价 / K 线 / 分时 / 新闻的抓取与解析
├── screen.c             LVGL 全部界面（约 1.7k 行，改 UI 主要在这里）
├── voice.c              音频：I2S 采集/播放、提示音、开机播报、远程识别
├── update.c             HTTPS OTA、版本比较、回滚保护、设备管理心跳
├── usage.c              可选的使用统计（默认关闭，带同意开关）
├── font.c               自定义字库 lv_font_t 读取（stock_font.bin）
└── 资源（EMBED_FILES） setup.html、stock_font.bin、clock_digits.bin、gbk_table.bin、morning.pcm、noon.pcm
```

## 2. 启动流程（`app_main`）

`main/app.c` 的 `app_main()` 按下面的顺序把所有模块拉起来：

1. `nvs_flash_init()`，NVS 分区异常时擦除重建；若是 OTA 待验证镜像则回滚。
2. 建全局互斥锁 `app_mutex`，`usage_init()`，`update_boot()` 判断是否需要 OTA 回滚或恢复。
3. 在 PSRAM 里分配 `app.news`（21 条新闻槽）、`app.chart`（1 只当前 + 3 只对比 K 线）。
4. `settings_load()` / `overview_load()` 读 NVS，`boot_report()` 打一行开机自检日志（版本、heap、PSRAM、自选清单、三股 K 线选择）。
5. 依次启动 `market_start()` → `network_start()` → `board_start()` → `screen_start()`。

`board_start()`（`board.c`）负责 SPI2 总线、CO5300 面板、`lvgl_port_init()`（优先级 6、绑核 1）、CST9217 触摸输入设备、电源键轮询、电池采集任务 `stock-battery`。`screen_start()` 在 `screen.c` 里建首个页面（自选列表或时钟）。

## 3. 模块职责

### `app.c` / `app.h` — 全局状态与设置
- 全局 `App app` 结构体（`app.h`）：`Settings`（Wi-Fi、自选、语音、提醒上下限等）、`Quote[WATCH_LIMIT+1]`、新闻/K 线指针、IP、电量等。
- 常量：`WATCH_LIMIT 20`（自选上限）、`NEWS_LIMIT 20`、`CANDLE_LIMIT 120`、`OVERVIEW_COUNT 3`。
- `normalize_symbol()`：把 `600519` / `sh600519` 归一成腾讯格式 `sh600519`，6 位字母按美股代码处理（大写）。
- `settings_load()` / `settings_save()`：读写 NVS `stock` 分区的 `settings_v4`，并兼容迁移 `settings_v3/v2/v1`；首次开机的默认自选是 `sh600519, sz300750, sh601318, AAPL`。
- `watchlist_edit()`：自选增删排序；`overview_save()`：三股同屏的选择。
- 本地新增：`alert_save()` / `alert_values()`（涨跌提醒读写，单位＝分）。

### `board.c` — 板级与输入
- `board_set_brightness()`、`set_display()`、`board_start()`。
- 触摸读取带「熄屏唤醒」逻辑；电源键轮询 `poll_power_key()` 做短按切时钟、长按息屏。
- `battery_worker` 周期读 AXP2101 电量与充电状态；`log_power()`/`diag_read()` 是电源芯片的诊断日志。
- `align_panel_area()` 处理圆屏可视区域对齐。

### `network.c` — 联网与配网
- STA 连接、重连 `maintain_wifi`，断开时切 SoftAP（`Stock-175C-xxxx`），网页 `setup.html` 配网。
- 内置 HTTP 服务（默认 80 端口），路由表见 `web_start()`：

| 路由 | 方法 | 作用 |
| --- | --- | --- |
| `/` | GET | 手机配网 / 自选管理页面（`setup.html`） |
| `/config` | GET / POST | 读 / 写设置（无密钥鉴权，`authorized()` 校验 `setup_key`） |
| `/wifi` | GET | 扫描附近 Wi-Fi 返回 JSON |
| `/preferences` | POST | 亮度、音量、语音开关等偏好 |
| `/update-url` | POST | 设置 OTA 地址 |
| `/voice-pair` | POST | 保存远程语音配对令牌 |
| `/reset` | POST | 清空设置并重启 |

- `voice_authorization()` 生成 `/voice-pair` 与语音识别请求用的鉴权头。

### `market.c` — 行情数据（约 900 行）
四条独立任务：`stock-quotes`（报价）、`stock-charts`（A 股 K 线）、`stock-us`（美股 K 线）、`stock-news`（新闻），优先级都是 4。

| 任务 | 数据源 | 说明 |
| --- | --- | --- |
| `quote_worker` → `refresh_quotes()` | `qt.gtimg.cn` | A 股与美股报价，4 秒一轮；交易时段判断 `trading_window()` |
| `cn_chart_worker` → `fetch_cn_chart()` | `ifzq.gtimg.cn`（日 K）、`quotes.sina.cn`（A 股分钟） | 单股与三股同屏 |
| `us_worker` → `refresh_us_chart()` | 东财 `push2his` 分钟 K；失败走 `fetch_us_trends()`（`push2.eastmoney.com/api/qt/stock/trends2/get` 分时）兜底 | 本地新增兜底，逐分钟点退化为同价 K 柱 |
| `news_worker` → `fetch_news()` | `search-api-web.eastmoney.com` | 按股票名搜索资讯，`clean_text()` 去标签 |

- 报价刷新在 `app_mutex` 锁内比较涨跌提醒上下限；命中就清零、落盘、记录 `fired[][]`，**出锁之后**才调 `screen_alert()`（见第 5 节）。
- 文本处理：GBK→UTF-8 用内嵌 `gbk_table.bin`，`utf8_encode()`、`gbk_name()` 负责股票名称转换。

### `screen.c` — 界面（LVGL）
- 每个页面一个 `build_xxx()`：`build_watchlist()` 自选列表、`build_overview()` 三股同屏、`build_quote()` 个股页、`draw_candles()` K 线（`plot_line()` 画折线）、`build_news()`/`build_article()` 新闻、`build_lookup()` 代码搜索、`build_management()`/`build_editor()` 自选管理、`build_wifi_list()`/`build_password()`/`build_join()` 配网、`build_alert()` 涨跌提醒、`update_clock()` 待机时钟（`screen_clock()`）。
- 手势与按键：`swipe_screen()` 左右滑切自选，`open_page()`/`open_stock()` 点击进详情。
- 颜色：`price_color()` 按涨跌幅给红/绿（A 股口径）。

### `voice.c` — 音频
- 初始化 ES8311 输出 + ES7210 麦克风（I2S），`audio_lock` 保护播放。
- `opening_worker` 按时间播开盘/午间提示音（`morning.pcm`、`noon.pcm`，可用开关关闭）；本地新增 `alert_beep()` / `play_alert_tone()` 优先插入提示音。
- `voice_worker` 按键录音并做本地/远程识别（`CONFIG_STOCK_ASSISTANT_REMOTE_VOICE` 默认关，开启后录音上传到配置的 HTTPS 地址）。

### `update.c` — OTA 与设备管理
- `update_request()` 手动检查、`update_heartbeat()` 周期心跳、`update_boot()` 开机校验；`transfer()` 下载并写分区，签名校验失败回滚。
- `fleet_*` 为可选的设备管理服务对接（需自建服务与密钥，仓库不含任何生产凭据）。

### `usage.c` / `font.c`
- `usage.c`：可选的指标计数（报价次数、语音次数、错误数等），仅用户同意后上报。
- `font.c`：解析打包字库 `stock_font.bin` 的字形位图；`clock_digits.bin` 给大号时钟数字。

## 4. 状态与存储（NVS）

| 命名空间 | 键 | 内容 |
| --- | --- | --- |
| `stock` | `settings_v4` | `Settings` 整个结构体（Wi-Fi、自选、语音、亮度音量、`alerts[20]` 上下限） |
| `stock` | `overview` | 三股同屏的 3 个代码 |
| `stock` | `brightness` / `ota_url` / `voice_token` | 亮度、OTA 地址、语音配对令牌 |
| `stock` | `settings_v1..v3` | 历史版本，只读迁移 |
| `fleet` | `config` | 设备管理服务配置，仅在启用设备管理时使用 |

## 5. 并发与加锁约定（改代码必读）

- `app_mutex`：保护 `App` 里的共享状态（`quotes`、`settings`、`revision` 等）。网络线程、LVGL 线程都可能拿它。
- LVGL 锁：由 `lvgl_port_lock()` / `lvgl_port_unlock()` 提供，所有改界面的调用都要持有。
- `audio_lock`：保护 I2S 写，提示音与开机播报共用。
- **锁顺序**：不要一边持 `app_mutex` 一边去取 LVGL 锁（可能和 LVGL 线程形成 ABBA 死锁）。`refresh_quotes()` 的写法是范例——锁内只做判断与状态更新，出锁后再 `screen_alert()`。

## 6. 本地相对上游的改动

上游基线：`rhino918/XiaoQi-Stock-Assistant` 的 `v1.0.0`（commit `181753f`）。

| 提交 | 内容 | 文件 |
| --- | --- | --- |
| `98e1b06` | 本地构建/烧录脚本与开发手册、OTA 签名密钥说明 | `scripts/*.sh`、`DEV-SETUP.md` |
| `9b4a976` | 开机自检日志 `boot_report()`；默认自选加入 `AAPL`；美股分钟 K 失败改走 `fetch_us_trends()` 分时兜底 | `main/app.c`、`main/market.c` |
| `996a4dd` | 涨跌提醒：`ALERT_PAGE` 界面、`alert_save/alert_values`、报价线程命中判断、`alert_beep()` 提示音、`screen_alert()` 顶部提示 | `main/app.h/.c`、`main/screen.c`、`main/market.c`、`main/voice.c` |
| `96e43f9` 起 | `promo/` 宣传物料（实机截图、朋友圈图、飞书 Slides 生成脚本与页面 XML） | `promo/` |

新增的公开接口（`app.h`）：`alert_beep()`、`alert_save()`、`alert_values()`、`screen_alert()`。

## 7. 建议的阅读顺序

1. `app.h` — 先看清 `Settings`、`Quote`、`Chart`、`App` 几个结构体，后面所有代码都在操作它们。
2. `app.c` — 开机流程、默认值、NVS 读写。
3. `market.c` — 数据从哪来、怎么解析；重点看 `refresh_quotes()` 与 `refresh_cn_chart()`。
4. `screen.c` — 先看 `build_watchlist()` → `build_quote()` → `draw_candles()`，其余页面套路一致。
5. `network.c` — 路由表 + `web_start()`，对照 `setup.html` 看手机网页改了哪些字段。
6. `voice.c` / `update.c` / `usage.c` — 按需看，都是可选能力。

## 8. 构建、烧录与版本

```bash
./scripts/env.sh         # 激活 ESP-IDF 6.0.2
./scripts/build.sh       # idf.py build，并打印产物大小与分区余量
./scripts/flash.sh       # 按分区地址 5 段烧录（默认 460800）
./scripts/flash-merged.sh  # 0x0 起整片烧合并镜像
./scripts/package.sh     # 生成 dist/DotWatch-175C-<ver>/ 发行目录
```

当前固件版本 `1.1.1`（`CMakeLists.txt` 的 `PROJECT_VER`）：上游 v1.0.0 + 本地增强（开机自检、美股兜底、涨跌提醒）+ 品牌更名为圆盯 DotWatch（关于页、手机网页标题、SoftAP 前缀 `DotWatch-175C-`、Kconfig 菜单名）。烧录地址表、OTA 密钥说明、实机验证记录见 [DEV-SETUP.md](DEV-SETUP.md)。