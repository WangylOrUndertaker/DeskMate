#!/usr/bin/env python3
"""UI 设计规范门禁：把 docs/design/UI-DESIGN-SPEC.md 的 R1~R8 变成物理约束（T-256）。

背景（为什么必须做成脚本）
--------------------------
用户 2026-12-13："以后这种门禁不需要我来说，对于我说的规则，你自动做了就行"。
规范 v1.0 落地时 R1/R3/R6 靠一次性人工改造清零（27→0 / 7→0 / 5→0），
但**没有任何脚本守着不回退**——这正是本项目已经栽过两次的模式（D-15 / D-27）：
规则写进文档、实际没人对照，下一轮必散。

设计原则（与铁律 18 一致）
--------------------------
1. **零例外清单**。不用文件白名单、不用"这几处算合法"的说明。
   理由：例外清单会腐化——今天 4 处，三个月后 15 处，且没人记得第 5 处何时加的。
   确需豁免时必须在**同一行**写 `// ui-spec-allow R<n>: <理由>`，
   豁免因此在代码里可见、可 grep、可审计，而不是藏在脚本里。
2. **判据要问"能不能推导"，不是"是不是数字"**。
   `radius: 3` 是魔数，`radius: width / 2` 是圆——后者表达意图，前者只能靠猜。
   所以 R6 允许表达式，只禁裸字面量。
3. **规则本身也要能被检验**。R5（按钮四态 + 聚焦环）无法纯静态判定"看起来对不对"，
   但它可以判定**结构是否齐全**（新增了 `isPetButton` 的角色定义）。做不到的项
   必须如实标为"靠截图"，不能假装门禁覆盖了。

检查项
------
  R1  QML 内不得出现色值字面量（`"#RRGGBB"` / `"#AARRGGBB"`），除 ThemeTokens.qml
  R2  不得出现 `font.pixelSize: <数字>`
  R3  不得直接使用 Qt 原生 `Button {`（封装层自身除外，见 WRAPPER_FILES）
  R4  每个可点击/可拖动元素必须有 cursorShape（MouseArea / 按钮封装）
  R6  不得出现 `radius: <数字>`（`width / 2` 之类推导式放行）
  R7  字号必须来自规范的 5 级字阶（与 R2 同源，这里额外校验令牌白名单）
  R8  QML 不得有网络/文件 IO（铁律 4「QML 零业务逻辑」的可判定子集）

用法：python tools/dev/check-ui-spec.py [项目根目录]
退出码：0 = 通过；1 = 违规；2 = 无法校验（文件缺失）。
"""
import os
import re
import sys

# 同目录工具：未知参数直接报错，不再静默当路径用（T-266 / D-48）
import _cliargs
sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "lib"))
from repokit import read

# ---------- 规范事实源（改规范时必须同步改这里） ----------

# 规范 §3 的 5 级字阶 + T-216 阶段的历史令牌（同值不同名，视作合法：
# 它们的存在是为了让旧界面零改动迁移，值本身在字阶内）。
FONT_TOKENS_SPEC = {
    "fontMicro": 10, "fontCaptionSpec": 11, "fontBodySpec": 13,
    "fontSectionSpec": 14, "fontPageTitleSpec": 19,
}
FONT_TOKENS_LEGACY = {
    "fontCaption": 11, "fontBody": 13, "fontTitle": 15,
    "fontHint": 11, "fontOption": 13, "fontSection": 14, "fontPageTitle": 19,
}
LEGAL_FONT_VALUES = set(FONT_TOKENS_SPEC.values()) | set(FONT_TOKENS_LEGACY.values())

# 规范 §4 的 4 个圆角令牌（值必须与 ThemeTokens 一致）
RADIUS_TOKENS = {"radiusWindow": 12, "radiusCardSpec": 10,
                 "radiusControlSpec": 8, "radiusPillSpec": 999,
                 # T-216 阶段的旧令牌，仍在 FormField / 卡片里使用
                 "radiusSmall": 6, "radiusMedium": 10, "radiusLarge": 16}

# 允许 import 的模块（规范 §10.0）。部署目录实测只有这四个。
ALLOWED_IMPORTS = {"QtQuick", "QtQuick.Window", "QtQuick.Layouts", "QtQuick.Controls"}
FORBIDDEN_IMPORTS = {
    "QtQuick.Shapes": "未部署（build-ninja/bin/QtQuick/ 下没有）→ 组件整个加载失败",
    "QtGraphicalEffects": "未部署（安装包瘦身白名单）→ 模糊阴影不可用，用硬投影",
    "QtQuick.Dialogs": "会拉进 Qt5Widgets（+5.5MB），项目已弃用",
    "Qt.labs.platform": "开发目录没有 → 整个 ChatPanel 加载失败",
    "QtQuick3D": "T-215 图片化后已删",
}

# 封装层：这些文件里的 `Button {` / `CheckBox {` 是正确用法（它们就是封装）
WRAPPER_FILES = {"PrimaryButton.qml", "SecondaryButton.qml",
                 "ToggleSwitch.qml", "FormField.qml"}

# T-936：豁免必须带 ≥6 字理由（铁律 20）。原正则只匹配规则号，
# 写 `// ui-spec-allow R1`（无理由）也放行——与「没有门禁」无异。
ALLOW_RE = re.compile(r"//\s*ui-spec-allow\s+(R\d+)\s*[:：]\s*\S.{5,}")


def has_allow(lines, idx, rule):
    """第 idx 行（0 基）或其上一行是否有针对该规则的豁免标注。

    允许写在上一行是刻意的：有些语句太长，行尾放不下注释。
    但**不允许**跨多行/跨区块的豁免——豁免必须紧贴被豁免的那一行，
    否则它就成了"整段免检"，那和关闭规则没有区别。
    """
    for probe in (idx, idx - 1):
        if 0 <= probe < len(lines) and rule in ALLOW_RE.findall(lines[probe]):
            return True
    return False


def strip_qml_comment(line):
    """去掉行尾 `//` 注释（不处理块注释与字符串内的 //，本项目 QML 无此用法）。"""
    i = line.find("//")
    return line if i < 0 else line[:i]


# ---------- 各项检查 ----------

def check_imports(path, lines, errors):
    """规范 §10.0：只允许四个已部署模块，禁用模块必须点名报错。"""
    for i, line in enumerate(lines):
        m = re.match(r"\s*import\s+([\w.]+)", line)
        if not m:
            continue
        mod = m.group(1)
        if mod in FORBIDDEN_IMPORTS:
            if has_allow(lines, i, "R8"):
                continue
            errors.append(
                f"{path}:{i+1} 引入了未部署的模块 {mod} —— {FORBIDDEN_IMPORTS[mod]}")
        elif mod not in ALLOWED_IMPORTS:
            errors.append(
                f"{path}:{i+1} 引入了未在规范 §10.0 登记的模块 {mod}"
                f"（需先核实 build-ninja/bin/QtQuick/ 下是否真的部署了它）")


# D-112：文案 key `tr.id("#000001")` 与色值字面量 `"#RRGGBB"` 同形，
# 但它是文案表索引、不是颜色。R1 扫描前先摘掉 tr.id(...) 的实参，
# 避免把 key 误报成硬编码色值（只摘 tr.id 的，不摘普通字符串）。
_TEXT_KEY_CALL_RE = re.compile(r"\btr\.id\(\s*\"[^\"]*\"\s*\)")


def _strip_text_keys(line):
    return _TEXT_KEY_CALL_RE.sub('tr.id("")', line)


def check_r1_colors(path, lines, errors):
    """R1：不得出现色值字面量（文案 key `tr.id("#000001")` 除外）。"""
    pat = re.compile(r'"[#][0-9a-fA-F]{3,8}"')
    for i, line in enumerate(lines):
        body = _strip_text_keys(strip_qml_comment(line))
        if pat.search(body) and not has_allow(lines, i, "R1"):
            errors.append(
                f"{path}:{i+1} R1 硬编码色值 {pat.search(body).group(0)}"
                f" —— 加进 ThemeTokens.qml 并用令牌")


def check_r2_fontsize(path, lines, errors):
    """R2/R7：不得写死字号；引用的令牌必须落在规范字阶内。"""
    numeric = re.compile(r"font\.pixelSize\s*:\s*-?\d")
    token = re.compile(r"font\.pixelSize\s*:\s*theme\.(\w+)")
    for i, line in enumerate(lines):
        body = strip_qml_comment(line)
        if numeric.search(body) and not has_allow(lines, i, "R2"):
            errors.append(
                f"{path}:{i+1} R2 硬编码字号 {body.strip()[:60]}"
                f" —— 用 theme.fontXxx 令牌")
        m = token.search(body)
        if m:
            name = m.group(1)
            if name not in FONT_TOKENS_SPEC and name not in FONT_TOKENS_LEGACY:
                errors.append(
                    f"{path}:{i+1} R7 字号令牌 theme.{name} 不在规范 §3 的 5 级字阶里"
                    f" —— 可用的：{'/'.join(sorted(FONT_TOKENS_SPEC))}")


def check_r3_native_button(path, lines, errors):
    """R3：不得直接用 Qt 原生 Button（封装层自身除外）。"""
    if os.path.basename(path) in WRAPPER_FILES:
        return
    pat = re.compile(r"^\s*Button\s*\{")
    for i, line in enumerate(lines):
        if pat.match(line) and not has_allow(lines, i, "R3"):
            errors.append(
                f"{path}:{i+1} R3 使用了 Qt 原生 Button"
                f" —— 换成 PrimaryButton / SecondaryButton / IconButton")


def check_r6_radius(path, lines, errors):
    """R6：不得写死圆角；圆用 width/2 这类推导式。

    判据（这条是"可推导 vs 拍脑袋"的分界）：
      违规  radius: 3            ← 只有数字，看不出意图
      合法  radius: width / 2    ← 表达"这是个圆"
      合法  radius: theme.radiusCardSpec
    """
    pat = re.compile(r"\bradius\s*:\s*-?\d")
    for i, line in enumerate(lines):
        body = strip_qml_comment(line)
        if pat.search(body) and not has_allow(lines, i, "R6"):
            errors.append(
                f"{path}:{i+1} R6 硬编码圆角 {body.strip()[:60]}"
                f" —— 用 theme.radiusXxx，整圆用 width / 2")


def check_r4_cursor(path, lines, errors):
    """R4：可点击/可拖动元素必须有 cursorShape。

    只看 MouseArea：按钮封装已在 background 里处理（见 PrimaryButton 注释），
    逐个再查会重复。判据是"这个 MouseArea 是否接管了交互"——
    有 onClicked / onPressed / onReleased 却没有任何 cursorShape，就是漏了。
    """
    src = "\n".join(lines)
    for m in re.finditer(r"MouseArea\s*\{", src):
        start = m.end()
        depth, j = 1, start
        while j < len(src) and depth > 0:
            if src[j] == "{":
                depth += 1
            elif src[j] == "}":
                depth -= 1
            j += 1
        body = src[start:j]
        body_nc = "\n".join(strip_qml_comment(l) for l in body.split("\n"))
        if not re.search(r"onClicked|onPressed|onReleased|onDoubleClicked", body_nc):
            continue
        if "cursorShape" in body_nc:
            continue
        lineno = src[: m.start()].count("\n") + 1
        if has_allow(lines, lineno - 1, "R4"):
            continue
        errors.append(
            f"{path}:{lineno} R4 可点击 MouseArea 没有 cursorShape"
            f" —— 手型（可点）或 SizeAllCursor（可拖），否则用户不知道这里能点")


def check_r8_no_io(path, lines, errors):
    """R8（铁律 4 的可判定子集）：QML 不得做网络/文件 IO。

    为什么这一条值得单独门禁：QML 里写 XMLHttpRequest 看起来"很自然"，
    但它是绕过 C++ 集成层的暗道——不走统一超时、不记错误、无法被自测覆盖，
    且下一个 AI 会以为"网络逻辑在 C++ 里"而去错误的地方找。
    """
    pats = [
        (re.compile(r"\bXMLHttpRequest\b"), "网络请求（应用集成层 ILlmClient）"),
        (re.compile(r"\bLocalStorage\b"), "本地存储（应用 C++ 的持久化）"),
        (re.compile(r"\bWebSocket\b"), "WebSocket（应用集成层）"),
    ]
    for i, line in enumerate(lines):
        body = strip_qml_comment(line)
        for pat, what in pats:
            if pat.search(body) and not has_allow(lines, i, "R8"):
                errors.append(f"{path}:{i+1} R8 QML 内出现{what}")


def check_r9_scroll(path, lines, errors):
    """R9（D-90 / T-973）：页面级可滚动容器必须走共享 ScrollArea。

    为什么必须门禁：此前四页各用一套滚动容器（ListView/Flickable/ScrollView），
    聊天页还用 WheelHandler+定时器抢 contentY → "发消息卡死/弹来弹去"。
    统一成 ScrollArea 后，若不禁裸容器，下一个新页面又会各写一套，规则立刻散。
    判据机械可判：pages/ 下出现裸 ListView/Flickable/ScrollView/WheelHandler 即违规。
    豁免须行内 ui-spec-allow R9 + ≥6字理由（铁律 20）。

    只约束 pages/（页面级滚动）；ScrollArea/AppScrollBar 自身是封装层，豁免。
    输入框内部滚动（TextArea/TextInput）不在约束内——它们不是页面级容器。
    """
    rel = path.replace("\\", "/")
    if "/pages/" not in rel:
        return
    base = os.path.basename(path)
    if base in ("ScrollArea.qml", "AppScrollBar.qml"):
        return
    # 裸容器声明（行首缩进 + 类型 + {）。WheelHandler 任意位置都禁。
    container = re.compile(r"^\s*(ListView|Flickable|ScrollView)\s*\{")
    wheel = re.compile(r"\bWheelHandler\b")
    for i, line in enumerate(lines):
        body = strip_qml_comment(line)
        if container.match(body) and not has_allow(lines, i, "R9"):
            errors.append(
                f"{path}:{i+1} R9 页面用了裸滚动容器 {container.match(body).group(1)}"
                f" —— 改用共享 ScrollArea（统一滚动条/边界/行为，D-90）")
        if wheel.search(body) and not has_allow(lines, i, "R9"):
            errors.append(
                f"{path}:{i+1} R9 出现 WheelHandler —— 禁止抢 contentY，"
                f"滚轮交给 ScrollArea 内的 Flickable 原生处理（D-88/D-90）")


def check_r12_settings_no_card_grid(path, lines, errors):
    """R12（D-123 / T-1013）：设置页不得回潮「一功能一卡」的卡片栅格。

    用户拍板方案 A：左分类导航 + 行式设置 + 编辑子窗口。D-99 的响应式小卡片
    栅格（GridLayout + 每功能一张 Rectangle 卡）已被覆盖——若后续 AI 又把
    「每个功能一张大卡」塞回设置页，信息密度与扩展性问题立刻复发。
    判据机械可判：pages/SettingsPage.qml 内出现 GridLayout 即违规。
    行式分区容器（Rectangle 包 SettingsRow）不是栅格，放行。
    """
    rel = path.replace("\\", "/")
    if not rel.endswith("pages/SettingsPage.qml"):
        return
    pat = re.compile(r"^\s*GridLayout\s*\{")
    for i, line in enumerate(lines):
        body = strip_qml_comment(line)
        if pat.match(body) and not has_allow(lines, i, "R12"):
            errors.append(
                f"{path}:{i+1} R12 设置页回潮卡片栅格（GridLayout）"
                f" —— 方案A 为左分类+行式+子窗口（D-123），不得一功能一卡")


def check_r10_input_copy(path, lines, errors):
    """R10（D-93 / T-976）：所有输入框必须支持复制粘贴（selectByMouse: true）。

    用户定规则："所有场景的输入框都需要支持复制和粘贴"。TextInput 默认
    selectByMouse=false（不能拖选复制），TextArea/TextEdit 默认 true 但须显式写明
    以防被改回。判据机械可判：每个 TextInput/TextArea/TextEdit 块内必须有
    selectByMouse: true。豁免须行内 ui-spec-allow R10 + ≥6字理由（铁律 20）。

    块扫描：从开块行起按花括号配平找到块尾，检查块内是否含 selectByMouse: true。
    """
    opener = re.compile(r"^\s*(TextInput|TextArea|TextEdit)\s*\{")
    for i, line in enumerate(lines):
        body = strip_qml_comment(line)
        m = opener.match(body)
        if not m:
            continue
        if has_allow(lines, i, "R10"):
            continue
        # 按花括号配平扫到块尾
        depth = 0
        block = []
        for j in range(i, len(lines)):
            lb = strip_qml_comment(lines[j])
            depth += lb.count("{") - lb.count("}")
            block.append(lb)
            if depth <= 0 and j > i:
                break
        src = "\n".join(block)
        if not re.search(r"selectByMouse\s*:\s*true", src):
            errors.append(
                f"{path}:{i+1} R10 输入框 {m.group(1)} 缺 selectByMouse: true"
                f" —— 所有输入框必须支持复制粘贴（D-93 用户规则）")


def check_r11_command_chip(path, lines, errors):
    """R11（D-95 / G-CHIP）：/命令必须走富 chip，不得把命令当普通文本填输入框。

    为什么门禁：旧版 pickSkill 把 "/读取文件 " 当普通文本填进 TextArea，
    命令词可被误删半个字、无样式区分。富 chip 把命令词封装为原子对象。
    判据机械可判：pages/ 下禁止 `inputArea.text = ...usage...` 式纯文本填命令
    （必须经 pickSkill 设 chip 状态）。豁免行内 ui-spec-allow R11 + ≥6字理由。
    """
    rel = path.replace("\\", "/")
    if "/pages/" not in rel:
        return
    # 纯文本填命令的特征：把 usage（含 /命令）直接赋给输入框 text。
    pat = re.compile(r"\.text\s*=\s*[^=\n]*\.usage")
    for i, line in enumerate(lines):
        body = strip_qml_comment(line)
        if pat.search(body) and not has_allow(lines, i, "R11"):
            errors.append(
                f"{path}:{i+1} R11 把命令用法当纯文本填输入框 —— 必须走 CommandChip"
                f"（pickSkill 设 chip 状态，命令词原子对象，D-95）")


def check_button_states(path, lines, errors):
    """R5（结构部分）：按钮封装必须具备四态 + 聚焦环的结构。

    这一项**只能判结构存在与否**，判不了"看起来对不对"——
    后者必须看截图（规范 §10.4）。如实说明，不假装覆盖。
    """
    name = os.path.basename(path)
    spec = {
        "PrimaryButton.qml": ["hovered", "down", "enabled", "activeFocus"],
        "SecondaryButton.qml": ["hovered", "down", "enabled", "activeFocus"],
        "IconButton.qml": ["hovered", "enabled", "activeFocus"],
        "TextButton.qml": ["hovered", "enabled", "activeFocus"],
    }
    if name not in spec:
        return
    src = "\n".join(strip_qml_comment(l) for l in lines)
    missing = [k for k in spec[name] if k not in src]
    if missing:
        errors.append(
            f"{path} R5 按钮缺少状态处理：{', '.join(missing)}"
            f" —— 规范 §8.2 要求四态（默认/悬停/按下/禁用）+ 聚焦环")


# ---------- 主流程 ----------

def main():
    bad = _cliargs.reject_unknown(sys.argv, script_name="check-ui-spec.py")
    if bad:
        return bad
    root = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else ".")
    qml_dir = os.path.join(root, "ui", "qml")
    if not os.path.isdir(qml_dir):
        print(f"❌ 找不到 QML 目录：{qml_dir}")
        return 2

    # T-292：原来只扫 os.listdir(qml_dir) 的**顶层** qml，于是
    #   ui/qml/pages/{Chat,Todo,Features,Settings}Page.qml —— 也就是现在
    #   真正在跑的那四页 —— **从来没被检查过**；被检查的 14 个里倒有 3 个
    #   （ChatPanel / SettingsPanel / FeatureManual）已无实例化点（T-935 已删除）。
    #   结果就是门禁全绿，却守着一批死代码，放着现役页面不管。
    #   改为递归收 ui/qml 下**全部** qml，rel 用相对 ui/ 的路径。
    files = []
    for dirpath, dirnames, filenames in os.walk(qml_dir):
        dirnames[:] = sorted(d for d in dirnames if d not in ("__pycache__",))
        for f in filenames:
            if f.endswith(".qml"):
                full = os.path.join(dirpath, f)
                files.append((os.path.relpath(full, os.path.join(root, "ui")).replace(os.sep, "/"),
                              full, f))
    files.sort()
    if not files:
        print(f"❌ {qml_dir} 下没有 .qml 文件")
        return 2

    errors = []
    theme_file = "ThemeTokens.qml"
    print("[UI 规范] R1~R11 静态检查（docs/design/UI-DESIGN-SPEC.md）")

    for rel, path, fn in files:
        rel = f"ui/{rel}"
        lines = read(path, errors="replace", split=True)

        check_imports(rel, lines, errors)
        # R1 的例外是"令牌文件本身"——它不是例外，它是唯一的事实源。
        if fn != theme_file:
            check_r1_colors(rel, lines, errors)
        check_r2_fontsize(rel, lines, errors)
        check_r3_native_button(rel, lines, errors)
        check_r6_radius(rel, lines, errors)
        check_r4_cursor(rel, lines, errors)
        check_r8_no_io(rel, lines, errors)
        check_r9_scroll(rel, lines, errors)
        check_r12_settings_no_card_grid(rel, lines, errors)
        check_r10_input_copy(rel, lines, errors)
        check_r11_command_chip(rel, lines, errors)
        check_button_states(rel, lines, errors)

    # 令牌文件自身的一致性：字阶/圆角令牌值必须与规范表一致
    theme_path = os.path.join(qml_dir, theme_file)
    th = "\n".join(read(theme_path, errors="replace", split=True))
    for tok, want in list(RADIUS_TOKENS.items()) + list(FONT_TOKENS_SPEC.items()):
        m = re.search(rf"property\s+(?:int|real)\s+{tok}\s*:\s*([0-9.]+)", th)
        if not m:
            errors.append(f"ui/qml/{theme_file} 缺少规范令牌 {tok}（规范 §3/§4 要求）")
        elif float(m.group(1)) != float(want):
            errors.append(
                f"ui/qml/{theme_file} 令牌 {tok} = {m.group(1)}，规范值是 {want}"
                f" —— 改规范必须同步改令牌，反之亦然")

    if errors:
        print(f"\n❌ 发现 {len(errors)} 处违反 UI 规范：")
        for e in errors:
            print(f"   - {e}")
        print("\n提示：这些规则不再是「建议」——提交门禁会拒绝（铁律 18）。")
        print("      确需豁免时在同一行写 `// ui-spec-allow R<n>: <理由>`，")
        print("      让豁免在代码里可见可审计，而不是给脚本加白名单。")
        return 1

    print(f"  ✅ {len(files)} 个 QML 文件通过 R1/R2/R3/R4/R6/R7/R8/R9/R10/R11 静态检查")
    print(f"  ✅ 令牌一致性：{len(FONT_TOKENS_SPEC)} 级字阶 + {len(RADIUS_TOKENS)} 个圆角令牌与规范一致")
    print("  ℹ  R5 只判结构（四态 + 聚焦环是否存在）；"
          "「看起来对不对」必须看截图（规范 §10.4）")
    print("\n✅ UI 规范门禁通过")
    return 0


if __name__ == "__main__":
    sys.exit(main())