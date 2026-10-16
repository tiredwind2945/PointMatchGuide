"""Build self-contained theme-aware SVGs from the imagegen device layers."""

import base64
from pathlib import Path
from xml.sax.saxutils import escape


ASSETS = Path(__file__).resolve().parent / "v1/assets/projectcreation"
STYLE = """
svg { --ink:#2e4055; --muted:#576b80; --accent:#456f96; --wire:#648bae;
      --return:#7c91a7; --paper:#f2f5f8; --edge:#cbd6e1; --selected:#e1ecf5; }
@media (prefers-color-scheme:dark) {
  svg { --ink:#e0e9f2; --muted:#b7c5d5; --accent:#b4cde4; --wire:#92b5d3;
        --return:#a4b5c6; --paper:#26384c; --edge:#52677c; --selected:#34516c; }
}
text { font-family:'Noto Sans CJK SC','Microsoft YaHei','Segoe UI',sans-serif;
       fill:var(--ink); text-anchor:middle; }
.title { font-size:56px; font-weight:650; text-anchor:start; }
.device { font-size:32px; font-weight:600; }
.detail { font-size:24px; fill:var(--muted); }
.protocol { font-size:30px; font-weight:600; fill:var(--accent); }
.note { font-size:24px; fill:var(--muted); text-anchor:start; }
.wire { fill:none; stroke:var(--wire); stroke-width:4; stroke-linecap:round;
        stroke-linejoin:round; marker-end:url(#arrow); }
.return { stroke:var(--return); marker-end:url(#returnarrow); }
.offline { stroke-dasharray:10 10; }
.panel { fill:var(--paper); stroke:var(--edge); stroke-width:1.5; }
.selected { fill:var(--selected); }
"""


def text(x, y, content, kind="detail"):
    return f'<text x="{x}" y="{y}" class="{kind}">{escape(content)}</text>'


def wire(path, kind=""):
    return f'<path d="{path}" class="wire {kind}"/>'


def label(x, y, name, detail=""):
    return text(x, y, name, "device") + (text(x, y + 36, detail) if detail else "")


def protocol(x, y, name, detail=""):
    return text(x, y, name, "protocol") + (text(x, y + 33, detail) if detail else "")


def station():
    return (
        wire("M350 258H1100")
        + wire("M1100 325H395", "return")
        + wire("M415 435H490V565Q490 620 545 620H1118")
        + wire("M1167 762H485Q440 762 440 717V475Q440 455 420 455", "return offline")
        + protocol(760, 210, "IEC 61850 MMS", "模拟装置发点")
        + protocol(760, 370, "IEC 104", "回传核对")
        + protocol(760, 568, "IEC 61850 MMS", "数据报告")
        + protocol(760, 710, "日志文件", "导入比对")
        + label(232, 515, "本工具", "装置模拟 + 104 主站模拟")
        + label(1280, 449, "通信网关机", "MMS Client · 104 Server")
        + label(1290, 926, "监控后台", "MMS Client")
        + text(56, 995, "图示遥信 / 遥测主流程；后台核对通过日志文件完成", "note")
    )


def simulation():
    return (
        wire("M377 370H548")
        + wire("M699 370H884")
        + wire("M1044 370H1213")
        + protocol(463, 333, "实际加量")
        + protocol(792, 333, "现场通信")
        + protocol(1130, 333, "IEC 104")
        + label(220, 539, "继保测试仪")
        + label(625, 539, "真实间隔层装置")
        + label(977, 539, "通信网关机", "104 Server")
        + label(1315, 539, "本工具", "104 主站模拟 · Client")
        + label(650, 900, "监控后台", "现场显示核对")
        + text(1030, 720, "后台接线按现场配置")
        + text(65, 978, "真实装置发点，人工确认结果", "note")
    )


def point_match():
    return (
        wire("M380 538H570")
        + wire("M980 538H1176")
        + protocol(497, 470, "IEC 104", "初始化 / 测试值")
        + protocol(1063, 470, "IEC 61850 MMS", "模拟 IED 报告")
        + label(220, 292, "主站对点模块", "104 Server")
        + label(775, 276, "本工具", "104 Client · MMS Server")
        + label(1353, 306, "通信网关机", "MMS Client")
        + text(777, 753, "按点表映射更新模型")
        + text(65, 955, "图示本工具的接收与转发；主站侧另行判定验收", "note")
    )


def sequence():
    rows = '<rect x="68" y="282" width="278" height="382" rx="16" class="panel"/>'
    rows += text(207, 327, "RCD 同类型点序", "protocol")
    for index in range(6):
        top = 352 + index * 43
        if index == 2:
            rows += f'<rect x="82" y="{top}" width="250" height="43" rx="6" class="selected"/>'
        rows += text(207, top + 29, f"{index + 1:02}    RCD_{index + 1:03}")
    return (
        rows
        + wire("M354 480H526", "offline")
        + wire("M970 480H1168")
        + protocol(443, 449, "本机读取")
        + protocol(1070, 426, "IEC 61850 MMS", "数据报告")
        + text(208, 708, "保留原点序")
        + '<rect x="638" y="190" width="290" height="58" rx="29" class="panel"/>'
        + text(783, 228, "人工逐点触发", "device")
        + label(770, 755, "本工具", "模拟 IED · MMS Server")
        + label(1310, 755, "通信网关机", "MMS Client")
        + text(65, 978, "人工逐点操作，不自动连续发送；不建立 104 连接", "note")
    )


DIAGRAMS = [
    ("stationremotecheck", "站内远动校核", station),
    ("masterstationsimulation", "主站模拟预验收", simulation),
    ("masterstationpointmatch", "主厂站自动对点", point_match),
    ("sequenceforwarding", "顺序转发模式", sequence),
]

# Reuse each transparent raster as SVG symbols. These display rectangles keep
# hardware and labels aligned without modifying the generated bitmap files.
HARDWARE = {
    "stationremotecheck": [
        (70, 160, 370, 330, 85, 180, 330),
        (1090, 150, 410, 265, 1110, 165, 340),
        (1110, 500, 400, 405, 1140, 515, 320),
    ],
    "masterstationsimulation": [
        (35, 218, 460, 360, 65, 250, 305),
        (550, 270, 200, 270, 575, 290, 130),
        (855, 260, 230, 280, 910, 275, 150),
        (1120, 170, 390, 395, 1210, 220, 270),
        (535, 610, 335, 295, 510, 610, 280),
    ],
    "masterstationpointmatch": [
        (10, 335, 465, 445, 30, 365, 340),
        (510, 315, 545, 490, 580, 350, 390),
        (1070, 440, 455, 320, 1190, 430, 330),
    ],
    "sequenceforwarding": [
        (530, 250, 475, 465, 570, 295, 390),
        (1090, 390, 420, 310, 1180, 420, 300),
    ],
}


def hardware(name):
    parts = []
    for index, (x, y, width, height, left, top, display_width) in enumerate(HARDWARE[name]):
        scale = display_width / width
        parts.append(
            f'<clipPath id="device{index}"><rect x="{x}" y="{y}" width="{width}" height="{height}"/></clipPath>'
            f'<g transform="translate({left - x * scale:.3f} {top - y * scale:.3f}) scale({scale:.6f})">'
            f'<use href="#devices" clip-path="url(#device{index})"/></g>'
        )
    return "".join(parts)


def main():
    for name, title, overlay in DIAGRAMS:
        device_file = ASSETS / "devices" / f"{name}.png"
        encoded = base64.b64encode(device_file.read_bytes()).decode("ascii")
        svg = f"""<svg xmlns="http://www.w3.org/2000/svg" width="1536" height="1024" viewBox="0 0 1536 1024" role="img" aria-labelledby="title">
<title id="title">{title}通信示意</title>
<style>{STYLE}</style>
<defs>
<marker id="arrow" viewBox="0 0 12 12" refX="10" refY="6" markerWidth="5" markerHeight="5" orient="auto"><path d="M1 1L11 6L1 11Z" fill="var(--wire)"/></marker>
<marker id="returnarrow" viewBox="0 0 12 12" refX="10" refY="6" markerWidth="5" markerHeight="5" orient="auto"><path d="M1 1L11 6L1 11Z" fill="var(--return)"/></marker>
<image id="devices" width="1536" height="1024" href="data:image/png;base64,{encoded}"/>
</defs>
{hardware(name)}
{text(56, 116, title, "title")}
{overlay()}
</svg>
"""
        (ASSETS / "diagrams" / f"{name}.svg").write_text(svg, encoding="utf-8")
        print(f"Built {name}.svg")


if __name__ == "__main__":
    main()
