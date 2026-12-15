#!/usr/bin/env python3
"""从项目数据源生成两份面向用户的 HTML 文档（D-16）。

  功能介绍.html   ← docs/test/DELIVERY.md（交付项与状态）+ 本文件的功能说明映射表
  需求路线图.html ← docs/dev/TASKS.md（任务与状态）+ docs/dev/ROADMAP.md（里程碑）

为什么是"生成"而不是手写 HTML：
  用户要求这两份文档"有新增需要实时维护"。手写的静态文件靠记忆更新必然遗漏（D-15 教训），
  因此改为从单一事实源生成——数据源一变，重跑脚本即可；selftest.ps1 与提交门禁会检查
  "数据源变了但 HTML 没重新生成"的情况并拒绝提交。

用法：python tools/dev/gen-html-docs.py [--check]
  无参数：生成并写入两份 HTML
  --check：只比对，若 HTML 与数据源不一致则退出码 1（供提交门禁调用）
"""
import html
import os
import re
import sys

# 同目录工具：未知参数直接报错，不再静默忽略（T-266 / D-48）
import _cliargs

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DELIVERY = os.path.join(ROOT, "docs", "test", "DELIVERY.md")
TASKS = os.path.join(ROOT, "docs", "dev", "TASKS.md")
ROADMAP = os.path.join(ROOT, "docs", "dev", "ROADMAP.md")
FEATURES_HTML = os.path.join(ROOT, "功能介绍.html")
ROADMAP_HTML = os.path.join(ROOT, "需求路线图.html")

# ---- 用户视角的功能说明（展示层文案；状态从 DELIVERY.md 实时读取，不在这里写死）----
# key = DELIVERY.md 中的功能 ID；value = (分组, 一句话说明, 怎么用)
FEATURE_GROUPS = [
    ("桌面伙伴", "它待在桌面上，不挡事，也不走开", [
        ("A1", "手绘风卡通猫", "一只逐帧手绘风的卡通猫：尖耳、红围巾、奶白肚皮、上翘尾巴，会呼吸、眨眼、摇尾巴。只有灰蓝一种外观（橘/粉已按您的要求连同素材一并删除）", "—"),
        ("A3", "固定小尺寸", "宠物 73px、窗口 85×85，比原来小了 1/3；不再有大中小切换", "—"),
        ("A4", "透明悬浮", "宠物以外的区域完全透明，能看见后面的桌面", "—"),
        ("B1", "始终置顶", "宠物浮在所有窗口之上，不会被盖住", "—"),
        ("B2", "不占任务栏", "任务栏里没有它的图标，桌面干干净净", "—"),
        ("B3", "拖动", "按住左键拖到哪里就待在哪里，松手即记住", "按住宠物左键拖动"),
        ("B4", "记住位置", "下次启动还在上次的位置", "—"),
        ("B5", "开机自启", "可选：开机自动出现", "右键宠物 → 打开设置 → 开机自启"),
    ]),
    ("互动", "它会回应你", [
        ("C1", "点击有反应", "左键每点一下，它都会开心地跳三下——连点连跳，不会\"点一次就不动了\"", "左键点击宠物"),
        ("C2", "右键菜单", "打开对话 / 查看功能 / 打开设置 / 退出（单击宠物不会误弹对话）", "右键点击宠物"),
        ("T-280", "气泡贴在宠物旁边", "任务进度、到点提醒、首启引导三种气泡都独立成窗，紧贴宠物下方 4px；宠物拖到哪它跟到哪，下方放不下会自动翻到上方", "有任务或提醒时自动出现"),
        ("E1", "有情绪", "空闲 / 工作中 / 困倦 / 入睡四种状态自动切换", "有任务时看它敲键盘"),
        ("E3", "八种动画 + 小动作", "呼吸、敲键盘、打哈欠、蜷缩睡觉、被拖、庆祝、开心、疑惑；平时会眨眼、摇尾巴、抖耳朵", "静置几秒看它眨眼；点它看弹跳"),
    ]),
    ("设置", "一切都能调", [
        ("D1", "设置面板", "所有偏好集中在一个面板里", "右键宠物 → 打开设置"),
        ("D4", "行为开关", "任务通知 / 开机自启，两个开关各自独立（全屏隐藏已删除）", "设置面板 → 行为"),
        ("D5", "恢复默认", "一键回到初始状态", "设置面板 → 恢复默认"),
    ]),
    ("AI 对话", "点一下它，就能直接聊天", [
        ("T-206", "和DeskMate聊天", "旁边弹出对话卡片，可以直接打字和它说话；它回答时一个字一个字地出现，还会根据回答的内容开心或疑惑。窗口有清空 / 最小化 / 关闭三个按钮", "右键宠物 → 打开对话 → 输入 → Enter 发送；Esc 关闭"),
        ("T-913", "像微信一样的消息体验", "消息少时贴着底部，消息多了可以向上滚动翻看历史；翻到上面时点\"↓ 回到最新消息\"回来；输入框可以写多行", "鼠标滚轮上翻；Shift+Enter 换行"),
        ("T-209", "开箱即用的 AI（免费）", "默认就走免费通道，装好就能直接聊天，免费、不需要密钥；用自己的 AI 需要手动打开开关并导入配置文件", "右键宠物 → 打开对话；设置 → AI 对话接口 可更换"),
        ("T-205", "接入自己的 AI（手动开启）", "打开“使用自定义接口”开关后，把配置文件拖进设置页的虚线框、点保存，就换成自己的 AI；未开启时这块是灰的、不可用", "右键宠物 → 打开设置 → 使用自定义接口 → 拖入配置文件 → 保存"),
        ("T-212", "备用通道（默认关闭）", "额度用尽时默认只提示、不会自动切到计费接口；需要时在设置里手动打开“启用备用通道”", "设置 → 备用通道 → 启用备用通道"),
    ]),
    ("办公助手", "它是你的工作伙伴，不只是宠物", [
        ("F1", "任务进度气泡", "宠物头顶显示当前任务名和进度环", "由 WorkBuddy 任务自动驱动"),
        ("F2", "实时更新", "任务进度变化 2 秒内反映到气泡", "—"),
        ("F3", "完成通知", "任务完成时弹系统通知", "设置面板 → 任务通知 开关"),
        ("F4", "完成庆祝", "任务完成时宠物庆祝", "—"),
        ("T-204", "待办提醒", "告诉宠物“30 分钟后提醒我喝水”，到点它提醒你；重启后未到期的待办不会丢", "命令：todo-add 喝水 | +30m"),
    ]),
    ("工程", "看不见但重要的部分", [
        ("T-904", "安装包", "双击安装包就能装好，不用自己搭开发环境；卸载时不会删掉你的设置和待办", "dist\\DeskMate-Setup-<版本>.exe"),
        ("T-903", "应用图标", "任务栏托盘和程序文件显示橘猫图标，而不是 Windows 默认的空白图标", "—"),
        ("F6", "可拆卸", "任务联动是独立模块，拿掉后宠物照常工作", "—"),
        ("G1", "自动化验证", "每次交付前自动跑一遍全部检查项，不留人工测试", "DeskMate.exe --selftest"),
    ]),
    ("即将推出", "方案已出，等你评估后开工", [
        ("T-207", "用说话代替操作", "对它说“30 分钟后提醒我喝水”就会建好待办；问“我有什么任务”它会列出来", "规划中"),
        ("T-201", "飞书连接", "飞书里有新消息，宠物会提醒你；在飞书里 @机器人 也能和同一只DeskMate聊天", "规划中"),
    ]),
]
# 任务 ID（非 DELIVERY ID）到状态的映射，下面从 TASKS.md 读
TASK_STATUS = {}

CSS = """
:root{--bg:#faf8f5;--card:#fff;--ink:#2d3142;--sub:#6b7280;--line:#e8e3dc;--accent:#ef9648;--ok:#2f9e6a;--wait:#c47b1f;--plan:#6b7280}
*{box-sizing:border-box}
body{margin:0;font-family:-apple-system,"Segoe UI","PingFang SC","Microsoft YaHei",sans-serif;background:var(--bg);color:var(--ink);line-height:1.6}
.wrap{max-width:960px;margin:0 auto;padding:48px 24px 80px}
header{text-align:center;margin-bottom:40px}
header .eyebrow{color:var(--accent);font-weight:600;letter-spacing:.2em;font-size:13px}
header h1{font-size:36px;margin:8px 0 12px}
header p{color:var(--sub);margin:0;font-size:16px}
.meta{text-align:center;color:var(--sub);font-size:13px;margin-bottom:36px}
h2{font-size:20px;margin:44px 0 6px;padding-left:12px;border-left:4px solid var(--accent)}
h2 small{display:block;font-size:13px;color:var(--sub);font-weight:400;margin-top:2px}
.grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(280px,1fr));gap:14px;margin-top:16px}
.card{background:var(--card);border:1px solid var(--line);border-radius:12px;padding:16px 18px}
.card .id{font-size:11px;color:var(--sub);font-family:ui-monospace,Consolas,monospace}
.card .title{font-weight:600;font-size:15px;margin:2px 0 6px}
.card .desc{font-size:13px;color:#4b5563}
.card .how{font-size:12px;color:var(--accent);margin-top:8px}
.card .how::before{content:"▸ "}
.badge{display:inline-block;font-size:11px;padding:2px 8px;border-radius:999px;margin-left:6px;vertical-align:middle;font-weight:500}
.ok{background:#e6f6ee;color:var(--ok)}
.wait{background:#fdf1de;color:var(--wait)}
.plan{background:#f0f0f2;color:var(--plan)}
table{width:100%;border-collapse:collapse;background:var(--card);border:1px solid var(--line);border-radius:12px;overflow:hidden;font-size:14px}
th,td{padding:10px 14px;text-align:left;border-bottom:1px solid var(--line)}
th{background:#f5f1ec;font-weight:600;font-size:13px}
tr:last-child td{border-bottom:none}
.prio{font-family:ui-monospace,Consolas,monospace;font-weight:600}
.bar{height:8px;background:#eee;border-radius:4px;overflow:hidden;margin-top:6px}
.bar i{display:block;height:100%;background:var(--ok)}
.note{font-size:13px;color:var(--sub);margin-top:36px;border-top:1px solid var(--line);padding-top:16px}
a{color:var(--accent)}
"""


def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


def esc(s):
    return html.escape(s, quote=True)


def parse_delivery_status(text):
    """返回 {ID: 'ok'|'wait'}。✅ → ok；🤖 → wait。"""
    status = {}
    for m in re.finditer(r"^\|\s*([A-Z]-?\d+)\s*\|.*\|\s*([^|]*)\|\s*$", text, re.M):
        fid, st = m.group(1), m.group(2)
        if "✅" in st:
            status[fid] = "ok"
        elif "🤖" in st:
            status[fid] = "wait"
    return status


def parse_tasks(text):
    """返回任务列表 [{id,title,type,prio,layer,status,accept,dep}]（跳过表头与分隔行）。"""
    tasks = []
    for m in re.finditer(r"^\|\s*(T-\d+)\s*\|\s*([^|]*)\|\s*([^|]*)\|\s*([^|]*)\|\s*([^|]*)\|\s*([^|]*)\|\s*([^|]*)\|\s*([^|]*)\|", text, re.M):
        tasks.append({
            "id": m.group(1), "title": m.group(2).strip(), "type": m.group(3).strip(),
            "prio": m.group(4).strip(), "layer": m.group(5).strip(), "status": m.group(6).strip(),
            "accept": m.group(7).strip(), "dep": m.group(8).strip(),
        })
    return tasks


def parse_milestones(text):
    """只解析"## 三、里程碑"小节，避免误匹配优先级表（它的首列也是 **粗体**）。"""
    sec = re.search(r"^##\s*三、里程碑\s*$(.*?)(?=^##\s|\Z)", text, re.M | re.S)
    if not sec:
        return []
    ms = []
    for m in re.finditer(r"^\|\s*\*\*([^*]+)\*\*\s*\|\s*([^|]*)\|\s*([^|]*)\|", sec.group(1), re.M):
        # 去掉 markdown 链接语法 [文字](路径) → 文字
        includes = re.sub(r"\[([^\]]+)\]\([^)]+\)", r"\1", m.group(3).strip())
        ms.append((m.group(1).strip(), m.group(2).strip(), includes))
    return ms


def parse_pool(text):
    """解析"## 六、候选需求池"小节 → [(组名, [(编号, 需求, 说明, 优先级)])]。

    这是「一份文档装 100+ 条候选需求」的专用形态：它不进 TASKS.md（还没排期），
    但用户要在网页上逐条评估优先级，所以必须被渲染出来。

    三个必须防的解析坑：
      ① 小节里还有「### 参考：若只选 10 条」和「### 怎么回复我」两个**不是需求组**的
         三级标题。前者首列是排序数字、后者是代码块。判据用「表格首列是 R-\\d+」，
         而不是「在 ### 下面的所有表格」——后者会把参考表也当成需求。
      ② 组名在 ### 标题里，需求行紧跟其后，因此要按标题切块再逐块取表。
      ③ 说明列里含 `|` 的情况（如「P0/P1/P2/不做」不会出现，但「翻译/总结/改写」
         含斜杠不含竖线）——仍按标准单元格切分，不额外处理转义。
    """
    sec = re.search(r"^##\s*六、候选需求池[^\n]*\n(.*?)(?=^##\s|\Z)", text, re.M | re.S)
    if not sec:
        return []
    body = sec.group(1)
    groups = []
    # 按 ### 切块；块标题形如「### A 组｜入口与唤起（让它随手可及）」
    blocks = re.split(r"^###\s+", body, flags=re.M)
    for block in blocks[1:]:
        title = block.split("\n", 1)[0].strip()
        # 只要真正的需求组：标题以「X 组」开头。参考表/回复说明一律跳过。
        if not re.match(r"^[A-Z]\s*组", title):
            continue
        # 组名取「A 组｜入口与唤起（让它随手可及）」的中间部分
        m = re.match(r"^([A-Z])\s*组[｜|]\s*([^（(]+)", title)
        name = f"{m.group(1)} 组 · {m.group(2).strip()}" if m else title
        items = []
        for ln in block.split("\n"):
            ln = ln.strip()
            if not ln.startswith("|"):
                continue
            cells = [c.strip() for c in ln.strip("|").split("|")]
            if len(cells) < 4 or not re.match(r"^R-\d+$", cells[0]):
                continue
            items.append((cells[0], cells[1], cells[2], cells[3]))
        if items:
            groups.append((name, items))
    return groups


def prio_sort(p):
    m = re.match(r"P(\d+)", p)
    return int(m.group(1)) if m else 999


def render_features(deliv_status, task_status):
    cards = []
    for group, subtitle, items in FEATURE_GROUPS:
        rows = []
        for fid, title, desc, how in items:
            st = deliv_status.get(fid) or task_status.get(fid)
            if st == "ok":
                badge = '<span class="badge ok">可用</span>'
            elif st == "wait":
                badge = '<span class="badge wait">已实现 · 待最终验证</span>'
            else:
                badge = '<span class="badge plan">规划中</span>'
            how_html = f'<div class="how">{esc(how)}</div>' if how != "—" else ""
            rows.append(f'<div class="card"><div class="id">{esc(fid)}</div>'
                        f'<div class="title">{esc(title)}{badge}</div>'
                        f'<div class="desc">{esc(desc)}</div>{how_html}</div>')
        cards.append(f'<h2>{esc(group)}<small>{esc(subtitle)}</small></h2>'
                     f'<div class="grid">{"".join(rows)}</div>')
    return cards


def render_roadmap(tasks, milestones, pool=None):
    done = sum(1 for t in tasks if t["status"] == "已交付")
    total = len(tasks)
    pct = int(round(done / total * 100)) if total else 0

    # 里程碑：名称含"已交付"或任务表中对应任务全部已交付则视为已交付
    MILESTONE_TASKS = {
        "M0": ["T-901", "T-905", "T-906", "T-907"],
        "M1": ["T-001", "T-002", "T-003", "T-004", "T-101", "T-102", "T-103", "T-104", "T-105"],
        "M2": ["T-201", "T-202", "T-203"],
        "M3": ["T-204", "T-301"],
        "M4": ["T-303"],
    }
    done_ids = {t["id"] for t in tasks if t["status"] == "已交付"}
    ms_rows = []
    for name, goal, includes in milestones:
        code = name.split()[0] if name else ""
        related = MILESTONE_TASKS.get(code, [])
        delivered = "已交付" in name or (related and all(r in done_ids for r in related))
        tag = "ok" if delivered else "plan"
        label = "已交付" if delivered else "进行中 / 规划"
        ms_rows.append(f'<tr><td><b>{esc(name)}</b><span class="badge {tag}">{label}</span>'
                       f'<div class="how" style="margin-top:4px">{len([r for r in related if r in done_ids])}/{len(related)} 项任务已交付</div></td>'
                       f'<td>{esc(goal)}</td><td>{esc(includes)}</td></tr>')

    # 未完成任务按优先级分组
    open_tasks = [t for t in tasks if t["status"] != "已交付"]
    open_tasks.sort(key=lambda t: prio_sort(t["prio"]))
    groups = {}
    for t in open_tasks:
        groups.setdefault(t["prio"], []).append(t)

    def prio_label(p):
        n = prio_sort(p)
        if n <= 9:
            return {0: "当前版本必须完成", 1: "当前版本的增强", 2: "可选，资源允许时做"}.get(n, "当前版本")
        if n <= 99:
            return "下一年度规划"
        return "远期愿景"

    sections = []
    for prio in sorted(groups, key=prio_sort):
        rows = []
        for t in groups[prio]:
            dep = esc(t["dep"]) if t["dep"] not in ("—", "") else "无"
            blocked = ""
            if "T-201" in t["dep"]:
                blocked = '<div class="how">需要您提供飞书应用凭证</div>'
            rows.append(f'<div class="card"><div class="id">{esc(t["id"])} · {esc(t["type"])} · {esc(t["layer"])}层</div>'
                        f'<div class="title">{esc(t["title"])}<span class="badge plan">{esc(t["status"])}</span></div>'
                        f'<div class="desc">{esc(t["accept"])}</div>'
                        f'<div class="how">前置：{dep}</div>{blocked}</div>')
        sections.append(f'<h2><span class="prio">{esc(prio)}</span> {esc(prio_label(prio))}'
                        f'<small>{len(groups[prio])} 项</small></h2><div class="grid">{"".join(rows)}</div>')

    return f"""
<h2>进度<small>共 {total} 项任务，已交付 {done} 项</small></h2>
<div class="bar"><i style="width:{pct}%"></i></div>
<div class="meta" style="text-align:left;margin-top:6px">{pct}%</div>

<h2>里程碑<small>产品要走过的几个阶段</small></h2>
<table><tr><th style="width:26%">里程碑</th><th>目标</th><th>包含</th></tr>{''.join(ms_rows)}</table>

<h2 style="margin-top:44px">接下来要做什么<small>按优先级排序，数字越小越先做；P10~P99 为下一年度，P100+ 为远期愿景</small></h2>
{''.join(sections)}
{render_pool(pool)}
"""


def render_pool(groups):
    """候选需求池区块：分组卡片，每条一行，附带优先级占位。

    为什么要放在路线图页而不是单独一页：
      用户的原话是「需要别人应用你，比如需求线路图，里面可以包括这些需求」——
      他要的就是**在路线图里看到这些需求**，而不是多一个要自己去点开的文档。
      单独开一页反而多一步。

    视觉上刻意比上面的「接下来要做什么」轻一档：
      上面是**已决定要做**的，下面是**还没决定**的。如果两者长得一样，
      用户会误以为这 100 多条已经在计划里了。
    """
    if not groups:
        return ""
    total = sum(len(items) for _, items in groups)
    out = [f'<h2 style="margin-top:52px">候选需求池'
           f'<small>{total} 条 · 待您标注优先级 · 尚未排期</small></h2>',
           '<div class="note" style="margin:0 0 18px">下面这些<b>还没有进入计划</b>。'
           '它们是从竞品（Raycast / uTools / Alfred / PowerToys）与办公场景里整理出来的候选方向，'
           '等您标注优先级后才会变成正式任务。'
           '筛选标准是「常驻形态下才顺」——上面那四家都是「呼之即来」的被动入口，'
           '而我们一直在桌面上，所以照抄它们的功能清单只会做出一个更差的启动器。</div>']
    for name, items in groups:
        rows = []
        for code, title, desc, prio in items:
            badge = ('<span class="badge plan">待定</span>' if prio == "待定"
                     else f'<span class="badge wait">{esc(prio)}</span>')
            rows.append(f'<div class="card"><div class="id">{esc(code)}</div>'
                        f'<div class="title">{esc(title)}{badge}</div>'
                        f'<div class="desc">{esc(desc)}</div></div>')
        out.append(f'<h3 style="margin:26px 0 0;font-size:15px">{esc(name)}'
                   f'<small style="margin-left:8px;font-weight:400">{len(items)} 条</small></h3>'
                   f'<div class="grid">{"".join(rows)}</div>')
    out.append('<div class="note" style="margin-top:20px">怎么告诉我：可以逐条 '
               '（<code>R-001 P0</code>），也可以整组（<code>A组 全做</code>）。'
               '完整需求说明见 <a href="docs/dev/ROADMAP.md">ROADMAP.md 第六节</a>。</div>')
    return "\n".join(out)


def build_features_html(deliv_status, task_status):
    body = "".join(render_features(deliv_status, task_status))
    return f"""<!DOCTYPE html>
<html lang="zh-CN"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>DeskMate · 功能介绍</title>
<style>{CSS}</style></head>
<body><div class="wrap">
<header><div class="eyebrow">SPIRIT PET</div><h1>DeskMate能做什么</h1>
<p>一只住在桌面上的办公助手 —— 陪着你，也帮着你</p></header>
<div class="meta">本页由项目交付清单自动生成 · 状态以代码为准</div>
{body}
<div class="note">说明：<span class="badge ok">可用</span> 表示已通过自动化验证；
<span class="badge wait">已实现 · 待最终验证</span> 表示功能已实现，但有一项验证需要在您的电脑上手动跑一次脚本；
<span class="badge plan">规划中</span> 表示尚未开始。想了解接下来会做什么，请打开 <a href="需求路线图.html">需求路线图</a>。</div>
</div></body></html>
"""


def build_roadmap_html(tasks, milestones, pool=None):
    body = render_roadmap(tasks, milestones, pool)
    return f"""<!DOCTYPE html>
<html lang="zh-CN"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>DeskMate · 需求路线图</title>
<style>{CSS}</style></head>
<body><div class="wrap">
<header><div class="eyebrow">SPIRIT PET</div><h1>接下来会做什么</h1>
<p>按优先级排列的需求清单 —— 哪些马上做、哪些在等您拍板</p></header>
<div class="meta">本页由任务表与路线图自动生成</div>
{body}
<div class="note">优先级规则：P0 = 当前版本必须完成；P1 = 当前版本的增强；P2 = 可选；P10+ = 下一年度。
想知道现在能做什么，请打开 <a href="功能介绍.html">功能介绍</a>。</div>
</div></body></html>
"""


def main():
    # 只支持 --check 一个开关；其余一律报错（T-266 / D-48）
    bad = _cliargs.reject_unknown(sys.argv, allow_flags=("--check",),
                                 script_name="gen-html-docs.py",
                                 max_positional=0)
    if bad:
        return bad
    check_only = "--check" in sys.argv
    deliv_status = parse_delivery_status(read(DELIVERY))
    tasks = parse_tasks(read(TASKS))
    task_status = {t["id"]: ("ok" if t["status"] == "已交付" else "plan") for t in tasks}
    milestones = parse_milestones(read(ROADMAP))
    pool = parse_pool(read(ROADMAP))

    outputs = {
        FEATURES_HTML: build_features_html(deliv_status, task_status),
        ROADMAP_HTML: build_roadmap_html(tasks, milestones, pool),
    }
    if check_only:
        stale = [p for p, content in outputs.items() if not os.path.isfile(p) or read(p) != content]
        if stale:
            print("❌ HTML 文档与数据源不一致，需重新生成：")
            for p in stale:
                print(f"   - {os.path.relpath(p, ROOT)}")
            print("   执行：python tools/dev/gen-html-docs.py")
            return 1
        print("✅ HTML 文档与数据源一致")
        return 0
    for p, content in outputs.items():
        with open(p, "w", encoding="utf-8", newline="\n") as f:
            f.write(content)
        print(f"✅ 生成 {os.path.relpath(p, ROOT)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
