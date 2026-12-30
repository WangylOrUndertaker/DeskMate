# -*- coding: utf-8 -*-
"""断言注册表：E 断言的唯一事实源（D-89 / T-971）。

档位、触发路径、退役状态都只在这里维护一份。selftest.ps1 / plan-tests.py /
check-gate.py / check-doc-sync.py 全部读它，不各抄一份（铁律 17 单一事实源）。

三档：
  core      A 档核心契约——任何产品代码改动必跑（静默失效兜底，一条不丢）。
  triggered B 档影响触发——改到对应代码才跑（触发路径见 triggers）。
  retired   已退役——允许编号留空档，但必须有退役理由（check-doc-sync [1] 对账）。

C 档合并/退役候选（E3/E16/E24）本轮只登记不执行，见 CANDIDATES（T-972 待确认）。
"""
from __future__ import print_function

import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "lib"))
from repokit import ROOT

# ---- A 档：核心契约（18 条，任何产品代码改动必跑）----
CORE = [1, 2, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 17, 18, 19, 20, 25]

# ---- B 档：影响触发（15 条）----
# 编号 → 触发路径关键词（匹配仓库相对路径）。改到这些路径才跑对应断言。
TRIGGERS = {
    3:  ["core/AppShell"],                       # 托盘提示文本
    4:  ["ui/assets/", "app.rc", "core/AppShell"],  # exe 内嵌图标
    16: ["core/AppShell", "ui/qml/ReminderBubble.qml"],  # 无提醒收起空操作
    21: ["core/AppShell", "ui/assets/"],         # 窗口大图标
    22: ["core/AppShell", "ui/assets/"],         # 窗口小图标
    23: ["core/AppShell", "app/Bootstrap.cpp"],  # 任务栏可见（窗口类型）
    24: ["core/AppShell", "ui/assets/"],         # 托盘图标尺寸
    26: ["app/Diagnostics", "app/main.cpp"],     # 可观测性基建
    27: ["core/CommandChannel", "core/CapabilityBus", "features/workbuddy/"],  # 任务查询
    28: ["features/conversation/", "ui/qml/pages/ChatPage.qml"],  # 文本剪贴板判据
    29: ["features/conversation/", "ui/qml/pages/ChatPage.qml"],  # 图片剪贴板判据
    30: ["features/conversation/", "ui/qml/pages/ChatPage.qml"],  # 复制接口
    31: ["features/conversation/", "ui/qml/pages/ChatPage.qml"],  # 清空列表
    32: ["core/CapabilityBus", "core/AppCore", "core/CommandChannel",
         "features/localfiles/", "features/conversation/"],  # 工具注册表+/技能（D-92）
    33: ["features/localfiles/", "core/CapabilityBus"],  # read_file 边界（D-92）
    34: ["features/conversation/", "integration/OpenAiLlmClient", "integration/LlmErrorText"],  # 错误反馈不跨轮残留（D-94）
    35: ["core/IntentResolver", "core/CapabilityBus", "features/localfiles/"],  # 同义表述命中（D-95）
    36: ["core/IntentResolver"],  # 否定询问否决（D-95）
    37: ["core/IntentResolver", "core/CapabilityBus"],  # 相似异义区分（D-95）
    38: ["core/IntentResolver"],  # 上下文承接（D-95）
    39: ["core/IntentResolver", "features/conversation/"],  # 学习表命中（D-95 Ph4）
    40: ["core/IntentResolver", "features/conversation/"],  # 纠正降权（D-95 Ph4）
    41: ["core/AppCore", "core/CapabilityBus", "features/"],  # 能力→工具覆盖（D-97 B7）
    42: ["integration/FeishuDateRange", "features/feishu/"],  # 考勤日期钳制（D-97）
    43: ["core/AppCore", "features/feishu/", "integration/Feishu"],  # 飞书工具如实反馈（D-97）
    44: ["core/AppCore", "core/CapabilityBus", "features/", "interfaces/TextCatalog"],  # 结果流向（D-98 B8）
    45: ["core/CapabilityBus", "core/AppCore", "core/CommandChannel",
         "features/manual/", "features/localfiles/", "features/webread/",
         "ui/qml/pages/FeaturesPage.qml"],  # 功能页分类规则（D-100 B9 / D-101 五类）
    46: ["integration/WebPolicy", "features/webread/"],  # 白名单匹配与闸门（D-101）
    47: ["integration/HtmlToText"],  # HTML转文本（D-101）
    48: ["features/webread/", "core/SettingsStore", "integration/WebPolicy"],  # 抓取闸门真链路（D-101）
    49: ["interfaces/TextCatalog", "features/conversation/"],  # 知识题分界与时间注入（D-101）
    50: ["core/SettingsStore", "features/webread/"],  # 站点无关配置：读写分离+API模板（D-102）
    51: ["core/SettingsStore"],  # 本地路径配置默认值/可配/恢复默认（D-103）
    52: ["features/rules/RuleMatch"],  # 规则文件名匹配纯函数（D-103）
    53: ["features/localfiles/", "core/SettingsStore"],  # write_file真链路（D-103）
    54: ["features/rules/", "core/SettingsStore"],  # match_rule真链路（D-103）
    55: ["features/conversation/", "core/AppCore", "interfaces/TextCatalog",
         "features/webread/", "core/SettingsStore"],  # 能力上下文注入+路由优先级（D-108）
    56: ["features/webread/", "core/SettingsStore", "integration/WebPolicy"],  # search_site真链路（D-108；D-109默认化）
    57: ["core/SettingsStore", "features/webread/"],  # 检索模板/搜索服务配置（D-108；D-109）
    58: ["features/webread/", "core/SettingsStore", "integration/WebPolicy"],  # web_search真链路（D-109）
    59: ["core/CapabilityBus", "features/conversation/", "integration/HttpClient",
         "integration/Scheduler", "core/CommandChannel"],  # 工具多线程不冻结GUI（D-110）
    60: ["platform/DataPaths", "core/SettingsStore", "core/AppCore",
         "features/conversation/", "features/todo/", "features/feishu/",
         "app/Diagnostics", "integration/OpenAiLlmClient"],  # 存储收口进保存根（D-111）
    61: ["platform/DataPaths", "core/SettingsStore", "ui/qml/LocalPathCard.qml"],  # 改保存路径迁移内容+迁成功删旧（D-111）
    62: ["platform/DataPaths", "core/SettingsStore", "core/AppCore", "app/Bootstrap.cpp"],  # 迁移后台线程不卡界面+完成通知（D-111）
    63: ["interfaces/TextBridge", "app/Bootstrap.cpp", "ui/assets/translate.json",
         "ui/qml/", "core/AppShell.cpp", "features/manual/", "features/localfiles/",
         "integration/FeishuCapabilities", "app/TodoAdapter.cpp", "platform/NativeFolderDialog.cpp",
         "core/AppCore.cpp"],  # 界面文案 key 化（D-112）
    64: ["integration/MarkdownRender", "features/conversation/", "ui/qml/pages/ChatPage.qml",
         "ui/qml/ThemeTokens.qml", "ui/assets/translate.json", "core/AppShell", "core/CommandChannel",
         "tools/test/unit_tests.cpp"],  # 模型回复多格式渲染+技能菜单滚动固定高度（D-113）
    65: ["integration/SiteSearchFormat", "features/webread/", "core/SettingsStore",
         "ui/qml/SiteTokenCard.qml", "ui/assets/translate.json", "interfaces/TextCatalog",
         "tools/test/unit_tests.cpp"],  # 站点读搜能力增强：地址规范化+通用响应净化（D-114）
    66: ["core/SiteTemplateDoc", "core/SettingsStore", "features/webread/", "features/rules/",
         "core/CommandChannel", "core/AppCore", "interfaces/TextCatalog",
         "integration/SiteSearchFormat", "ui/qml/SiteTokenCard.qml", "ui/assets/translate.json",
         "tools/test/unit_tests.cpp"],  # 站点模板规则文档：模板只在规则目录规则文档里配（D-115）
    67: ["features/conversation/", "ui/qml/pages/ChatPage.qml", "ui/qml/AppScrollBar.qml",
         "ui/qml/ScrollArea.qml", "ui/qml/ThemeTokens.qml", "ui/assets/translate.json",
         "core/AppShell", "core/CommandChannel", "integration/OpenAiLlmClient",
         "integration/ILlmClient.h", "tools/test/unit_tests.cpp"],  # 对话列表性能/分页/时间分隔/折叠卡片/滚动条/打开置底（D-116）
    68: ["features/conversation/", "ui/qml/pages/ChatPage.qml", "ui/qml/ChatSearchDialog.qml",
         "ui/qml/ScrollArea.qml", "ui/qml/MainWindow.qml", "ui/qml/IconGlyph.qml",
         "ui/assets/translate.json", "ui/assets/fonts/", "core/AppShell", "core/CommandChannel",
         "integration/ILlmClient.h", "tools/test/unit_tests.cpp"],  # 对话页体验：更早提示显隐+页内搜索(关键词/日期/定位)+更多菜单(三点图标/搜索文案)+keepAlive 不卡顿（D-117）
    69: ["features/conversation/", "ui/qml/pages/ChatPage.qml", "ui/assets/translate.json",
         "core/AppShell", "core/CommandChannel", "integration/ILlmClient.h",
         "tools/test/unit_tests.cpp"],  # 工具循环上限 20 轮 + 达上限提示条 + 继续/停止（D-117）
    70: ["features/conversation/", "platform/DataPaths", "ui/qml/pages/ChatPage.qml",
         "ui/qml/ChatSessionPanel.qml", "ui/assets/translate.json", "core/AppShell",
         "core/CommandChannel", "integration/ILlmClient.h", "tools/test/unit_tests.cpp"],
        # 多会话管理：CRUD/切换隔离/旧数据迁移/会话列表只常驻元数据+正文懒加载/搜索/真实 QML 面板（D-118）
    71: ["features/conversation/", "features/localfiles/", "ui/qml/pages/ChatPage.qml",
         "ui/assets/translate.json", "interfaces/TextCatalog", "core/AppShell",
         "core/CommandChannel", "tools/test/unit_tests.cpp"],
        # 对话附件拖放/粘贴、图片上限10张、时间角标与日期分隔同规则、read_file 分段与不支持格式如实拒绝（D-119）
    72: ["integration/HttpClient", "integration/WebPolicy", "app/Bootstrap.cpp"],
        # SSRF 补全+网络出口统一策略钩子：私网IP/解析后私网/重定向逐跳闸门/策略钩子强制（T-1009）
    73: ["core/CommandChannel", "platform/SingleInstanceGuard"],
    74: ["ui/qml/pages/SettingsPage.qml", "ui/qml/settings/", "ui/qml/SettingsEditDialog.qml",
         "ui/qml/SettingsRow.qml", "core/SettingsStore", "core/AppShell"],
        # 设置页改版：左分类导航+组折叠持久化+搜索过滤+行式三型+编辑子窗口草稿/保存/取消语义（D-123）
        # 命令通道注册表+生产鉴权：只读默认开放/写命令需握手/错误token拒/正确token放行（T-1011）
    75: ["core/IntentResolver", "features/conversation/", "features/localfiles/",
         "features/webread/", "core/AppCore", "integration/LlmErrorText",
         "tools/test/intent_corpus.json"],
        # 意图匹配增强：词表治理+三信号置信度+有AI承接/限流降级+模式化学习+窗口bigram+slash-fuzzy（T-1015/D-125）
    76: ["core/IntentResolver", "core/CapabilityBus", "features/conversation/",
         "features/localfiles/", "features/webread/", "core/AppCore",
         "interfaces/TextCatalog", "tools/test/intent_corpus.json"],
        # 意图交互修复：search_site自动选站+短表述直达+动词名词组合+默认目录+对话式澄清+学习表跨会话（T-1017/D-127）
    77: ["core/SettingsStore", "platform/DataPaths", "features/localfiles/", "core/AppCore",
         "ui/qml/settings/SectionStorage.qml", "ui/qml/SettingsEditDialog.qml",
         "ui/assets/translate.json"],
        # 用户文件目录固定为保存根/用户文件（不可配置）+按类别分组落盘（T-1018/D-128；T-1032/D-137 去可配置项）
    78: ["integration/ConversationFormat", "integration/OpenAiLlmClient",
         "features/conversation/", "app/selftest.cpp"],
        # 出站消息 system 归一化：严格服务端（vLLM/Qwen3）只收单条置顶 system（T-1021/D-131）
    79: ["integration/ConversationFormat", "features/conversation/", "ui/qml/pages/ChatPage.qml",
         "ui/qml/ScrollArea.qml", "ui/assets/translate.json", "core/AppShell", "core/CommandChannel",
         "tools/test/unit_tests.cpp", "app/selftest.cpp"],
        # 思考标签归位 + 流式区限高可滚 + 「思考中」面板限高可收起 + 历史脏消息剥离（T-1022/D-132）
    80: ["features/conversation/", "integration/ConversationFormat", "ui/qml/pages/ChatPage.qml",
         "ui/assets/translate.json", "core/AppShell", "core/CommandChannel",
         "tools/test/unit_tests.cpp", "app/selftest.cpp"],
        # 思考步骤时间线：流式与历史同一套折叠步骤 + 用时（T-1024/D-134）
        # 对话防死循环：流式复读熔断+伪工具调用识别纠偏+同签名熔断+请求体护栏自动降级（T-1033/D-138）
    81: ["features/conversation/", "integration/ConversationFormat", "integration/OpenAiLlmClient",
         "interfaces/TextCatalog", "ui/qml/pages/ChatPage.qml", "ui/assets/translate.json",
         "core/CommandChannel", "tools/test/unit_tests.cpp", "app/selftest.cpp"],
        # 原生函数调用（tool_calls）能力探针：两步探针+持久化+文案提示（T-1033/D-138）
    82: ["features/conversation/", "interfaces/TextCatalog", "core/CommandChannel",
         "app/selftest.cpp", "tools/test/unit_tests.cpp"],
        # 空闲超时误报修复：完成静置无幽灵失败/真卡住中途停住/首字超时/id<=0 拒绝/探针被打断复位（T-1034/D-139）
    83: ["integration/OpenAiLlmClient", "features/conversation/", "app/selftest.cpp"],
        # 文档正文抽取：docx/xlsx/pptx/pdf 真读正文 + 按字符分段 + 错误如实报（T-1035/D-140）
    84: ["integration/DocumentText", "features/localfiles/", "interfaces/TextCatalog",
         "tools/test/unit_tests.cpp", "app/selftest.cpp"],
        # 飞书云文档/知识库正文搜索：接口/only_title:false/解析/反问/权限指引（T-1035/D-140）
    85: ["integration/FeishuDocSearch", "integration/FeishuCapabilities",
         "integration/FeishuOAuthBackend", "features/feishu/",
         "features/conversation/", "core/AppCore", "core/CommandChannel",
         "interfaces/TextCatalog", "tools/test/unit_tests.cpp", "app/selftest.cpp"],
    # 推理模型截断修复：请求体去 max_tokens/finish_reason=length 分流/残缺工具调用不执行（T-1036/D-141）
    86: ["integration/OpenAiLlmClient", "integration/ConversationFormat",
         "interfaces/TextCatalog", "app/selftest.cpp"],
    # 本地命令与文件读取缺陷修复：待办提参 id/write_file 裸文件名 kind=file/空文件读取/大文档续读/suppress 重算（T-1037/D-142）
    87: ["core/AppCore", "core/CapabilityBus", "features/localfiles/", "features/conversation/",
         "interfaces/TextCatalog", "tools/test/unit_tests.cpp", "app/selftest.cpp"],
    # 上下文治理：长对话历史预算裁剪 + 较早消息摘要压缩（T-1038/D-143）
    88: ["integration/ContextBudget", "features/conversation/", "interfaces/TextCatalog",
         "tools/test/unit_tests.cpp", "app/selftest.cpp"],
    # 工具循环哨兵：九类模型异常守卫聚合回归（T-1040/D-143）
    89: ["features/conversation/", "integration/OpenAiLlmClient", "integration/ConversationFormat",
         "interfaces/TextCatalog", "app/selftest.cpp"],
    # 错误分型与可操作建议：16类分类/网络错误枚举/错误条主提示+建议（T-1039/D-143）
    90: ["integration/LlmErrorText", "integration/OpenAiLlmClient", "integration/ILlmClient",
         "features/conversation/", "interfaces/TextCatalog", "ui/qml/pages/ChatPage.qml",
         "core/AppShell", "tools/test/unit_tests.cpp", "app/selftest.cpp"],
}

# ---- 退役登记（编号 → 理由）。本轮为空；删断言必须在此登记，否则 check-doc-sync [1] 红。----
RETIRED = {}

# ---- C 档合并/退役候选（本轮只登记不执行，T-972 待确认·无需告知）----
CANDIDATES = {
    3:  "可并入 E17（statusJson.trayTip 已含品牌名断言）",
    16: "可并入 E20（提醒往返已覆盖收起路径）",
    24: "视 DPI 策略评估（系统度量断言，换屏成立）",
}

# ---- 串行区 / 共享接线：碰这些 → 必跑集升级全量（防跨功能干扰漏检）----
# AppShell 是外壳唯一业务宿主（托盘/导航/待办/提醒/通知全经它），改它等于动共享接线，
# 必须全量——否则"只跑影响组"会漏掉它对其它能力的副作用（D-89 残余风险兜底）。
SERIAL_ZONE = [
    "CMakeLists.txt",
    "core/AppCore", "core/AppShell", "core/CommandChannel", "core/CapabilityBus",
    "core/ExtensionManager", "core/SettingsStore",
    "app/Bootstrap.cpp", "app/main.cpp",
    "platform/SingleInstanceGuard",
]

# 环境相关代码：改这些才作废环境检查结论（.envcheck-passed 的 envdigest）。
# 改业务代码不作废环境结论——这是"按日摊销"能成立的前提。
ENV_RELATED = [
    "CMakeLists.txt",                 # WIN32_EXECUTABLE 子系统
    "platform/SingleInstanceGuard",   # 单实例
    "app/main.cpp",                   # 启动入口
    "app/Bootstrap.cpp",              # 装配/启动
]


def active():
    """全部活跃断言编号（core ∪ triggered，排除 retired），升序。"""
    nums = set(CORE) | set(TRIGGERS)
    return sorted(n for n in nums if n not in RETIRED)


def max_active():
    a = active()
    return max(a) if a else 0


def is_serial(files):
    """改动是否碰串行区/共享接线 → 需要全量。"""
    for f in files:
        f = f.replace("\\", "/")
        if any(k in f for k in SERIAL_ZONE):
            return True
    return False


def required_set(files):
    """本次必跑集 = A 档 ∪ 改动命中的 B 档；碰串行区 → 全量。

    files: 仓库相对路径列表（git 改动）。返回升序编号列表。
    """
    files = [f.replace("\\", "/") for f in files]
    if is_serial(files):
        return active()
    req = set(CORE)
    for n, keys in TRIGGERS.items():
        if n in RETIRED:
            continue
        if any(any(k in f for k in keys) for f in files):
            req.add(n)
    return sorted(req)


def env_files():
    """环境相关代码路径（用于 envdigest）。返回 git ls-files 中命中的相对路径。"""
    try:
        r = subprocess.run(["git", "-C", ROOT, "-c", "core.quotepath=false",
                            "ls-files", "-z"], capture_output=True)
        paths = [p.replace("\\", "/") for p in r.stdout.decode("utf-8", "replace").split("\0") if p.strip()]
    except Exception:
        paths = []
    return [p for p in paths if any(k in p for k in ENV_RELATED)]


def parse_only(text):
    """解析 --only / -Only 的编号串（"E28,E29" / "28,29" / "E1~E5"）。返回升序去重编号。"""
    nums = set()
    for part in re.split(r"[,\s]+", text.strip()):
        if not part:
            continue
        m = re.fullmatch(r"E?(\d+)\s*[~～-]\s*E?(\d+)", part)
        if m:
            lo, hi = int(m.group(1)), int(m.group(2))
            nums.update(range(lo, hi + 1))
            continue
        m = re.fullmatch(r"E?(\d+)", part)
        if m:
            nums.add(int(m.group(1)))
            continue
        raise ValueError("无法识别的断言编号：%s" % part)
    return sorted(nums)


if __name__ == "__main__":
    import argparse
    ap = argparse.ArgumentParser(description="断言注册表 CLI（D-89 唯一事实源）")
    ap.add_argument("cmd", nargs="?", default="active",
                    choices=["active", "required", "env", "serial", "max"],
                    help="子命令：active|required|env|serial|max")
    ap.add_argument("files", nargs="*", help="required/serial 子命令的改动文件路径")
    args = ap.parse_args()
    if args.cmd == "active":
        print(",".join("E%d" % n for n in active()))
    elif args.cmd == "required":
        print(",".join("E%d" % n for n in required_set(args.files)))
    elif args.cmd == "env":
        print("\n".join(env_files()))
    elif args.cmd == "serial":
        print("1" if is_serial(args.files) else "0")
    elif args.cmd == "max":
        print(max_active())
