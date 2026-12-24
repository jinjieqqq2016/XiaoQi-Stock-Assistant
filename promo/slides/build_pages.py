#!/usr/bin/env python3
"""生成宣传幻灯片各页 XML（960×540，深色科技风）。"""
from pathlib import Path

HERE = Path(__file__).resolve().parent

BG = "rgb(9,10,12)"
PANEL = "rgb(20,23,27)"
INK = "rgb(247,248,250)"
SUB = "rgb(150,158,168)"
DIM = "rgb(110,118,128)"
TEAL = "rgb(52,211,190)"
ROSE = "rgb(245,118,146)"
LINE = "rgba(255,255,255,0.14)"
FONT = "思源黑体"

IMG = {
    "hero": "HtdbbORJ1odSiOxFmXbcNcBunEf",
    "list": "AWy6bjfVeoJPO7xwbUwco0KvnDb",
    "chart": "M4ICbzd2PoknbSxpiDgcTLIenie",
    "news": "SHBwb5mN9oKzMvxKl37cVT2Nn6g",
    "clock": "KoWXbarbeo6y01xlkyJcoJQunGh",
}


def txt(x, y, w, h, lines, size=16, color=INK, bold=False, spacing="multiple:1.6",
        align="left", valign="top", ls=0):
    body = "".join(f"<p>{ln}</p>" for ln in lines)
    return (f'<shape type="text" topLeftX="{x}" topLeftY="{y}" width="{w}" height="{h}">'
            f'<content fontSize="{size}" fontFamily="{FONT}" color="{color}"'
            f'{" bold=\"true\"" if bold else ""} lineSpacing="{spacing}" textAlign="{align}"'
            f' verticalAlign="{valign}" letterSpacing="{ls}" autoFit="no-auto-fit">{body}</content></shape>')


def rect(x, y, w, h, fill=None, border=None, radius=0, width=1):
    f = f'<fill><fillColor color="{fill}"/></fill>' if fill else ""
    b = f'<border color="{border}" width="{width}"/>' if border else ""
    r = f' presetHandlers="{radius}"' if radius else ""
    return f'<shape type="rect" topLeftX="{x}" topLeftY="{y}" width="{w}" height="{h}"{r}>{f}{b}</shape>'


def hline(x1, x2, y, color=LINE, w=1):
    return f'<line startX="{x1}" startY="{y}" endX="{x2}" endY="{y}"><border color="{color}" width="{w}"/></line>'


def arrow(x1, y1, x2, y2, color="rgba(255,255,255,0.28)"):
    return (f'<line startX="{x1}" startY="{y1}" endX="{x2}" endY="{y2}">'
            f'<border color="{color}" width="1"/>'
            f'<endArrow type="arrow" widthScale="sm" heightScale="sm"/></line>')


def img(token, x, y, w, h, crop=None):
    c = f'<crop type="{crop}"/>' if crop else ""
    return f'<img src="{token}" topLeftX="{x}" topLeftY="{y}" width="{w}" height="{h}">{c}</img>'


def slide(data, bg=BG, note=None):
    n = f"<note><content fontSize=\"14\" fontFamily=\"{FONT}\" color=\"{INK}\"><p>{'</p><p>'.join(note)}</p></content></note>" if note else ""
    return (f'<slide><style><fill><fillColor color="{bg}"/></fill></style>'
            f'<data>{"".join(data)}</data>{n}</slide>')


def page_no(n):
    return txt(846, 496, 60, 20, [f"{n:02d} / 10"], 14, DIM, align="right", spacing="multiple:1.0")


def eyebrow(text, y=56, color=TEAL):
    return txt(60, y, 500, 20, [text], 14, color, ls=2, spacing="multiple:1.0")


pages = []

# 01 封面
pages.append(slide([
    eyebrow("OPEN SOURCE FIRMWARE  ·  ESP32-S3", 92),
    txt(60, 126, 150, 90, ["圆盯"], 54, INK, bold=True, spacing="multiple:1.1", ls=6),
    txt(184, 154, 260, 30, ["DotWatch"], 22, TEAL, spacing="multiple:1.0", ls=1),
    txt(60, 214, 470, 34, ["把一块 1.75 英寸圆屏", "放上桌当看盘窗口"], 21, "rgb(198,204,212)", spacing="multiple:1.5"),
    hline(60, 500, 314),
    txt(60, 334, 470, 90, ["A 股 / 美股自选、分钟走势、个股新闻，", "外加本地增强的涨跌提醒。"], 16, SUB, spacing="multiple:1.8"),
    txt(60, 452, 470, 22, ["github.com/rhino918/XiaoQi-Stock-Assistant"], 14, TEAL, spacing="multiple:1.0"),
    img(IMG["hero"], 556, 96, 344, 320),
], note=[
    "圆盯 DotWatch，是把微雪 1.75 英寸圆屏开发板做成的一台桌面看盘设备。",
    "它不依赖手机：连上 Wi-Fi 之后，自选、走势、新闻都在屏上完成。",
    "固件是开源的，仓库里有完整代码、构建脚本和烧录说明。",
]))

# 02 它是什么
hw = [
    ("屏幕", "466 × 466 AMOLED，CO5300 驱动"),
    ("主控", "ESP32-S3，8 MB PSRAM，32 MB Flash"),
    ("交互", "CST9217 电容触控 + 实体电源键"),
    ("音频", "ES8311 输出 + ES7210 麦克风，AXP2101 电源管理"),
]
items = []
y = 168
for k, v in hw:
    items.append(txt(60, y, 420, 20, [k], 14, TEAL, ls=1, spacing="multiple:1.0"))
    items.append(txt(60, y + 24, 440, 26, [v], 17, INK, spacing="multiple:1.0"))
    items.append(hline(60, 500, y + 60, "rgba(255,255,255,0.08)"))
    y += 74
pages.append(slide([
    txt(60, 52, 700, 44, ["一块 466×466 的圆屏，装进桌面"], 34, INK, bold=True, spacing="multiple:1.1"),
    txt(60, 100, 620, 24, ["硬件是微雪 ESP32-S3-Touch-AMOLED-1.75C，软件全部跑在这块片上。"], 15, SUB, spacing="multiple:1.2"),
    *items,
    img(IMG["list"], 636, 150, 268, 268, "ellipse"),
], note=[
    "设备本体就是一块圆屏开发板，屏幕 466×466，AMOLED 面板。",
    "主控是 ESP32-S3，8 MB PSRAM 加 32 MB Flash，跑界面和联网都够。",
    "触摸用 CST9217，另外保留一个实体电源键做时钟切换。",
]))

# 03 三种看盘姿势
tri = []
tiles = [
    (IMG["chart"], 120, "1 分钟 K 线", "日线 / 三股同屏"),
    (IMG["news"], 380, "个股新闻", "标题 · 来源 · 摘要"),
    (IMG["clock"], 640, "待机时钟", "短按电源键切换"),
]
for token, x, cap, note in tiles:
    tri.append(img(token, x, 148, 200, 200, "ellipse"))
    tri.append(txt(x, 362, 200, 26, [cap], 19, INK, align="center", spacing="multiple:1.1"))
    tri.append(txt(x, 394, 200, 22, [note], 14, SUB, align="center", spacing="multiple:1.1"))
pages.append(slide([
    txt(60, 52, 800, 44, ["自选、走势、新闻，一屏到底"], 34, INK, bold=True, spacing="multiple:1.1"),
    txt(60, 100, 720, 24, ["同一块屏，三种画面靠滑动和点击切换，不需要手机配合。"], 15, SUB, spacing="multiple:1.2"),
    *tri,
    hline(60, 900, 448, "rgba(255,255,255,0.08)"),
    txt(60, 462, 780, 22, ["实机照片：所拍界面为开源版，行情与新闻为拍摄时内容。"], 14, DIM, spacing="multiple:1.0"),
    page_no(3),
], note=[
    "左边是分钟 K 线，可以看单只，也可以把三只放在同一屏对比。",
    "中间是个股新闻，上下滑动看标题和来源，点开看摘要。",
    "右边是待机时钟，短按电源键就切过去，放着当桌面钟。",
]))

# 04 交互
steps = [
    ("左右滑动", "在自选股之间翻页，最多 20 只"),
    ("点开个股", "进入分钟走势，可加自选、看新闻"),
    ("短按电源键", "切到待机时钟，再按回到行情"),
    ("手机网页配网", "同一热点下改 Wi-Fi、改自选、调亮度和音量"),
]
it = []
y = 158
for i, (k, v) in enumerate(steps, start=1):
    it.append(txt(60, y, 30, 24, [f"{i}"], 15, TEAL, spacing="multiple:1.0"))
    it.append(txt(94, y - 2, 380, 26, [k], 18, INK, bold=True, spacing="multiple:1.1"))
    it.append(txt(94, y + 26, 400, 24, [v], 14, SUB, spacing="multiple:1.4"))
    y += 78
pages.append(slide([
    txt(60, 52, 700, 44, ["摸两下就会用"], 34, INK, bold=True, spacing="multiple:1.1"),
    txt(60, 100, 700, 24, ["屏幕上没有菜单层级，操作都在当前画面完成。"], 15, SUB, spacing="multiple:1.2"),
    *it,
    img(IMG["clock"], 676, 150, 230, 230, "ellipse"),
    txt(636, 396, 300, 44, ["设备会自己开热点", "手机连上去就能改设置"], 14, SUB, align="center", spacing="multiple:1.5"),
], note=[
    "交互只有四件事：左右滑、点开个股、按电源键、用手机网页改设置。",
    "第一次配网时设备会开一个热点，屏幕上有密码，手机连上就能改。",
    "亮度和音量也在网页里调，不用在圆屏上翻菜单。",
]))

# 05 数据链路
chain = [
    rect(60, 158, 178, 54, PANEL, LINE, 10),
    txt(76, 174, 150, 22, ["腾讯 · 实时报价"], 14, INK, spacing="multiple:1.0"),
    rect(60, 228, 178, 54, PANEL, LINE, 10),
    txt(76, 244, 150, 22, ["东方财富 · 分钟 K"], 14, INK, spacing="multiple:1.0"),
    rect(60, 298, 178, 54, PANEL, LINE, 10),
    txt(76, 314, 150, 22, ["新浪 · A 股分时"], 14, INK, spacing="multiple:1.0"),
    rect(330, 196, 180, 118, "rgba(52,211,190,0.10)", "rgba(52,211,190,0.45)", 12),
    txt(342, 224, 156, 60, ["设备内解析", "4 秒刷新一轮"], 15, TEAL, align="center", spacing="multiple:1.5"),
    rect(596, 196, 160, 118, PANEL, LINE, 12),
    txt(608, 224, 136, 60, ["圆屏渲染", "466×466"], 15, INK, align="center", spacing="multiple:1.5"),
    arrow(238, 185, 330, 232),
    arrow(238, 255, 330, 255),
    arrow(238, 325, 330, 278),
    arrow(510, 255, 596, 255),
]
pages.append(slide([
    txt(60, 52, 860, 44, ["行情从三个公开接口进来，落在一块圆屏上"], 32, INK, bold=True, spacing="multiple:1.1"),
    txt(60, 100, 760, 24, ["报价、分钟 K、新闻各走各的接口，设备端只做解析和渲染。"], 15, SUB, spacing="multiple:1.2"),
    *chain,
    hline(60, 900, 412, "rgba(255,255,255,0.08)"),
    txt(60, 426, 840, 60, [
        "接口内容、更新频率和可用范围由数据服务方决定；某一个不可用时，代码里按顺序换下一个。",
        "本项目不提供行情数据授权，商用前需自行核实并取得所需授权。",
    ], 14, DIM, spacing="multiple:1.5"),
    page_no(5),
], note=[
    "报价走腾讯，分钟 K 走东方财富，A 股分时走新浪。",
    "设备端四秒刷一次，解析完直接画在屏上，中间没有服务器。",
    "接口是第三方的，可用性不由我们控制，所以代码里按顺序准备了下一条路。",
]))

# 06 涨跌提醒
pages.append(slide([
    txt(60, 52, 720, 44, ["本地增强：到价提醒，不用一直盯屏"], 32, INK, bold=True, spacing="multiple:1.1"),
    txt(60, 100, 560, 24, ["在开源版基础上加的一层功能，个股页多了一个「提醒」入口。"], 15, SUB, spacing="multiple:1.2"),
    txt(60, 158, 500, 26, ["设上下限", ], 18, INK, bold=True, spacing="multiple:1.1"),
    txt(60, 190, 500, 44, ["点一次 − 或 +，价格按当前价的 1% 走一步，设完即存。"], 15, SUB, spacing="multiple:1.6"),
    txt(60, 246, 500, 26, ["命中就提醒一次"], 18, INK, bold=True, spacing="multiple:1.1"),
    txt(60, 278, 500, 44, ["价格穿过上限或下限，响两声提示音，顶部弹出提示，然后把提醒清掉。"], 15, SUB, spacing="multiple:1.6"),
    txt(60, 334, 500, 26, ["不打扰正常看盘"], 18, INK, bold=True, spacing="multiple:1.1"),
    txt(60, 366, 500, 44, ["提示只响一次，不会反复刷屏；清除和返回都在同一页完成。"], 15, SUB, spacing="multiple:1.6"),
    rect(636, 132, 264, 258, PANEL, "rgba(255,255,255,0.16)", 16),
    txt(652, 154, 232, 24, ["涨跌提醒"], 16, INK, align="center", spacing="multiple:1.0"),
    txt(652, 182, 232, 22, ["贵州茅台 · 600519"], 14, SUB, align="center", spacing="multiple:1.0"),
    txt(652, 212, 232, 40, ["1531.00"], 30, INK, align="center", spacing="multiple:1.0"),
    txt(652, 266, 232, 22, ["涨破 1560.00"], 14, TEAL, align="center", spacing="multiple:1.0"),
    txt(652, 296, 232, 22, ["跌破 1490.00"], 14, ROSE, align="center", spacing="multiple:1.0"),
    hline(660, 876, 334, "rgba(255,255,255,0.10)"),
    txt(652, 346, 232, 22, ["到价响铃，只提醒一次"], 14, DIM, align="center", spacing="multiple:1.0"),
    txt(636, 400, 264, 22, ["界面示意，非实机截图"], 14, DIM, align="center", spacing="multiple:1.0"),
], note=[
    "这是我在这台设备上自己加的功能，开源版原来没有。",
    "个股页多一个「提醒」按钮，进去可以分别设涨破和跌破的价格。",
    "价格穿过设定的线，设备响两声提示音，屏幕顶部弹出提示，然后提醒自动清掉，不会重复打扰。",
]))

# 07 工程
rows = [
    ("bootloader.bin", "0x0"),
    ("partition-table.bin", "0x8000"),
    ("stock_companion_175c.bin", "0x10000"),
    ("srmodels.bin", "0x810000"),
    ("ota_data_initial.bin", "0xb10000"),
]
trs = ['<tr height="34"><td><fill><fillColor color="rgba(255,255,255,0.06)"/></fill>'
       f'<content fontSize="14" fontFamily="{FONT}" color="{SUB}" bold="true"><p>镜像</p></content></td>'
       '<td><fill><fillColor color="rgba(255,255,255,0.06)"/></fill>'
       f'<content fontSize="14" fontFamily="{FONT}" color="{SUB}" bold="true" textAlign="right"><p>地址</p></content></td></tr>']
for name, addr in rows:
    trs.append(f'<tr height="32"><td><content fontSize="14" fontFamily="{FONT}" color="{INK}" textAlign="left"><p>{name}</p></content></td>'
               f'<td><content fontSize="14" fontFamily="{FONT}" color="{TEAL}" textAlign="right"><p>{addr}</p></content></td></tr>')
table = ('<table topLeftX="560" topLeftY="168" width="340" height="196">'
         '<colgroup><col width="232"/><col/></colgroup>' + "".join(trs) + "</table>")
build = [
    ("1", "装好 ESP-IDF 6.0.2", "export.sh 之后 idf.py --version 为 v6.0.2"),
    ("2", "./scripts/build.sh", "编译并打印产物大小与分区余量"),
    ("3", "./scripts/flash.sh", "按分区地址烧录，失败可退回 460800 波特率"),
]
bi = []
y = 168
for i, k, v in build:
    bi.append(txt(60, y, 26, 24, [i], 15, TEAL, spacing="multiple:1.0"))
    bi.append(txt(90, y - 2, 420, 26, [k], 17, INK, bold=True, spacing="multiple:1.1"))
    bi.append(txt(90, y + 26, 440, 24, [v], 14, SUB, spacing="multiple:1.4"))
    y += 74
pages.append(slide([
    txt(60, 52, 800, 44, ["一条命令编译，五段镜像烧录"], 34, INK, bold=True, spacing="multiple:1.1"),
    txt(60, 100, 840, 24, ["仓库里补齐了环境脚本、构建脚本和烧录脚本，换台机器也能复现。"], 15, SUB, spacing="multiple:1.2"),
    *bi,
    txt(560, 140, 340, 22, ["烧录地址（32 MB Flash，双 OTA 分区）"], 14, SUB, spacing="multiple:1.0"),
    table,
    txt(560, 386, 340, 44, ["另有合并镜像：从 0x0 起一整片写入，适合量产复制。"], 14, DIM, spacing="multiple:1.5"),
], note=[
    "左边三步：装环境、编译、烧录，脚本都在仓库里。",
    "右边是五个镜像各自的烧录地址，从 bootloader 到 OTA 初始数据。",
    "如果不想逐段烧，还有一个从 0 地址开始的合并镜像，整片写进去就行。",
]))

# 08 实机验证
kpis = [
    ("7.8 MB", "可用内存 heap", TEAL),
    ("7.6 MB", "PSRAM 可用", INK),
    ("466×466", "触控自检通过", INK),
    ("-57 dBm", "Wi-Fi 信号", INK),
]
kp = []
x = 60
for big, label, color in kpis:
    kp.append(rect(x, 152, 196, 96, PANEL, "rgba(255,255,255,0.10)", 10))
    kp.append(txt(x + 16, 170, 170, 34, [big], 26, color, spacing="multiple:1.0"))
    kp.append(txt(x + 16, 208, 170, 22, [label], 14, SUB, spacing="multiple:1.0"))
    x += 212

check = [
    ("腾讯实时报价", "A 股与美股均返回", TEAL),
    ("东财日 K", "单股与三股同屏", TEAL),
    ("新浪 A 股分时", "分钟点完整", TEAL),
    ("东财美股分钟 K", "服务端空回复，已换分时兜底", ROSE),
]
ck = []
y = 300
for name, result, color in check:
    ck.append(txt(60, y, 260, 22, [name], 15, INK, spacing="multiple:1.0"))
    ck.append(txt(330, y, 560, 22, [result], 15, color, spacing="multiple:1.0"))
    ck.append(hline(60, 900, y + 34, "rgba(255,255,255,0.08)"))
    y += 46
pages.append(slide([
    txt(60, 52, 800, 44, ["接上电就能跑，掉链子的接口也补上了"], 32, INK, bold=True, spacing="multiple:1.1"),
    txt(60, 100, 820, 24, ["以下为本机实机测量与接口实测，测量时间为 2026-12-24。"], 15, SUB, spacing="multiple:1.2"),
    *kp,
    txt(60, 268, 400, 22, ["接口实测"], 14, TEAL, ls=1, spacing="multiple:1.0"),
    *ck,
    page_no(8),
], note=[
    "四个数字是设备启动时打出来的：内存和 PSRAM 都有富余，触控自检通过，Wi-Fi 信号 -57。",
    "接口逐个试过，只有东财的美股分钟 K 在这个网络下空回复。",
    "所以代码里加了一条兜底：换成分时接口，逐分钟点退化成折线走势，不会再直接报错。",
]))

# 09 边界与合规
facts = [
    ("数据", "行情来自腾讯、东方财富、新浪的公开接口，本项目不提供数据授权，也不承诺可用于商业展示。"),
    ("语音", "远程识别默认关闭；自行编译并配对后，才会在按下语音键时上传录音。"),
    ("云服务", "设备管理与 OTA 需要自行部署兼容服务，仓库不含任何生产设备编号、令牌或签名私钥。"),
    ("许可", "自有固件代码为 Apache-2.0；中文字库来自 Noto Sans CJK，按 SIL OFL 1.1 使用。"),
]
fx = []
y = 152
for k, v in facts:
    fx.append(txt(60, y, 60, 24, [k], 15, TEAL, spacing="multiple:1.0"))
    fx.append(txt(132, y, 768, 54, [v], 15, SUB, spacing="multiple:1.6"))
    fx.append(hline(60, 900, y + 62, "rgba(255,255,255,0.08)"))
    y += 82
pages.append(slide([
    txt(60, 52, 800, 44, ["能做什么、不能做什么，先说清楚"], 34, INK, bold=True, spacing="multiple:1.1"),
    txt(60, 100, 840, 24, ["这是一台个人用的看盘小屏，不是交易终端，也不构成投资建议。"], 15, SUB, spacing="multiple:1.2"),
    *fx,
    page_no(9),
], note=[
    "先把边界讲清楚：行情是第三方公开接口，商用要自己拿授权。",
    "语音默认是关的，OTA 和管理后台得自己搭。",
    "代码是 Apache-2.0，字库按 OFL 用，第三方组件许可都在仓库里。",
]))

# 10 结尾
pages.append(slide([
    eyebrow("APACHE-2.0  ·  ESP32-S3", 96),
    txt(60, 132, 820, 90, ["开源、可改、可烧"], 52, INK, bold=True, spacing="multiple:1.1"),
    txt(60, 232, 540, 80, ["仓库里有完整固件、构建脚本和烧录手册；", "换一块同型号的板子，照着手册就能复现。"], 16, SUB, spacing="multiple:1.7"),
    hline(60, 500, 320),
    txt(60, 340, 500, 24, ["代码仓库"], 14, TEAL, ls=1, spacing="multiple:1.0"),
    txt(60, 368, 520, 26, ["github.com/rhino918/XiaoQi-Stock-Assistant"], 16, INK, spacing="multiple:1.0"),
    txt(60, 404, 500, 24, ["硬件型号"], 14, TEAL, ls=1, spacing="multiple:1.0"),
    txt(60, 432, 520, 26, ["微雪 ESP32-S3-Touch-AMOLED-1.75C（32 MB Flash）"], 16, INK, spacing="multiple:1.0"),
    img(IMG["list"], 640, 150, 240, 240, "ellipse"),
], note=[
    "结尾就三件事：仓库地址、硬件型号、许可。",
    "想改哪一块都可以，代码结构按功能拆开，改完一条命令重新烧。",
    "同型号板子到手，照烧录手册走一遍就能用。",
]))

for i, s in enumerate(pages, start=1):
    (HERE / f"page-{i:02d}.xml").write_text(s, encoding="utf-8")
print("written", len(pages), "pages")
