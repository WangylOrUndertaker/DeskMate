# -*- coding: utf-8 -*-
"""研发流程可视化生成器（D-91 / T-974）——流程唯一事实源 + SVG 派生产物。

为什么脚本生成：手工画的流程图会随流程演进而腐化（与项目"派生只读"原则一致，
铁律 17）。流程定义（阶段/节点/门禁/分支/角色）只在本脚本维护一份，改流程后
重跑即得最新图。产物是 SVG（总览 + 7 张阶段子图）+ 一个 HTML 索引页。

用法：
    python tools/dev/gen-flowchart.py            # 生成到 docs/design/flowchart/
    python tools/dev/gen-flowchart.py --check    # 只校验产物是否与定义一致（不写）

内容骨架以本项目真实研发流程为准：WORKFLOW 七阶段 + D-89 测试分层 +
D-71 交付即推送 + 门禁（pre-commit/CI/推送前）+ 发布 + 运维。
按常见研发全过程补全为七段：需求 / 设计 / 开发 / 测试 / 校验 / 发布上线 / 运维。

图形规范（统一）：
  · 阶段/动作 = 圆角矩形；门禁/判定 = 菱形；产物 = 平行四边形；角色 = 泳道标签。
  · 流程方向自上而下（子图）/ 自左而右（总览）。
  · 通过 = 绿实线；退回 = 橙虚线；阻塞 = 红虚线。
  · 节点文字 ≤ 12 字，布局分层网格，避免交叉。

零第三方依赖：手写 SVG（与项目脚本零依赖原则一致）。
"""
from __future__ import print_function

import argparse
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
# 产物放项目根目录（用户要求"放在根目录上面，后期好看"）。
OUT_DIR = os.path.join(ROOT, "流程图")

# ---- 配色（与 UI 规范暖色系一致，但流程图独立可读）----
C_STAGE = "#E8833A"     # 阶段主色（品牌橙）
C_STAGE_BG = "#FBEADE"
C_GATE = "#8A6427"      # 门禁（警告棕）
C_GATE_BG = "#FBF1DE"
C_ART = "#5A6472"       # 产物（信息灰）
C_ART_BG = "#F2F0EC"
C_PASS = "#4B7C55"      # 通过绿
C_RETURN = "#C98A2B"    # 退回橙
C_BLOCK = "#A9443F"     # 阻塞红
C_TEXT = "#3A3630"
C_SUB = "#6E675E"
C_LINE = "#C9C2B6"
C_BG = "#FFFFFF"

FONT = "Segoe UI, Microsoft YaHei, sans-serif"


# ============================================================
# 流程定义（唯一事实源）
# ============================================================
# 每个阶段：id, 名称, 角色, 输入, 输出, 动作节点列表, 门禁(判定), 准出条件,
#           退回目标, 阻塞条件。
# 总览图按此七阶段横向排列；子图细化每阶段。

STAGES = [
    {
        "id": "req", "name": "需求", "role": "用户 + AI",
        "input": "用户一句话诉求", "output": "需求单 + TASKS 条目",
        "steps": ["接收诉求", "整理需求单", "登记 TASKS"],
        "gate": "需求单五类齐全？",
        "gate_summary": "五类信息+四问",
        "gate_detail": "背景/目标/验收/边界/风险",
        "exit": "验收可自动化 + 四问答全",
        "return_to": "补全需求单",
        "block": "诉求不清 → 待您处理",
    },
    {
        "id": "design", "name": "设计", "role": "AI",
        "input": "需求单", "output": "Plan + 评审结论",
        "steps": ["写 Plan", "独立评估", "登记 DIRECTIVES"],
        "gate": "评审通过？",
        "gate_summary": "完整性/风险/副作用",
        "gate_detail": "完整性/风险/副作用",
        "exit": "方案冻结 + 接口契约",
        "return_to": "修订 Plan",
        "block": "重大分叉 → 用户拍板",
    },
    {
        "id": "dev", "name": "开发", "role": "AI",
        "input": "Plan + 分支", "output": "代码 + 文档同步",
        "steps": ["建 feature 分支", "编码", "能力注册为工具", "同步关联文档", "四项文档规则同步"],
        "gate": "编译 + 分层依赖？",
        "gate_summary": "build+check-deps",
        "gate_detail": "build.ps1 + check-deps",
        "exit": "编译通过 + 依赖合规 + 文档四项已查",
        "return_to": "修复代码",
        "block": "环境缺失 → 阻塞",
    },
    {
        "id": "test", "name": "测试", "role": "AI",
        "input": "代码改动", "output": "自测+测试报告",
        "steps": ["plan-tests 推导", "selftest 分层", "unit + e2e", "外部真链路验证"],
        "gate": "必跑集全 PASS？",
        "gate_summary": "A恒跑·B触发·E1~E78",
        "gate_detail": "A核心恒跑·B触发·串行区全量·verify脚本·E59工具worker线程·E60存储收口·E61改路径迁移·E62迁移后台线程·E63文案key化·E64多格式渲染+菜单滚动·E65站点读搜增强·E66站点模板规则文档·E67对话列表性能·E68对话页体验(提示非常驻/更多搜索/页内搜索/keepAlive)·E69工具循环20轮上限·E70多会话管理·E71对话附件与时间角标（拖放粘贴/图片10张/read_file分段）",
        "exit": "退出码0+指纹一致",
        "return_to": "修复缺陷",
        "block": "环境拦截→🤖标注",
    },
    {
        "id": "verify", "name": "校验", "role": "AI + 门禁",
        "input": "暂存区改动", "output": "门禁全绿",
        "steps": ["pre-commit 门禁", "文档四规则门禁", "CI 静态门禁", "推送前门禁"],
        "gate": "全部门禁通过？",
        "gate_summary": "15项门禁+S1~S9",
        "gate_detail": "依赖·文档·UI·能力·工具覆盖·结果流向·分类·网络闸门·站点无关·隐私零入库·能力路由·搜索语义·存储收口·文案key化·命令表·四规则·台账分片S1~S9·SSRF逐跳闸门E72·命令通道鉴权E73·版本单源·决策队列R4·设置页行式R12·设置页改版E74",
        "exit": "任务卡+证据指纹一致+四项逐项已报",
        "return_to": "补齐文档/证据",
        "block": "门禁红→拒绝提交",
    },
    {
        "id": "release", "name": "发布上线", "role": "AI",
        "input": "main 合并", "output": "远端同步+安装包",
        "steps": ["deliver-task 自动回写数字", "完成即归档+索引化", "合并 main", "自动推送 GitHub", "按需打安装包"],
        "gate": "远端内容一致？",
        "gate_summary": "推送后自检 API",
        "gate_detail": "推送后自检查 API",
        "exit": "远端=本地·只剩main",
        "return_to": "补推/修历史",
        "block": "网络断→待补推",
    },
    {
        "id": "ops", "name": "运维", "role": "AI + 用户",
        "input": "线上运行", "output": "日志 + 缺陷跟进",
        "steps": ["滚动日志", "崩溃取证", "待办跟进"],
        "gate": "有新缺陷？",
        "gate_summary": "日志/dump/反馈",
        "gate_detail": "日志/minidump/用户反馈",
        "exit": "缺陷登记 TASKS",
        "return_to": "回到需求阶段",
        "block": "严重故障 → 热修分支",
    },
]


# ============================================================
# SVG 基础绘制
# ============================================================

def esc(s):
    return (s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;"))


def est_width(s, size):
    """估算文本像素宽：CJK/全角≈字号，ASCII≈0.62 字号（用于换行与防溢出）。"""
    return sum(size if ord(c) > 0x2E7F else size * 0.62 for c in s)


def wrap_detail(s, max_w, size):
    """长门禁明细按分隔符（·/（）等）贪心换行，单行不超 max_w；无分隔符的超长串硬切。
    总览/子图共用，杜绝单行超长横向溢出叠字（T-1006 修）。"""
    import re as _re
    tokens = _re.split(r"(?<=[·/（）()])", s)
    lines, cur = [], ""
    for tok in tokens:
        if not tok:
            continue
        if cur and est_width(cur + tok, size) > max_w:
            lines.append(cur)
            cur = tok
        else:
            cur += tok
        while est_width(cur, size) > max_w:
            cut = len(cur)
            while cut > 1 and est_width(cur[:cut], size) > max_w:
                cut -= 1
            lines.append(cur[:cut])
            cur = cur[cut:]
    if cur:
        lines.append(cur)
    return lines or [""]


def text(x, y, s, size=13, color=C_TEXT, weight="normal", anchor="middle"):
    return (f'<text x="{x}" y="{y}" font-family="{FONT}" font-size="{size}" '
            f'fill="{color}" font-weight="{weight}" text-anchor="{anchor}">{esc(s)}</text>')


def rounded_rect(x, y, w, h, fill, stroke, label, sub=None, r=10):
    out = [f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{r}" '
           f'fill="{fill}" stroke="{stroke}" stroke-width="1.5"/>']
    # T-1006：label/sub 超宽自动换行，杜绝横向溢出叠字
    ll = wrap_detail(label, w - 16, 14)
    sl = wrap_detail(sub, w - 16, 11) if sub else []
    total = len(ll) * 16 + (len(sl) * 14 + 4 if sl else 0)
    y0 = y + h / 2 - total / 2 + 12
    for i, ln in enumerate(ll):
        out.append(text(x + w / 2, y0 + i * 16, ln, 14, C_TEXT, "600"))
    ys = y0 + len(ll) * 16 + 2
    for i, ln in enumerate(sl):
        out.append(text(x + w / 2, ys + i * 14, ln, 11, C_SUB))
    return "".join(out)


def diamond(cx, cy, w, h, fill, stroke, label):
    pts = f"{cx},{cy - h / 2} {cx + w / 2},{cy} {cx},{cy + h / 2} {cx - w / 2},{cy}"
    out = [f'<polygon points="{pts}" fill="{fill}" stroke="{stroke}" stroke-width="1.5"/>']
    lines = wrap_detail(label, w * 0.62, 12)
    y0 = cy + 4 - (len(lines) - 1) * 7
    for i, ln in enumerate(lines):
        out.append(text(cx, y0 + i * 14, ln, 12, C_TEXT, "600"))
    return "".join(out)


def parallelogram(x, y, w, h, fill, stroke, label):
    skew = 14
    pts = (f"{x + skew},{y} {x + w},{y} {x + w - skew},{y + h} {x},{y + h}")
    out = [f'<polygon points="{pts}" fill="{fill}" stroke="{stroke}" stroke-width="1.2"/>']
    lines = wrap_detail(label, w - 34, 12)
    y0 = y + h / 2 + 4 - (len(lines) - 1) * 7
    for i, ln in enumerate(lines):
        out.append(text(x + w / 2, y0 + i * 14, ln, 12, C_TEXT))
    return "".join(out)


def arrow(x1, y1, x2, y2, color=C_LINE, dashed=False, label=None, marker="arrow"):
    dash = ' stroke-dasharray="6,4"' if dashed else ""
    out = [f'<line x1="{x1}" y1="{y1}" x2="{x2}" y2="{y2}" stroke="{color}" '
           f'stroke-width="2"{dash} marker-end="url(#{marker})"/>']
    if label:
        mx, my = (x1 + x2) / 2, (y1 + y2) / 2
        out.append(f'<rect x="{mx - 22}" y="{my - 11}" width="44" height="18" rx="4" fill="{C_BG}" opacity="0.9"/>')
        out.append(text(mx, my + 3, label, 11, color, "600"))
    return "".join(out)


def defs():
    def mk(mid, color):
        return (f'<marker id="{mid}" markerWidth="10" markerHeight="10" refX="8" refY="3" '
                f'orient="auto" markerUnits="strokeWidth">'
                f'<path d="M0,0 L8,3 L0,6 Z" fill="{color}"/></marker>')
    return ("<defs>" + mk("arrow", C_LINE) + mk("arrowPass", C_PASS)
            + mk("arrowReturn", C_RETURN) + mk("arrowBlock", C_BLOCK) + "</defs>")


def svg_wrap(w, h, body, title):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" '
            f'viewBox="0 0 {w} {h}">'
            f'<rect width="{w}" height="{h}" fill="{C_BG}"/>'
            f'{defs()}'
            f'{text(w / 2, 34, title, 20, C_TEXT, "700")}'
            f'{body}</svg>')


# ============================================================
# 总览图：七阶段横向 + 每阶段门禁 + 通过/退回/阻塞
# ============================================================

def gen_overview():
    col_w, gap = 200, 28
    left, top = 70, 120
    n = len(STAGES)
    w = left * 2 + n * col_w + (n - 1) * gap
    h = 660
    body = []

    body.append(text(24, top + 20, "角色", 12, C_SUB, "600", "start"))
    body.append(text(w / 2, 58, "总览只列门禁摘要；完整门禁明细见各阶段子图（stage-*.svg）", 12, C_SUB))
    for i, st in enumerate(STAGES):
        x = left + i * (col_w + gap)
        cx = x + col_w / 2
        # 输入产物（阶段框上方）
        body.append(parallelogram(x + 20, top - 46, col_w - 40, 32, C_ART_BG, C_ART, st["input"]))
        body.append(arrow(cx, top - 14, cx, top, C_LINE))
        # 阶段框
        body.append(rounded_rect(x, top, col_w, 64, C_STAGE_BG, C_STAGE,
                                 f"{i + 1} {st['name']}", st["role"]))
        # 门禁菱形
        gy = top + 150
        body.append(diamond(cx, gy, 150, 76, C_GATE_BG, C_GATE, st["gate"]))
        # T-1006：总览只放短摘要（gate_summary），按列宽换行防溢出叠字；长明细见子图
        summ = st.get("gate_summary") or st["gate_detail"]
        for li, ln in enumerate(wrap_detail(summ, col_w - 12, 10)):
            body.append(text(cx, gy + 52 + li * 13, ln, 10, C_SUB))
        body.append(arrow(cx, top + 64, cx, gy - 38, C_LINE))
        # 准出
        ey = top + 250
        body.append(rounded_rect(x + 5, ey, col_w - 10, 50, C_ART_BG, C_ART,
                                 "准出", st["exit"], r=8))
        body.append(arrow(cx, gy + 38, cx, ey, C_PASS, False, "通过", "arrowPass"))
        # 输出产物
        oy = ey + 60
        body.append(parallelogram(x + 20, oy, col_w - 40, 32, C_ART_BG, C_ART, st["output"]))
        body.append(arrow(cx, ey + 50, cx, oy, C_PASS, False, None, "arrowPass"))
        # 阻塞（输出下方）
        by = oy + 44
        body.append(rounded_rect(x + 10, by, col_w - 20, 44, "#FBEAE9", C_BLOCK,
                                 "阻塞", st["block"], r=8))
        body.append(arrow(cx, oy + 32, cx, by, C_BLOCK, True, None, "arrowBlock"))
        # 退回（左侧虚线回阶段框）
        body.append(arrow(x + 6, ey + 25, x + 6, top + 32, C_RETURN, True, None, "arrowReturn"))
        body.append(text(x + 10, top + 100, "退回", 10, C_RETURN, "600", "start"))
        # 阶段间主流程（准出 → 下一阶段准出）
        if i < n - 1:
            nx = left + (i + 1) * (col_w + gap)
            body.append(arrow(x + col_w - 5, ey + 25, nx + 5, ey + 25, C_PASS, False, None, "arrowPass"))

    # 运维回流到需求：走所有框下方 + 最左侧外沿，避免交叉
    loop_y = by + 44 + 30
    last_cx = left + (n - 1) * (col_w + gap) + col_w / 2
    first_cx = left + col_w / 2
    outer_x = 24
    body.append(f'<path d="M {last_cx} {by + 44} L {last_cx} {loop_y} L {outer_x} {loop_y} '
                f'L {outer_x} {top + 32} L {left} {top + 32}" fill="none" stroke="{C_RETURN}" '
                f'stroke-width="2" stroke-dasharray="6,4" marker-end="url(#arrowReturn)"/>')
    body.append(text(w / 2, loop_y + 20, "运维发现新缺陷 → 回到需求（持续迭代）", 12, C_RETURN, "600"))

    # 图例
    ly = h - 30
    body.append(text(left, ly, "图例：", 12, C_TEXT, "600", "start"))
    body.append(f'<line x1="{left + 50}" y1="{ly - 4}" x2="{left + 90}" y2="{ly - 4}" stroke="{C_PASS}" stroke-width="2" marker-end="url(#arrowPass)"/>')
    body.append(text(left + 120, ly, "通过", 12, C_PASS, "normal", "start"))
    body.append(f'<line x1="{left + 160}" y1="{ly - 4}" x2="{left + 200}" y2="{ly - 4}" stroke="{C_RETURN}" stroke-width="2" stroke-dasharray="6,4" marker-end="url(#arrowReturn)"/>')
    body.append(text(left + 230, ly, "退回", 12, C_RETURN, "normal", "start"))
    body.append(f'<line x1="{left + 270}" y1="{ly - 4}" x2="{left + 310}" y2="{ly - 4}" stroke="{C_BLOCK}" stroke-width="2" stroke-dasharray="6,4" marker-end="url(#arrowBlock)"/>')
    body.append(text(left + 340, ly, "阻塞", 12, C_BLOCK, "normal", "start"))
    body.append(diamond(left + 430, ly - 4, 30, 20, C_GATE_BG, C_GATE, ""))
    body.append(text(left + 470, ly, "门禁/判定", 12, C_TEXT, "normal", "start"))
    body.append(parallelogram(left + 560, ly - 14, 60, 20, C_ART_BG, C_ART, ""))
    body.append(text(left + 640, ly, "输入/输出产物", 12, C_TEXT, "normal", "start"))

    return svg_wrap(w, h, "".join(body), "DeskMate 研发全流程总览（七阶段 · 质量卡点 · 门禁）")


# ============================================================
# 阶段子图：纵向 输入→动作→门禁→(通过/退回/阻塞)→输出
# ============================================================

def gen_stage(st, idx):
    w = 640
    cx = 300
    body = []
    body.append(text(cx, 64, f"角色：{st['role']}", 13, C_SUB, "600"))
    body.append(parallelogram(cx - 130, 84, 260, 40, C_ART_BG, C_ART, f"输入：{st['input']}"))
    # 动作步骤（纵向，固定步距；T-1006 动作文字超宽自动换行）
    step_y0, step_h, step_gap = 160, 44, 24
    ys = []
    for i, s in enumerate(st["steps"]):
        y = step_y0 + i * (step_h + step_gap)
        ys.append(y)
        lines = wrap_detail(s, 200, 13)
        if len(lines) == 1:
            body.append(rounded_rect(cx - 110, y, 220, step_h, C_STAGE_BG, C_STAGE, s, r=8))
        else:
            body.append(f'<rect x="{cx - 110}" y="{y}" width="220" height="{step_h}" rx="8" '
                        f'fill="{C_STAGE_BG}" stroke="{C_STAGE}" stroke-width="1.5"/>')
            y0 = y + step_h / 2 - (len(lines) - 1) * 8 + 4
            for li, ln in enumerate(lines):
                body.append(text(cx, y0 + li * 16, ln, 12, C_TEXT, "600"))
    # 输入→第一步
    body.append(arrow(cx, 124, cx, step_y0, C_LINE))
    # 步间
    for i in range(len(ys) - 1):
        body.append(arrow(cx, ys[i] + step_h, cx, ys[i + 1], C_LINE))
    last_y = ys[-1] + step_h
    # 门禁
    gy = last_y + 70
    body.append(arrow(cx, last_y, cx, gy - 42, C_LINE))
    body.append(diamond(cx, gy, 230, 84, C_GATE_BG, C_GATE, st["gate"]))
    # T-1006：长门禁明细按列宽自动换行（多行居中），不再单行溢出
    detail_lines = wrap_detail(st["gate_detail"], 560, 11)
    for li, ln in enumerate(detail_lines):
        body.append(text(cx, gy + 56 + li * 15, ln, 11, C_SUB))
    detail_h = len(detail_lines) * 15
    # 通过 → 准出 → 输出（随明细行数下移，避免叠字）
    py = gy + 56 + detail_h + 24
    body.append(arrow(cx, gy + 42, cx, py, C_PASS, False, "通过", "arrowPass"))
    body.append(rounded_rect(cx - 140, py, 280, 46, C_ART_BG, C_ART, "准出", st["exit"], r=8))
    oy = py + 76
    body.append(arrow(cx, py + 46, cx, oy, C_PASS, False, None, "arrowPass"))
    body.append(parallelogram(cx - 130, oy, 260, 40, C_ART_BG, C_ART, f"输出：{st['output']}"))
    # 退回（右侧虚线回第一步）
    rx = cx + 200
    body.append(f'<path d="M {cx + 115} {gy} L {rx} {gy} L {rx} {ys[0] + 22} L {cx + 110} {ys[0] + 22}" '
                f'fill="none" stroke="{C_RETURN}" stroke-width="2" stroke-dasharray="6,4" '
                f'marker-end="url(#arrowReturn)"/>')
    body.append(text(rx, gy - 40, "退回：" + st["return_to"], 11, C_RETURN, "600"))
    # 阻塞（左侧红）
    lx = cx - 210
    body.append(arrow(cx - 115, gy, lx + 90, gy, C_BLOCK, True, None, "arrowBlock"))
    body.append(rounded_rect(lx - 90, gy - 22, 180, 44, "#FBEAE9", C_BLOCK, "阻塞", st["block"], r=8))

    h = max(760, oy + 40 + 50)
    title = f"阶段 {idx + 1}：{st['name']}（准入 → 动作 → 门禁 → 准出）"
    return svg_wrap(w, h, "".join(body), title)


# ============================================================
# HTML 索引
# ============================================================

def gen_index(files):
    cards = []
    for fn, title in files:
        with open(os.path.join(OUT_DIR, fn), encoding="utf-8") as f:
            svg = f.read()
        cards.append(f'<section><h2>{esc(title)}</h2><div class="fig">{svg}</div></section>')
    html = f"""<!DOCTYPE html>
<html lang="zh"><head><meta charset="utf-8">
<title>DeskMate 研发流程图</title>
<style>
 body{{font-family:{FONT};background:#F5F3EF;color:#3A3630;margin:0;padding:24px;}}
 h1{{font-size:24px;}} h2{{font-size:18px;margin:32px 0 12px;}}
 .fig{{background:#fff;border:1px solid #E4DFD6;border-radius:12px;padding:16px;overflow-x:auto;}}
 .fig svg{{max-width:100%;height:auto;}}
 .note{{color:#6E675E;font-size:13px;}}
</style></head><body>
<h1>DeskMate 研发全流程图</h1>
<p class="note">由 tools/dev/gen-flowchart.py 生成（流程唯一事实源在脚本内）。
改流程后重跑脚本即得最新图。通过=绿实线 / 退回=橙虚线 / 阻塞=红虚线 / 菱形=门禁。</p>
{''.join(cards)}
</body></html>"""
    return html


def main():
    ap = argparse.ArgumentParser(description="研发流程可视化生成器（D-91）")
    ap.add_argument("--check", action="store_true", help="只校验产物与定义一致，不写")
    args = ap.parse_args()

    os.makedirs(OUT_DIR, exist_ok=True)
    products = [("overview.svg", "全流程总览")]
    body_map = {"overview.svg": gen_overview()}
    for i, st in enumerate(STAGES):
        fn = f"stage-{i + 1}-{st['id']}.svg"
        products.append((fn, f"阶段 {i + 1}：{st['name']}"))
        body_map[fn] = gen_stage(st, i)

    if args.check:
        bad = []
        for fn, _ in products:
            p = os.path.join(OUT_DIR, fn)
            if not os.path.isfile(p):
                bad.append(f"缺产物 {fn}")
            else:
                with open(p, encoding="utf-8") as f:
                    if f.read() != body_map[fn]:
                        bad.append(f"产物过期 {fn}（重跑 gen-flowchart.py）")
        idx = os.path.join(OUT_DIR, "index.html")
        if not os.path.isfile(idx):
            bad.append("缺 index.html")
        if bad:
            print("❌ 流程图产物与定义不一致：")
            for b in bad:
                print("   - " + b)
            return 1
        print("✅ 流程图产物与定义一致")
        return 0

    for fn, _ in products:
        with open(os.path.join(OUT_DIR, fn), "w", encoding="utf-8") as f:
            f.write(body_map[fn])
    with open(os.path.join(OUT_DIR, "index.html"), "w", encoding="utf-8") as f:
        f.write(gen_index(products))
    print(f"✅ 生成 {len(products)} 张 SVG + index.html → {os.path.relpath(OUT_DIR, ROOT)}")
    print("   查看：流程图/index.html（项目根目录）")
    return 0


if __name__ == "__main__":
    sys.exit(main())
