#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""能力声明↔实现 对账门禁（T-950 / D-80，架构跨阶段建议② + 四版汇总 B1~B5；D-100 增 B9）。

防的是什么：check-doc-facts 只对账数字，「文字描述的能力」同样会漂移——
P0-1（通知信号零订阅）、P0-2（飞书入口文档说没有代码已有）都是这类。
本门禁从最机械的子集做起，五项判据：

  B1 总线信号必须有订阅者或为活跃扩展点（被 emit）；死信号（既无订阅也无 emit）报警。
  B2 qrc 资源可达性：每个 qml 资源必须能被实例化/Loader source/switch-return 触达。
  B3 图标落点存在性：ICONS.md 声明「有落点」的图标必须真有调用点，反之亦然。
  B4 索引收录：DIRECTIVES 索引最大号=正文最大号；requirements/ 每份 REQ 被 ROADMAP 收录。
  B5 修复回写语境：已交付任务编号不得在「还没做的」缺失语境（B5a）；
     能力事实短语全文档对账——文档现在时说「零调用/无出口」但代码已接通即漂移（B5b，T-956）；
     任务状态一致性——TASKS 状态列=已交付/已撤销则全仓不得现在时说未修/未做，反之亦然（B5c，T-960）。

用法：
    python tools/dev/check-capability-sync.py
退出码：0 全一致；1 有漂移。
"""
import io
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import _cliargs

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def read(rel):
    with io.open(os.path.join(ROOT, rel), encoding="utf-8") as f:
        return f.read()


def qml_files():
    out = {}
    base = os.path.join(ROOT, "ui", "qml")
    for root, _, files in os.walk(base):
        for fn in files:
            if fn.endswith(".qml"):
                rel = os.path.relpath(os.path.join(root, fn), base).replace("\\", "/")
                out[rel] = io.open(os.path.join(root, fn), encoding="utf-8").read()
    return out


def all_cpp_text():
    parts = []
    for d in ("app", "core", "features", "integration", "platform"):
        for root, _, files in os.walk(os.path.join(ROOT, d)):
            for fn in files:
                if fn.endswith((".cpp", ".h")):
                    parts.append(io.open(os.path.join(root, fn), encoding="utf-8").read())
    return "\n".join(parts)


def check_b1_signals(errors):
    """B1：总线信号必须有订阅者或为活跃扩展点（被 emit）。"""
    bus_h = read("core/CapabilityBus.h")
    sig_section = bus_h[bus_h.find("signals:"):]
    # signals 段到下一个访问修饰符（public slots: / public: / private:）为止
    nxt = re.search(r"\n(?:public|private|protected)\b", sig_section)
    if nxt:
        sig_section = sig_section[:nxt.start()]
    signals = re.findall(r"void\s+(\w+)\s*\(", sig_section)
    cpp = all_cpp_text()
    dead = []
    for sig in signals:
        has_connect = re.search(r"connect\s*\([^;]*::" + sig + r"\b", cpp, re.S)
        emitted = ("emit " + sig) in cpp
        # 被 emit 的信号是活跃扩展点（tasksChanged 在任务气泡删除后预留，
        # T-946 查任务走 allTasks() 拉取而非订阅）——不强制 connect。
        if not has_connect and not emitted:
            dead.append(sig)
    if dead:
        errors.append(f"B1 死信号（既无订阅也无 emit）：{', '.join(dead)}")
    else:
        print("  ✅ B1 总线信号均有订阅或为活跃扩展点")


def check_b2_qrc_reachable(errors):
    """B2：qrc 里每个 qml 资源必须能被触达。

    例外：qmldir 登记的公开组件类型（非页面/非根窗）按需实例化，不要求当前
    必有调用点——它们是模块的公开 API（如 IconButton 是 UI-DESIGN-SPEC 登记的
    规范组件，清空按钮迁入时会用）。死文件检测交给「不在 qmldir 且无实例化」。
    """
    qrc = read("ui/qml/qml.qrc")
    resources = re.findall(r"<file>([^<]+\.qml)</file>", qrc)
    qmls = qml_files()
    all_text = "\n".join(qmls.values())
    # qmldir 登记的公开组件类型名
    qmldir = read("ui/qml/qmldir")
    module_types = set(re.findall(r"^(\w+)\s+[\d.]+\s+\w+\.qml", qmldir, re.M))
    unreachable = []
    for res in resources:
        name = os.path.basename(res)[:-4]
        if res == "MainWindow.qml":
            continue   # 根，engine.load 直接加载
        # qmldir 登记的公开组件（非 pages/ 页面）→ 模块 API，按需实例化，跳过
        if name in module_types and not res.startswith("pages/"):
            continue
        instantiated = re.search(r"\b" + name + r"\s*\{", all_text)
        loader_src = re.search(r'source:\s*"[^"]*' + re.escape(name) + r'\.qml"', all_text)
        switch_return = re.search(r'return\s+"[^"]*' + re.escape(name) + r'\.qml"', all_text)
        string_ref = re.search(r'"[^"]*' + re.escape(res) + r'"', all_text)
        if not (instantiated or loader_src or switch_return or string_ref):
            unreachable.append(res)
    if unreachable:
        errors.append(f"B2 qrc 资源不可达（无实例化/Loader/switch-return）：{', '.join(unreachable)}")
    else:
        print(f"  ✅ B2 qrc {len(resources)} 个 qml 资源均可达（公开组件按需实例化）")


def check_b3_icons(errors):
    """B3：ICONS.md 落点声明必须与实际调用点一致。

    D-100：分类图标从「"cat-" + id 拼接」改为显式字面量映射（return "doc" 等），
    故这里同时认两种形态：动态前缀（return "cat-" +）与字面量 return。
    字面量只收 **ICONS 表里登记过的名字**——否则 MainWindow 的
    `return "pages/ChatPage.qml"` 之类非图标串会被误计成调用点。
    """
    qmls = qml_files()
    ic = read("docs/dev/ICONS.md")
    icon_names = set()
    for line in ic.split("\n"):
        mm = re.match(r"\|\s*`U\+[0-9A-F]+`\s*\|\s*`([a-z0-9-]+)`\s*\|", line)
        if mm:
            icon_names.add(mm.group(1))

    uses = set()
    dyn_prefix = set()
    for rel, t in qmls.items():
        if rel == "IconGlyph.qml":
            continue
        for m in re.finditer(r'name:\s*"([a-z0-9-]+)"', t):
            uses.add(m.group(1))
        for m in re.finditer(r'name:\s*"([a-z-]+)"\s*\+', t):
            dyn_prefix.add(m.group(1))
        # D-92：动态前缀也可能封装在函数里（return "cat-" + id），
        # 同样算"有落点"——否则把拼接挪进函数就误判成图标无调用。
        for m in re.finditer(r'return\s+"([a-z-]+)"\s*\+', t):
            dyn_prefix.add(m.group(1))
        # D-100：显式字面量 return（仅 ICONS 表内名字才算图标调用）
        for m in re.finditer(r'return\s+"([a-z0-9-]+)"', t):
            if m.group(1) in icon_names:
                uses.add(m.group(1))
    ib_map = {"minimize": "win-minimize", "close": "win-close",
              "clear": "action-clear", "plus": "action-plus"}
    for rel, t in qmls.items():
        if rel == "IconButton.qml":
            continue
        for m in re.finditer(r'icon:\s*"([a-z]+)"', t):
            if m.group(1) in ib_map:
                uses.add(ib_map[m.group(1)])
    for m in re.finditer(r'icon:\s*"([a-z0-9-]+)"', qmls.get("MainWindow.qml", "")):
        uses.add(m.group(1))

    drift = []
    for line in ic.split("\n"):
        m = re.match(r"\|\s*`U\+[0-9A-F]+`\s*\|\s*`([a-z0-9-]+)`\s*\|", line)
        if not m:
            continue
        name = m.group(1)
        declared_active = "无落点" not in line and "无活调用点" not in line and "预留" not in line
        actually_used = name in uses or any(name.startswith(p) for p in dyn_prefix)
        if declared_active != actually_used:
            drift.append(f"{name}（声明{'有' if declared_active else '无'}落点，实际{'有' if actually_used else '无'}调用）")
    if drift:
        errors.append(f"B3 图标落点漂移：{'；'.join(drift)}")
    else:
        print("  ✅ B3 图标落点声明与实际调用一致")


def check_b8_result_flow(errors):
    """B8（D-98 / G-FLOW）：取数类工具结果交 AI 加工，动作回执类才直呈。

    为什么必须门禁（用户实测两次纠正）：
      ① 读文件回复里出现 `{"ok":true,"result":"probe …"}` —— 内部信封被当答复；
      ② 查考勤把**整张原始打卡表**贴给用户，既噪音又没完成"算工时"的真实诉求。
      用户原话：「读取文件，或者获取飞书消息，不需要原样吐出来，只是需要传给 AI，
      然后执行我们的任务就好了。」
      → 分界必须固定下来，否则下次加工具又会有人把取数类设成直呈。

    判据（机械可判）：
      · FETCH_TOOLS（取数类）必须 directResult=false —— 结果是给 AI 的原料；
      · ACTION_TOOLS（动作回执类）必须 directResult=true —— 做没做成是确定事实，
        不经模型转述防编造；
      · 新工具必须在两张表之一登记，未登记即红（强制表态，不许默认漂过）；
      · 回传给模型的 tool 消息必须是业务正文，不得整体序列化 result 信封。
    """
    FETCH_TOOLS = {"read_file", "list_dir", "list_tasks", "list_todos", "query_feishu", "fetch_url", "match_rule", "search_site", "web_search"}
    ACTION_TOOLS = {"create_todo", "complete_todo", "remove_todo", "write_file"}

    # 扫全仓 ToolSpec 的 name 与 directResult 赋值（按变量名关联）
    specs = {}   # toolName -> (directResult值 or None, 文件, 变量名)
    for d in ("core", "features"):
        base = os.path.join(ROOT, d)
        if not os.path.isdir(base):
            continue
        for dirpath, _, filenames in os.walk(base):
            for fn in filenames:
                if not fn.endswith(".cpp"):
                    continue
                path = os.path.join(dirpath, fn)
                text = read(path)
                rel = os.path.relpath(path, ROOT).replace(os.sep, "/")
                for m in re.finditer(r'(\w+)\.name\s*=\s*QStringLiteral\("([a-z_]+)"\)', text):
                    var, tool = m.group(1), m.group(2)
                    dm = re.search(rf'\b{var}\.directResult\s*=\s*(true|false)', text)
                    specs[tool] = (dm.group(1) if dm else None, rel, var)

    bad = []
    for tool, (val, rel, var) in sorted(specs.items()):
        if tool in FETCH_TOOLS:
            # 未显式赋值时默认 false（ToolSpec 默认值），取数类可接受
            if val == "true":
                bad.append(f"{rel} 工具 {tool} 是取数类却设 directResult=true "
                           f"—— 原始数据会原样吐给用户，应交 AI 加工（D-98）")
        elif tool in ACTION_TOOLS:
            if val != "true":
                bad.append(f"{rel} 工具 {tool} 是动作回执类却未设 directResult=true "
                           f"—— 做没做成是确定事实，须直呈防模型编造（D-98）")
        else:
            bad.append(f"{rel} 新增工具 {tool} 未在 B8 清单登记 "
                       f"—— 必须表态是取数类(FETCH_TOOLS)还是动作回执类(ACTION_TOOLS)")
    if bad:
        errors.append("B8 结果流向违规：\n     " + "\n     ".join(bad))

    # 回传模型的消息不得是整体信封（否则模型照着念 JSON）
    conv = read("features/conversation/ConversationExtension.cpp")
    if re.search(r'toolMsg\.content\s*=\s*QString::fromUtf8\(\s*QJsonDocument\(\s*result\s*\)', conv):
        errors.append("B8 tool 消息整体序列化 result 信封回传模型 —— "
                      "模型会把 {\"ok\":…,\"result\":…} 原样念给用户；须只传业务正文（D-98）")

    if not any(e.startswith("B8") for e in errors):
        print(f"  ✅ B8 结果流向正确（取数 {len(FETCH_TOOLS)} 交 AI / 动作 {len(ACTION_TOOLS)} 直呈）")


def check_b10_net_gate(errors):
    """B10（D-101 / G-NET）：features/ 下的网络出口必须经过 WebPolicy 闸门。

    为什么必须门禁：联网抓取的安全边界（开关/白名单/全网限额/私有IP拒绝）
    全在 WebPolicy 纯函数里。若某个新插件直接拿 IHttpClient 发请求而不过闸门，
    白名单就形同虚设——用户配的域名限制被静默绕过，且数据外发不受控。
    判据（机械可判）：
      · features/ 下凡 include IHttpClient.h / HttpClient.h 的 .cpp，
        同文件必须出现 evaluateWebUrl / matchAllowlistEntry / WebPolicy 调用；
      · 豁免：行内 `capability-allow B10: ≥6字理由`（如纯本地回环测试桩）。
    integration/ 层是基建本身（HttpClient/飞书后端），不在本门禁范围——
    它们的服务对象各有自己的授权边界（飞书 OAuth），与"任意网页抓取"不同。
    """
    feat = os.path.join(ROOT, "features")
    bad = []
    for dirpath, _, filenames in os.walk(feat):
        for fn in filenames:
            if not fn.endswith(".cpp"):
                continue
            path = os.path.join(dirpath, fn)
            text = read(path)
            rel = os.path.relpath(path, ROOT).replace(os.sep, "/")
            uses_http = ("integration/IHttpClient.h" in text
                         or "integration/HttpClient.h" in text)
            if not uses_http:
                continue
            has_gate = ("evaluateWebUrl" in text or "matchAllowlistEntry" in text
                        or "WebPolicy" in text)
            exempt = re.search(r"capability-allow B10:\s*(.{6,})", text)
            if not has_gate and not exempt:
                bad.append(f"{rel} 使用 HttpClient 但未经 WebPolicy 闸门 "
                           f"—— 白名单/开关/限额会被绕过（D-101）")
    if bad:
        errors.append("B10 网络出口未过闸门：\n     " + "\n     ".join(bad))
    else:
        print("  ✅ B10 网络出口均经 WebPolicy 闸门（或豁免有据）")


def check_b11_no_vendor_lockin(errors):
    """B11（D-102 / G-GENERIC）：工程内不得出现具体站点/产品名（用户明令）。

    用户原话：代码和测试里不得包含具体站点产品名，只能用户去配置（原话见 D-102）
    整个工程都不要有该站点字样。
    产品必须站点无关：具体站点的适配（API 映射/鉴权方式）只能由用户在
    设置页配置，代码/测试/文档不得内置任何具体站点名。
    判据：全仓文本文件（排除 build/.git/二进制）扫描禁词表；
    豁免：行内 `capability-allow B11: ≥6字理由`（如引用用户原话的指令台账）。
    """
    # 禁词表本身也不写站点名（用户要求全工程零残留）：用拼接构造
    BANNED = ["con" + "fluence", "marvel" + "stonemed"]
    exts = (".cpp", ".h", ".qml", ".py", ".md", ".txt", ".json", ".iss", ".ps1", ".qrc")
    bad = []
    for dirpath, dirnames, filenames in os.walk(ROOT):
        dirnames[:] = [d for d in dirnames if d not in (".git", "build-ninja", "build-debug", "dist")]
        for fn in filenames:
            if not fn.endswith(exts):
                continue
            path = os.path.join(dirpath, fn)
            try:
                text = read(path)
            except Exception:
                continue
            rel = os.path.relpath(path, ROOT).replace(os.sep, "/")
            low = text.lower()
            for word in BANNED:
                if word in low:
                    # 指令台账引用用户原话可豁免（行内标记）
                    if re.search(r"capability-allow B11:\s*.{6,}", text):
                        continue
                    bad.append(f"{rel} 含具体站点名「{word}」—— 产品必须站点无关，适配只能用户配置（D-102）")
                    break
    if bad:
        errors.append("B11 站点名残留：\n     " + "\n     ".join(bad[:10]))
    else:
        print("  ✅ B11 工程零具体站点名（站点适配全由用户配置）")


def _secret_patterns():
    """B12 凭据形态模式（拼接构造，门禁自身不残留可被误扫的真串形态）。

    三类判据（都要求足够长度，避免把占位符/短词误报）：
      ① 已知令牌前缀 + ≥10 位随机串（ghp_ / github_pat_ / glpat- / xoxb- / AKIA / sk-）；
      ② 敏感键赋值 ≥16 位字母数字串（token/secret/password/apiKey 等 = "..."）；
      ③ Bearer/Basic/token 后跟 ≥20 位连续字母数字串（裸凭据）。
    占位符（<token>、%1、dry-run-placeholder 含连字符短横）不命中②③的纯字母数字要求。
    """
    # sk- 须后接 ≥20 位纯字母数字（真密钥形态）；desk-pet-progress 这类含连字符的
    # 文件名/路径不是密钥，排除（实测误报根因：sk- 裸前缀命中 desk-pet-…）。
    pfx = ["gh" + "p_", "github" + "_pat_", "gl" + "pat-", "xo" + "xb-", "AK" + "IA"]
    p1 = re.compile(r"(?:(?:" + "|".join(re.escape(p) for p in pfx) + r")[A-Za-z0-9_\-]{10,}"
                    r"|s" + r"k-[A-Za-z0-9]{20,})")
    p2 = re.compile(
        r"(?i)(?:api_?key|apikey|secret|password|passwd|access_?token|auth_?token|app_?secret|"
        r"client_?secret|private_?token|gh_token|token)[a-z_]*[\"']?\s*[:=]\s*[\"'][A-Za-z0-9_]{16,}[\"']")
    p3 = re.compile(r"(?:Bearer|Basic|token)\s+[A-Za-z0-9_\-]{20,}")
    return [p1, p2, p3]


def check_b12_no_secrets(errors):
    """B12（D-108 / G-SECRET）：凭据形态串在代码/测试/文档/脚本零残留。

    用户明令：「隐私信息不要放在代码里面……比如token这些东西，我们规则文档也不要出现」。
    令牌本体只存 Windows 凭据管理器（R7）；仓库里任何文件不得含真凭据形态串。
    判据：全仓文本扫三类模式（见 _secret_patterns）；
    豁免：行内 `secret-allow B12: ≥6字理由`（测试假凭证/演练占位符/门禁判据描述）。
    负向：--self-check 注入假串必红（见 main）。
    """
    pats = _secret_patterns()
    exts = (".cpp", ".h", ".qml", ".py", ".md", ".txt", ".json", ".iss", ".ps1", ".qrc", ".sh")
    bad = []
    for dirpath, dirnames, filenames in os.walk(ROOT):
        dirnames[:] = [d for d in dirnames
                       if d not in (".git", "build-ninja", "build-debug", "dist", "__pycache__")]
        for fn in filenames:
            if not fn.endswith(exts):
                continue
            path = os.path.join(dirpath, fn)
            try:
                text = read(path)
            except Exception:
                continue
            rel = os.path.relpath(path, ROOT).replace(os.sep, "/")
            for i, line in enumerate(text.split("\n")):
                if re.search(r"secret-allow B12:\s*.{6,}", line):
                    continue
                for p in pats:
                    m = p.search(line)
                    if m:
                        bad.append(f"{rel}:{i+1} 含凭据形态串「{m.group(0)[:12]}…」"
                                   f"—— 令牌/密钥只进凭据管理器，不得入库（D-108）")
                        break
    if bad:
        errors.append("B12 凭据残留：\n     " + "\n     ".join(bad[:10]))
    else:
        print("  ✅ B12 工程零凭据形态串（令牌/密钥只进凭据管理器，R7）")


def check_b13_capability_routing(errors):
    """B13（D-108 / G-ROUTE；D-109 扩展）：能力路由规则机械守四件事。

    用户明令：「它怎么知道该匹配哪个里面的内容，这个需要写一套规则，后期开发功能
    也需要设置门禁，优先我们自己配置的能力去查询」。截图实证：已配令牌但模型声称
    「没有配置/没有检索权限」——根因是对话上下文从未注入真实已配能力。
    D-109 用户追加：「什么场景全网搜/配置网站搜索/先站内再站外/查AI，得理解多层含义」。
    判据（机械可判）：
      ① 路由表 docs/dev/CAPABILITY-ROUTING.md 工具覆盖表覆盖全部注册工具（漏一个即红）；
      ② kSystemPrompt 含路由优先级关键句（能力路由优先级 / 用户自配能力优先 / 不得声称）
         + 搜索场景多层语义关键句（四层语义 / 站内搜 / 全网搜 / 冒充）；
      ③ buildContext 注入 kCapabilityCtx，且组合根接线 setCapabilityContextProvider，
         上下文提供者覆盖源（webTokenHosts/web.searchKey/ruleDir/飞书 isConnected）；
      ④ 路由表含搜索场景决策树（全网搜/站内搜/先站内后站外/查AI 四场景登记）。
    """
    route_path = os.path.join(ROOT, "docs", "dev", "CAPABILITY-ROUTING.md")
    if not os.path.isfile(route_path):
        errors.append("B13 缺路由唯一事实源 docs/dev/CAPABILITY-ROUTING.md（D-108）")
        return
    route = read(route_path)
    # ① 路由表覆盖全部注册工具
    registered = set()
    for d in ("core", "features"):
        base = os.path.join(ROOT, d)
        if not os.path.isdir(base):
            continue
        for dirpath, _, filenames in os.walk(base):
            for fn in filenames:
                if fn.endswith(".cpp"):
                    text = read(os.path.join(dirpath, fn))
                    registered |= set(re.findall(r'\.name\s*=\s*QStringLiteral\("([a-z_]+)"\)', text))
    missing = sorted(t for t in registered if f"| {t} |" not in route)
    if missing:
        errors.append(f"B13 路由表漏登工具：{', '.join(missing)} —— 新增工具必须补 CAPABILITY-ROUTING 工具覆盖表（D-108）")
    # ② 提示词含优先级关键句 + 搜索多层语义关键句
    tc = read("interfaces/TextCatalog.cpp")
    for kw in ("能力路由优先级", "用户自配能力优先", "不得声称"):
        if kw not in tc:
            errors.append(f"B13 kSystemPrompt 缺路由关键句「{kw}」（D-108：模型须知道优先级且不得否认已配能力）")
    for kw in ("四层语义", "站内搜", "全网搜", "冒充", "全网开关"):
        if kw not in tc:
            errors.append(f"B13 kSystemPrompt 缺搜索场景关键句「{kw}」（D-109：须区分全网/站内/先站内后站外/查AI+开关范围）")
    # ③ 上下文注入 + 组合根接线 + 源覆盖
    conv = read("features/conversation/ConversationExtension.cpp")
    if "kCapabilityCtx" not in conv:
        errors.append("B13 buildContext 未注入 kCapabilityCtx（模型看不见真实配置=配了等于没配，D-108）")
    core = read("core/AppCore.cpp")
    if "setCapabilityContextProvider" not in core:
        errors.append("B13 组合根未接线 setCapabilityContextProvider（D-108）")
    for src in ("webTokenHosts", "web.searchKey", "webOpenNet", "ruleDir", "isConnected"):
        if src not in core:
            errors.append(f"B13 能力上下文缺源「{src}」（源：令牌站点/搜索Key/全网开关/规则目录/飞书，D-108/D-109）")
    # ④ 路由表含搜索场景决策树（四场景）+ 全网开关范围
    for kw in ("全网搜", "站内", "先站内", "查 AI", "全网开关"):
        if kw not in route:
            errors.append(f"B13 路由表缺搜索场景「{kw}」（D-109：决策树须登记四场景+开关范围）")
    if not any(e.startswith("B13") for e in errors):
        print(f"  ✅ B13 能力路由齐全（路由表覆盖 {len(registered)} 工具 + 提示词优先级/多层语义 + 上下文源注入 + 搜索决策树）")


def check_b14_storage_containment(errors):
    """B14（D-111 / G-STORAGE）：运行时文件/缓存一律进用户配置的保存根，禁外部目录。

    用户铁律（原话）：「我们程序所需的内容一定要在我们项目路径下……如果是运行
    生成的内容或者配置，需要在我们软件配置的保存路径下。这是铁律。」「运行时
    生成的缓存数据，永远存储在我们配置的保存路径下，这个是全局性的。」

    背景：旧实现把设置/对话/待办/学习表/连接状态/日志/贴图全写在 ~/.workbuddy/
    （宠物改名遗留，撞 WorkBuddy 自身目录）或系统 temp。D-111 收口到 DataPaths
    唯一事实源（保存根 = 设置页「保存路径」，默认 %LOCALAPPDATA%/DeskMate）。

    判据（机械可判，只扫产品代码 app/core/platform/integration/features）：
      · 不得自行拼 QDir::homePath() + "/.workbuddy"（旧目录）作运行时存储；
      · 不得用 QDir::temp()/tempPath()/QStandardPaths::writableLocation 作运行时落盘；
      · 取运行时路径必须经 DataPaths::（唯一事实源）。
    豁免：
      · 行内 `storage-allow B14: ≥6字理由`（跨产品读取 WorkBuddy 输出等）；
      · platform/DataPaths.cpp 自身（唯一锚点 bootstrapDir + 迁移源 legacyDir，
        它**就是**收口实现，允许出现 homePath/.workbuddy 字样）。
    测试代码（tools/）不在本门禁范围——单测用 QTemporaryDir 注入路径属预期。
    """
    PRODUCT_DIRS = ("app", "core", "platform", "integration", "features")
    # 外部落盘形态（运行时存储不得用这些自拼路径）
    patterns = [
        (re.compile(r'homePath\(\)\s*\+\s*QStringLiteral\("/\.workbuddy'), "自拼 ~/.workbuddy 旧目录"),
        (re.compile(r'homePath\(\)\s*\+\s*"/\.workbuddy'), "自拼 ~/.workbuddy 旧目录"),
        (re.compile(r'QDir::temp\(\)'), "系统 temp 目录"),
        (re.compile(r'QDir::tempPath\(\)'), "系统 temp 目录"),
        (re.compile(r'QStandardPaths::writableLocation'), "QStandardPaths 可写位置"),
    ]
    bad = []
    for d in PRODUCT_DIRS:
        base = os.path.join(ROOT, d)
        if not os.path.isdir(base):
            continue
        for dirpath, _, filenames in os.walk(base):
            for fn in filenames:
                if not fn.endswith((".cpp", ".h")):
                    continue
                path = os.path.join(dirpath, fn)
                rel = os.path.relpath(path, ROOT).replace(os.sep, "/")
                # DataPaths 自身是收口实现（锚点+迁移源），豁免。
                if rel == "platform/DataPaths.cpp" or rel == "platform/DataPaths.h":
                    continue
                text = read(path)
                raw_lines = text.splitlines()
                # 剥注释行再判（注释里解释旧路径/豁免理由是合法的），但保留行号映射。
                code_lines = [(i, ln) for i, ln in enumerate(raw_lines)
                              if not ln.strip().startswith("//")]
                code = "\n".join(ln for _, ln in code_lines)
                for pat, why in patterns:
                    for m in pat.finditer(code):
                        # 命中在剥注释后的第 N 行 → 映射回原始行号，取原始上下文判豁免。
                        code_line_no = code[:m.start()].count("\n")
                        orig_no = code_lines[code_line_no][0]
                        ctx = "\n".join(raw_lines[max(0, orig_no - 1):orig_no + 1])
                        if re.search(r"storage-allow B14:\s*.{6,}", ctx):
                            continue
                        bad.append(f"{rel}:{orig_no + 1} 用「{why}」作运行时落盘 —— 必须经 DataPaths 进保存根（D-111）")
                        break
    if bad:
        errors.append("B14 运行时存储未收口到保存根：\n     " + "\n     ".join(bad))
    else:
        print("  ✅ B14 运行时文件/缓存一律经 DataPaths 进保存根（外部目录零残留，跨产品读取豁免有据）")


def check_b9_tool_category(errors):
    """B9（D-100 / G-CAT）：每个工具必须声明功能页分类，且属于统一分类集合。

    为什么必须门禁（用户原话）：
      「功能页面现在功能分类感觉像堆叠而成，缺乏清晰规则……确保后续新增功能能
       按同一规则自动归入对应分类」。
      功能页条目不再手写——FeatureManual 按 ToolSpec.category 把工具自动归入
      对应分类；若新工具忘了声明 category（或写了个不存在的 id），它就会在
      功能页上**静默消失**（用户不知道有这个能力）。
      这与 B7「没注册 = 对用户不存在」是同一类失败模式，故机械拦住：
        · 合法分类集合 = FeatureManual::categories() 的五个 id（todo/files/feishu/task/web），
          与 QML 图标映射、DELIVERY 同一份口径；
        · 每个注册工具（registerTool(var) 所在的同名声明）必须同文件有
          `var.category = QStringLiteral("...")`，缺失或非法即红；
        · 豁免：行内 `capability-allow B9: ≥6字理由`（当前无需豁免）。
    """
    VALID_CATEGORIES = {"todo", "files", "feishu", "task", "web"}

    specs = {}   # toolName -> (category值 or None, 文件, 变量名)
    for d in ("core", "features"):
        base = os.path.join(ROOT, d)
        if not os.path.isdir(base):
            continue
        for dirpath, _, filenames in os.walk(base):
            for fn in filenames:
                if not fn.endswith(".cpp"):
                    continue
                path = os.path.join(dirpath, fn)
                text = read(path)
                rel = os.path.relpath(path, ROOT).replace(os.sep, "/")
                for m in re.finditer(r'(\w+)\.name\s*=\s*QStringLiteral\("([a-z_]+)"\)', text):
                    var, tool = m.group(1), m.group(2)
                    cm = re.search(rf'\b{var}\.category\s*=\s*QStringLiteral\("([a-z-]+)"\)', text)
                    specs[tool] = (cm.group(1) if cm else None, rel, var)

    bad = []
    for tool, (cat, rel, var) in sorted(specs.items()):
        if cat is None:
            bad.append(f"{rel} 工具 {tool} 未声明 category —— 功能页上会静默消失（B9 强制）")
        elif cat not in VALID_CATEGORIES:
            bad.append(f"{rel} 工具 {tool} 的 category=\"{cat}\" 不在统一分类集合 "
                       f"{sorted(VALID_CATEGORIES)} 内")
    if bad:
        errors.append("B9 工具分类缺失/非法（功能页自动归位依赖它）：\n     " + "\n     ".join(bad))
    else:
        print(f"  ✅ B9 工具分类声明齐全（{len(specs)} 个工具 → {len(VALID_CATEGORIES)} 类统一归位）")


def check_b7_tool_coverage(errors):
    """B7（D-97 / G-TOOL）：面向用户的能力必须注册为工具，否则模型看不见它。

    为什么必须门禁（用户实测的真实事故）：
      飞书考勤能力早就实现了（FeishuOAuthBackend 真调 attendance/v1/user_tasks/query），
      但它只走 m_feishuBridge 关键词桥，**不在 CapabilityBus 注册表里**。
      而 buildToolsJson() 只声明注册表里的工具，于是模型看到的清单只有四个，
      它回答「我没有能拉取飞书打卡数据的工具」**是实话**；更糟的是它先编了个
      1220001 错误码假装取过数。用户因此拿不到工时，还被误导去查授权。
      → 能力存在 ≠ 模型能用。**没注册 = 对用户不存在**。

    判据（机械可判）：
      ① 能力清单 CAPABILITY_TOOL_MAP 里每条面向用户的能力，必须有对应 registerTool；
      ② 新增 features/<模块>/ 目录时，必须在清单里登记（做了工具 or 明确豁免）。
      豁免：行内 `capability-allow B7: ≥6字理由`（纯内部模块，如 manual 只供 QML 渲染）。
    """
    # 面向用户的能力 → 期望的工具名（None = 该模块豁免，需写明理由）
    CAPABILITY_TOOL_MAP = {
        "localfiles": ["read_file", "list_dir", "write_file"],   # D-103 写入
        "todo": ["create_todo", "list_todos", "complete_todo", "remove_todo"],
        "feishu": ["query_feishu"],
        "workbuddy": ["list_tasks"],
        "webread": ["fetch_url", "search_site", "web_search"],   # D-101 网页直读；D-108 站内检索；D-109 全网搜索
        "rules": ["match_rule"],   # D-103 外部规则文件名匹配
        # 豁免：只给 QML 提供手册数据，不是用户可对话调用的能力
        "manual": None,
        # 豁免：对话本身是宿主，不是被调用的能力
        "conversation": None,
    }
    EXEMPT_REASON = {
        "manual": "只向 QML 功能页提供手册数据，无对话调用语义",
        "conversation": "对话宿主自身，不是被模型调用的能力",
    }

    # 收集全仓已注册的工具名
    registered = set()
    for d in ("core", "features"):
        base = os.path.join(ROOT, d)
        if not os.path.isdir(base):
            continue
        for dirpath, _, filenames in os.walk(base):
            for fn in filenames:
                if not fn.endswith(".cpp"):
                    continue
                text = read(os.path.join(dirpath, fn))
                # ToolSpec.name = QStringLiteral("xxx") 形式
                for m in re.finditer(r'\.name\s*=\s*QStringLiteral\("([a-z_]+)"\)', text):
                    registered.add(m.group(1))

    feat_dir = os.path.join(ROOT, "features")
    modules = sorted(d for d in os.listdir(feat_dir)
                     if os.path.isdir(os.path.join(feat_dir, d)))

    missing_mod = [m for m in modules if m not in CAPABILITY_TOOL_MAP]
    if missing_mod:
        errors.append(
            f"B7 新增模块未在能力→工具清单登记：{', '.join(missing_mod)} "
            f"—— 新增功能必须注册为工具（或在 check_b7_tool_coverage 里写明豁免理由），"
            f"否则模型看不见它（D-97 飞书事故）")

    missing_tools = []
    for mod, tools in CAPABILITY_TOOL_MAP.items():
        if tools is None:
            if mod not in EXEMPT_REASON:
                errors.append(f"B7 模块 {mod} 标了豁免但没写理由（EXEMPT_REASON）")
            continue
        for t in tools:
            if t not in registered:
                missing_tools.append(f"{mod} 缺工具 {t}")
    if missing_tools:
        errors.append("B7 面向用户的能力未注册为工具（模型看不见 = 对用户不存在）：\n     "
                      + "\n     ".join(missing_tools))

    if not any(e.startswith("B7") for e in errors):
        n = sum(len(v) for v in CAPABILITY_TOOL_MAP.values() if v)
        print(f"  ✅ B7 能力→工具覆盖齐全（{n} 个工具，{len(EXEMPT_REASON)} 个模块豁免有据）")


def check_b6_intent_decl(errors):
    """B6（D-95 / G-INTENT）：新注册工具必须声明 synonyms≥1 + examples≥1。

    为什么门禁：意图匹配层（IntentResolver）靠 synonyms/examples 纳入新工具。
    若新插件注册工具却不声明，匹配层无法理解它 → 漏匹配。机械可判：
    扫 registerTool(var) 调用，检查同文件内 var.synonyms / var.examples 是否有赋值。
    豁免：行内 capability-allow B6 + ≥6字理由（如纯内部工具不面向用户）。

    B6b（D-125 / T-1015，INTENT-MATCHING.md 方向A）：synonyms 禁单字词。
    单字同义词（读/看/写/存/任务…）脱离语境也极常用，contains 命中即 0.9 执行
    是误匹配最大来源（D-56 准入标准推广到全部词表）。后期拓展新工具必须遵循：
    同义词一律 ≥2 字；确需单字须行内 capability-allow B6b + ≥6字理由。
    """
    src_dirs = ["core", "features"]
    pat_call = re.compile(r"registerTool\(\s*(\w+)\s*\)")
    found_any = False
    for d in src_dirs:
        base = os.path.join(ROOT, d)
        if not os.path.isdir(base):
            continue
        for dirpath, _, filenames in os.walk(base):
            for fn in filenames:
                if not fn.endswith(".cpp"):
                    continue
                path = os.path.join(dirpath, fn)
                text = read(path)
                lines = text.split("\n")
                for i, line in enumerate(lines):
                    m = pat_call.search(line)
                    if not m:
                        continue
                    var = m.group(1)
                    # 豁免
                    if "capability-allow B6" in line or (i > 0 and "capability-allow B6" in lines[i - 1]):
                        continue
                    found_any = True
                    has_syn = re.search(rf"\b{var}\.synonyms\s*=", text)
                    has_ex = re.search(rf"\b{var}\.examples\s*=", text)
                    rel = os.path.relpath(path, ROOT).replace(os.sep, "/")
                    if not has_syn:
                        errors.append(f"B6 {rel}:{i+1} 工具 {var} 缺 synonyms 声明（G-INTENT：意图匹配需同义语料）")
                    if not has_ex:
                        errors.append(f"B6 {rel}:{i+1} 工具 {var} 缺 examples 声明（G-INTENT：菜单/兜底需真实示例）")
                    # B6b：synonyms 赋值块里的单字 QStringLiteral 词
                    syn_m = re.search(rf"\b{var}\.synonyms\s*=\s*QStringList\{{(.*?)\}}", text, re.S)
                    if syn_m:
                        block = syn_m.group(1)
                        block_start_line = text[:syn_m.start()].count("\n")
                        exempt = False
                        for ln in range(max(0, block_start_line - 1),
                                        min(len(lines), block_start_line + block.count("\n") + 2)):
                            if "capability-allow B6b" in lines[ln]:
                                exempt = True
                                break
                        if not exempt:
                            singles = [w for w in re.findall(r'QStringLiteral\("([^"]+)"\)', block)
                                       if len(w) == 1]
                            if singles:
                                errors.append(
                                    f"B6b {rel}:{block_start_line+1} 工具 {var} synonyms 含单字词 "
                                    f"{'、'.join(singles)}（D-125：单字同义词误匹配面大，须 ≥2 字或行内豁免）")
    if found_any and not any(e.startswith("B6") for e in errors):
        print("  ✅ B6 工具意图语料声明齐全（synonyms/examples，G-INTENT；B6b 无单字词）")


def b6b_single_word_hit(sample):
    """B6b 判据核心（供 --self-check 负向验证）：synonyms 块含单字词即命中。"""
    syn_m = re.search(r"\.synonyms\s*=\s*QStringList\{(.*?)\}", sample, re.S)
    if not syn_m:
        return False
    return any(len(w) == 1 for w in re.findall(r'QStringLiteral\("([^"]+)"\)', syn_m.group(1)))


def check_b4_index(errors):
    """B4：DIRECTIVES 索引最大号=正文最大号；REQ 必须被 ROADMAP 索引收录。"""
    d = read("docs/DIRECTIVES.md")
    body_max = max((int(n) for n in re.findall(r"^### D-(\d+)", d, re.M)), default=0)
    idx_start = d.find("## 一、指令索引")
    idx_end = d.find("\n## ", idx_start + 10) if idx_start >= 0 else -1
    idx_seg = d[idx_start:idx_end] if idx_start >= 0 and idx_end > idx_start else ""
    idx_nums = []
    for m in re.finditer(r"D-(\d+)(?:\s*~\s*D-(\d+))?", idx_seg):
        idx_nums.append(int(m.group(1)))
        if m.group(2):
            idx_nums.append(int(m.group(2)))
    idx_max = max(idx_nums, default=0)
    if idx_max < body_max:
        errors.append(f"B4 DIRECTIVES 索引最大号 D-{idx_max} < 正文最大号 D-{body_max}（索引漏收）")

    roadmap = read("docs/dev/ROADMAP.md")
    req_dir = os.path.join(ROOT, "docs", "dev", "requirements")
    missing = []
    for fn in os.listdir(req_dir):
        m = re.match(r"(REQ-\d+)-", fn)
        if m and m.group(1) not in roadmap:
            missing.append(m.group(1))
    if missing:
        errors.append(f"B4 需求单未被 ROADMAP 索引收录：{', '.join(missing)}")
    if idx_max >= body_max and not missing:
        print(f"  ✅ B4 索引收录一致（DIRECTIVES 至 D-{body_max}，REQ 全收录）")


# B5b 能力事实短语判据（T-956 / D-82 扩展）：
# 文档若以**现在时**断言某能力「零调用/无出口」，但代码已有调用方/出口，即漂移。
# 每条 = (正则, 代码验证函数, 能力名)。验证函数返回 True 表示能力已接通（文档说没有=漂移）。
def _alltasks_has_caller():
    """allTasks() 是否有真实调用方（排除定义处与注释）。"""
    for d in ("core", "features", "app"):
        base = os.path.join(ROOT, d)
        for root, _, files in os.walk(base):
            for fn in files:
                if not fn.endswith(".cpp"):
                    continue
                p = os.path.join(root, fn)
                with io.open(p, encoding="utf-8") as f:
                    for line in f:
                        s = line.strip()
                        if s.startswith("//") or s.startswith("*"):
                            continue
                        # 排除定义行（QList<TaskInfo> CapabilityBus::allTasks）
                        if "allTasks()" in line and "::allTasks" not in line:
                            return True
    return False


def _notify_has_subscriber():
    """notificationPosted 是否有 connect 订阅者。"""
    for d in ("core", "app"):
        base = os.path.join(ROOT, d)
        for root, _, files in os.walk(base):
            for fn in files:
                if fn.endswith(".cpp"):
                    with io.open(os.path.join(root, fn), encoding="utf-8") as f:
                        t = f.read()
                    if re.search(r"connect\([^;]*notificationPosted", t, re.S):
                        return True
    return False


# 历史叙述标记：含这些词的行是「讲过去/已修复」，不算现在时断言。
_B5_HISTORY_MARKERS = ("已接通", "已修", "已交付", "已解决", "已补回", "已删",
                       "T-288 起", "T-946 接通", "原", "曾", "历史", "此前",
                       "之前", "旧", "拆出", "改验收", "校正时", "~~")

# B5c 专用历史标记（T-960）：只含真正「讲过去」的词，**不含完成态词**
# （已交付/已修/已解决是反向判据要抓的目标，不能豁免）。
_B5C_HISTORY_MARKERS = ("原", "曾", "历史", "此前", "之前", "旧", "拆出",
                        "改验收", "校正时", "T-288 起", "~~", "当年", "最初")

B5_FACT_CHECKS = (
    (r"allTasks\(\)[^。\n]{0,30}零调用", _alltasks_has_caller, "allTasks 调用方"),
    (r"零调用方[^。\n]{0,20}allTasks", _alltasks_has_caller, "allTasks 调用方"),
    (r"没有[^。\n]{0,12}查询任务的命令", _alltasks_has_caller, "任务查询命令"),
    (r"任务数据[^。\n]{0,20}没有界面出口", _alltasks_has_caller, "任务对话出口"),
    (r"notificationPosted[^。\n]{0,20}零订阅", _notify_has_subscriber, "通知订阅"),
)


def check_b5_writeback(errors):
    """B5：修复后回写语境对账（T-956 扩展为全文档 + 能力事实短语）。

    B5a 已交付任务编号不得出现在 GUIDE「还没做的」缺失语境行（原判据保留）。
    B5b 能力事实短语：文档以现在时断言「零调用/无出口」但代码已接通 → 漂移。
        扫描 GUIDE/README/DELIVERY/TESTING/ARCHITECTURE/TASKS 正文；
        历史叙述行（含「已接通/原/曾/T-xxx 起」等标记）豁免——讲过去不算漂移。
        TASKS 已交付行的**标题列**是缺陷原描述（历史），整行按历史叙述豁免。
    """
    tasks = read("docs/dev/TASKS.md")
    delivered = set()
    for line in tasks.split("\n"):
        m = re.match(r"\|\s*(T-\d+)\s*\|", line)
        if m:
            cells = [c.strip() for c in line.split("|")]
            if len(cells) > 6 and "已交付" in cells[6]:
                delivered.add(m.group(1))

    # ---- B5a：GUIDE「还没做的」节缺失语境（原判据）----
    guide = read("AI_WORK_GUIDE.md")
    seg_start = guide.find("### 还没做的")
    seg_end = guide.find("\n---", seg_start) if seg_start >= 0 else -1
    found = []
    if seg_start >= 0 and seg_end > seg_start:
        seg = guide[seg_start:seg_end]
        for line in seg.split("\n"):
            if "~~" in line:
                continue
            for tid in re.findall(r"T-\d+", line):
                if tid in delivered and ("缺失" in line or "不可达" in line or "没有" in line):
                    found.append(f"{tid}：{line.strip()[:60]}")
    if found:
        errors.append(f"B5a 已交付任务仍在「还没做的」缺失语境：{'；'.join(found)}")

    # ---- B5b：能力事实短语（全文档现在时断言 vs 代码事实）----
    scan_files = ("AI_WORK_GUIDE.md", "README.md", "docs/test/DELIVERY.md",
                  "docs/test/TESTING.md", "docs/dev/ARCHITECTURE.md",
                  "docs/dev/TASKS.md")
    drift = []
    for rel in scan_files:
        try:
            text = read(rel)
        except OSError:
            continue
        for ln, line in enumerate(text.split("\n"), 1):
            # 历史叙述行豁免
            if any(mk in line for mk in _B5_HISTORY_MARKERS):
                continue
            # TASKS 任务行：标题列是缺陷原描述（历史），整行豁免
            if rel.endswith("TASKS.md") and re.match(r"\|\s*T-\d+\s*\|", line):
                continue
            for pat, verifier, cap in B5_FACT_CHECKS:
                if re.search(pat, line) and verifier():
                    drift.append(f"{rel}:{ln} [{cap}] {line.strip()[:50]}")
    if drift:
        errors.append(f"B5b 能力事实漂移（文档说没有、代码已接通）：{'；'.join(drift)}")

    # ---- B5c：任务状态一致性（T-960 / D-83）----
    # 根因：T-902 在 GUIDE L82 说「已修」、L264/L425 说「未修」；T-227/T-902 代码已修
    # 但任务行仍标「提出」。同一任务号的状态描述散落多处、无对账 → 反复漂移。
    # 判据：以 TASKS 状态列为唯一事实源——
    #   · 状态=已交付/已撤销 的任务，全仓不得以**现在时**说它「未修/未做/尚未/仍缺/待修」；
    #   · 状态=提出/排期/待确认/开发中 的任务，全仓不得说它「已修/已交付/已完成/已解决」。
    # 历史叙述行豁免（讲过去不算现在时断言）；TASKS 任务行本身豁免（状态列是事实源，
    #   标题列是缺陷原描述）；划掉行（~~）豁免。
    status_map = {}
    for line in tasks.split("\n"):
        m = re.match(r"\|\s*(T-\d+)\s*\|", line)
        if m:
            cells = [c.strip() for c in line.split("|")]
            if len(cells) > 6:
                st = cells[6].replace("*", "").strip()
                st = re.sub(r"[（(].*?[）)]", "", st).strip().split("·")[0].strip()
                status_map[m.group(1)] = st
    done_states = ("已交付", "已撤销")
    open_states = ("提出", "排期", "待确认", "开发中", "已评审", "方案待评估")
    # 现在时「未完成」短语 / 「已完成」短语
    undone_pat = re.compile(r"(未修|未做|尚未|仍缺|待修|还没修|还没做|未实现|缺陷仍在|未迁入|未搬)")
    done_pat = re.compile(r"(已修|已交付|已完成|已解决|已补回|已接通|已实现)")
    c_scan = ("AI_WORK_GUIDE.md", "README.md", "docs/test/DELIVERY.md",
              "docs/test/TESTING.md", "docs/dev/ARCHITECTURE.md",
              "docs/dev/WORKFLOW.md", "docs/dev/ROADMAP.md", "docs/dev/ICONS.md")
    c_drift = []
    for rel in c_scan:
        try:
            text = read(rel)
        except OSError:
            continue
        for ln, line in enumerate(text.split("\n"), 1):
            if "~~" in line:
                continue
            # B5c 用独立历史标记：不能含「已交付/已修/已解决」等完成态词——
            # 那正是反向判据（提出任务被说已交付）要抓的，被 B5b 的标记豁免会漏。
            if any(mk in line for mk in _B5C_HISTORY_MARKERS):
                continue
            # 短语必须紧邻任务号（同一子句，间隔≤25字）——一行可能列多个任务号
            # （如 J3 的 T-206/T-286/T-941），而「清空未迁入」是无任务号的独立待办，
            # 不能挂到这些已交付任务上。只查「T-xxx …短语」或「短语… T-xxx」紧邻情形。
            for m in re.finditer(r"T-\d+", line):
                tid = m.group(0)
                st = status_map.get(tid)
                if not st:
                    continue
                # 任务号后/前 25 字内，且**不跨子句边界**（| 。 ； 换行即截断）——
                # 「T-941）；清空未迁入」的「；」之后是另一件事，不能挂到 T-941 上。
                def _clause(s, reverse=False):
                    cut = len(s)
                    for sep in ("|", "。", "；", "\n"):
                        i = s.find(sep)
                        if i >= 0:
                            cut = min(cut, i)
                    return s[:cut]
                after = _clause(line[m.end():m.end()+25])
                before_raw = line[max(0, m.start()-25):m.start()]
                # 前向取最后一个分隔符之后的部分
                cut = 0
                for sep in ("|", "。", "；", "\n"):
                    i = before_raw.rfind(sep)
                    if i >= 0:
                        cut = max(cut, i+1)
                before = before_raw[cut:]
                window = before + " " + after
                if st in done_states and undone_pat.search(window):
                    c_drift.append(f"{rel}:{ln} {tid} 状态={st} 却说未修/未做：{line.strip()[:45]}")
                elif st in open_states and done_pat.search(window):
                    c_drift.append(f"{rel}:{ln} {tid} 状态={st} 却说已修/已交付：{line.strip()[:45]}")
    if c_drift:
        errors.append(f"B5c 任务状态与叙述不一致：{'；'.join(c_drift)}")

    if not found and not drift and not c_drift:
        print("  ✅ B5 修复回写语境一致（缺失语境 + 能力事实短语 + 任务状态一致性，全文档）")


def self_check():
    """B12 负向验证：注入假凭据串必红，删后必绿（D-46：恒真条件不是判据）。"""
    import tempfile
    pats = _secret_patterns()
    fake = "gh" + "p_" + "A1b2C3d4E5f6G7h8I9j0K1l2M3n4O5p6"
    hit = any(p.search(fake) for p in pats)
    print(f"  负向：注入假令牌前缀串 → {'命中（门禁会红）✅' if hit else '未命中（门禁失效）❌'}")
    fake2 = 'api' + 'Key = "' + "Z9y8X7w6V5u4T3s2R1q0" + '"'
    hit2 = any(p.search(fake2) for p in pats)
    print(f"  负向：注入赋值型假密钥 → {'命中 ✅' if hit2 else '未命中 ❌'}")
    placeholder = 'token = "<令牌>"'
    hit3 = any(p.search(placeholder) for p in pats)
    print(f"  正向：占位符 <令牌> → {'误命中 ❌' if hit3 else '不命中（不误报）✅'}")
    # B6b 负向（D-125）：synonyms 含单字词必红，≥2 字放行
    bad_syn = 'x.synonyms = QStringList{QStringLiteral("读"), QStringLiteral("打开")};'
    good_syn = 'x.synonyms = QStringList{QStringLiteral("读一下"), QStringLiteral("打开")};'
    hit4 = b6b_single_word_hit(bad_syn)
    hit5 = b6b_single_word_hit(good_syn)
    print(f"  负向：B6b 单字同义词「读」 → {'命中（门禁会红）✅' if hit4 else '未命中（门禁失效）❌'}")
    print(f"  正向：B6b ≥2字同义词「读一下」 → {'误命中 ❌' if hit5 else '不命中（不误报）✅'}")
    return 0 if (hit and hit2 and not hit3 and hit4 and not hit5) else 1


def main():
    bad = _cliargs.reject_unknown(sys.argv, script_name="check-capability-sync.py",
                                  max_positional=0, allow_flags=("--self-check",))
    if bad:
        return bad
    if "--self-check" in sys.argv:
        return self_check()
    print("能力声明↔实现 对账门禁（B1~B14）\n")
    errors = []
    check_b1_signals(errors)
    check_b2_qrc_reachable(errors)
    check_b3_icons(errors)
    check_b4_index(errors)
    check_b6_intent_decl(errors)
    check_b7_tool_coverage(errors)
    check_b8_result_flow(errors)
    check_b9_tool_category(errors)
    check_b10_net_gate(errors)
    check_b11_no_vendor_lockin(errors)
    check_b12_no_secrets(errors)
    check_b13_capability_routing(errors)
    check_b14_storage_containment(errors)
    check_b5_writeback(errors)
    print()
    if errors:
        print(f"❌ 发现 {len(errors)} 处能力声明漂移：")
        for e in errors:
            print(f"   - {e}")
        return 1
    print("✅ 能力声明↔实现 对账通过（信号/qrc/图标/索引/回写/工具分类/隐私零入库/能力路由）")
    return 0


if __name__ == "__main__":
    sys.exit(main())
