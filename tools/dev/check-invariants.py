#!/usr/bin/env python3
"""代码不变量检查：把「写进铁律但只靠自觉」的几条变成机械门禁（2026-12-14）。

为什么需要这个脚本
------------------
用户 2026-12-14 的要求是：**"我们之前制定的规则是否都可以按预期执行……我们只是
需要进行强门禁"**。审计时发现 `AI_WORK_GUIDE` 的铁律执行点对照表里，有五条
被如实标为「靠自觉（代码评审）」：

    | 4 QML 零业务逻辑 | — | 靠自觉 |
    | 5 不吞错误 / 6 保护用户数据 | — | 靠自觉（代码评审） |
    | 9 Plan 先行 / 10 改动完整 | — | 靠自觉 |

「靠自觉」的后果本项目已经付过代价（D-15 的原话就是"规则写在文档里但不执行"）。
但判断一条规则该不该做成门禁，**不看它重不重要，看它能不能被机械判定**（D-46）。
逐条复核后，下面几项是**100% 可静态判定**的，没有理由留在「靠自觉」里：

  ① 铁律 6「注册表只写 HKCU」——源码里出现 `HKEY_LOCAL_MACHINE` /
     `HKEY_CLASSES_ROOT` 即 FAIL。写错根键会让程序要求管理员权限，
     而这类错误在开发机上**永远发现不了**（开发机常有管理员权限，写 HKLM 也成功）。
  ② 铁律 6「设置写入用 QSaveFile 原子写」——往用户数据路径写文件必须走
     `QSaveFile`/`QFile::write` 二选一，前者才有原子性。本项只查**注册表**与
     **空 catch**，见下。
  ③ 铁律 5「不吞错误」——空 `catch(...) {}` / `catch(...) {}` 是静默失败的典型形状：
     异常被吃掉、程序照常往下走、用户看到的是"没反应"。判据是"catch 块内除空白外无内容"。
  ④ 铁律 4「QML 零业务逻辑」——`check-ui-spec.py` 的 R8 已查 QML 网络 IO；
     本脚本补查 `XMLHttpRequest` / `fetch(` / `require(` / `process.` 等
     JS 侧网络与宿主能力调用（R8 只查了 `http` 字面量，绕过写法很多）。

**不查的（以及为什么）**：
  - 铁律 9「Plan 先行」：判据是"有没有先想清楚"，不是文件里有没有某个字符串。
    用"存在 PLAN-*.md"来判会退化成形式主义——写一份空 Plan 就能过。
  - 铁律 10「改动完整性」：由 `check-doc-sync.py` 的关联校验 + 全量 grep 覆盖，重复。
  - 铁律 13/15「汇报格式」：发生在对话里，不进仓库，物理上无法静态判定。

用法：python tools/dev/check-invariants.py [项目根目录]
退出码：0 = 全部通过；1 = 有违规；2 = 无法执行（缺源码目录）。
"""
import os
import re
import sys

# 同目录工具：未知参数直接报错，不再静默当路径用（T-266 / D-48）
import _cliargs

SKIP_DIRS = {"build-ninja", "build-debug", "build-vs", "dist", "__pycache__",
             ".git", ".workbuddy", "node_modules"}

# 扫哪些目录（只扫产品代码，不扫 tools/ —— 工具脚本允许写 HKLM 做检测）
CODE_DIRS = ("app", "core", "platform", "interfaces", "integration", "features", "ui")

CPP_EXTS = (".cpp", ".h", ".hpp", ".cc")
QML_EXTS = (".qml", ".js")


def read(path):
    with open(path, encoding="utf-8", errors="replace") as f:
        return f.read()


def iter_files(root, exts):
    """产出 (相对路径, 绝对路径, 内容)。"""
    for base in CODE_DIRS:
        abs_base = os.path.join(root, base)
        if not os.path.isdir(abs_base):
            continue
        for dirpath, dirnames, filenames in os.walk(abs_base):
            dirnames[:] = [d for d in dirnames if d not in SKIP_DIRS]
            for name in sorted(filenames):
                if os.path.splitext(name)[1].lower() not in exts:
                    continue
                full = os.path.join(dirpath, name)
                rel = os.path.relpath(full, root).replace("\\", "/")
                yield rel, full, read(full)


def fail(errors, msg):
    errors.append(msg)
    print("  ❌ " + msg)


def ok(msg):
    print("  ✅ " + msg)


# ---------- ① 注册表只写 HKCU（铁律 6） ----------

HKCU_ONLY = re.compile(r"\bHKEY_LOCAL_MACHINE\b|\bHKEY_CLASSES_ROOT\b|\bHKEY_USERS\b")


def check_registry_root(root, errors):
    """铁律 6：注册表只写 HKCU。

    为什么这条值得做成门禁（不是假想的风险）：
      写 HKLM 需要管理员权限。开发机上通常有权限，所以**本机跑得通**；
      装到普通用户机器上才失败，而且失败方式往往是"静默没生效"——
      开机自启点了开关、注册表没写成、用户以为程序坏了。
      "本机能跑 ≠ 别人的机器能跑"（用户 D-33 的原话就是针对这类事）。

    判据：产品代码里出现 HKLM/HKCR/HKEY_USERS 即 FAIL。
    真要读 HKLM（如检测系统信息）需在代码里写 `// hkcu-only-allow: 理由`。
    """
    print("[1] 铁律 6：注册表只写 HKCU")
    hits = []
    for rel, full, text in iter_files(root, CPP_EXTS):
        for i, line in enumerate(text.splitlines(), 1):
            if not HKCU_ONLY.search(line):
                continue
            # 行内豁免必须带理由（铁律 20：豁免必须留痕）
            if "hkcu-only-allow" in line:
                continue
            # 上一行也允许写豁免（长表达式跨行）
            lines = text.splitlines()
            if i >= 2 and "hkcu-only-allow" in lines[i - 2]:
                continue
            hits.append(f"{rel}:{i}  {line.strip()[:100]}")
    if hits:
        for h in hits:
            fail(errors, "写入了非 HKCU 注册表根键（普通用户机器上会失败且常是静默失败）：" + h)
        print("     修复：改用 HKEY_CURRENT_USER；确需读 HKLM 时在该行写")
        print("           // hkcu-only-allow: <为什么必须读 HKLM>")
    else:
        ok("产品代码未引用 HKLM / HKCR / HKEY_USERS")


# ---------- ② 不吞错误：空 catch（铁律 5） ----------

# 空 catch 的形状：`catch (...) {` 后面只有空白/注释，然后 `}`
# 用多行匹配，允许块内有注释（注释说明"为什么忽略"是可接受的）
EMPTY_CATCH = re.compile(r"catch\s*\([^)]*\)\s*\{([^{}]*)\}", re.S)


def check_empty_catch(root, errors):
    """铁律 5：不吞错误——空 catch 块是静默失败的典型形状。

    为什么这是机械可判的：
      "吞掉异常"在代码里的具体形状就是 `catch (...) { }`——块内什么都没有，
      异常消失、程序继续、用户看到"没反应"。反过来，只要块内有任何语句
      （日志、降级、返回值、rethrow）就不算吞。
      唯一例外是块内只有注释：那说明作者**知道**这里故意忽略并写了原因，
      属于留痕，可接受（铁律 20 的同一逻辑）。

    实测本项目产品代码零命中——所以这条门禁的价值不是"现在有违规"，
    而是**防止以后写进去**（铁律 18：能自动判定的规则不该靠记忆）。
    """
    print("[2] 铁律 5：不吞错误（空 catch 块）")
    hits = []
    for rel, full, text in iter_files(root, CPP_EXTS):
        # 先把行注释剥掉再判：`catch (...) { // 忽略 }` 算留痕
        for m in EMPTY_CATCH.finditer(text):
            body = m.group(1)
            body_wo_comments = re.sub(r"//[^\n]*", "", body)
            body_wo_comments = re.sub(r"/\*.*?\*/", "", body_wo_comments, flags=re.S)
            if body_wo_comments.strip():
                continue                      # 块内有语句 → 不是吞
            if body.strip():
                continue                      # 只有注释 → 作者留了痕，放行
            line_no = text[:m.start()].count("\n") + 1
            hits.append(f"{rel}:{line_no}  {m.group(0).strip()[:80]}")
    if hits:
        for h in hits:
            fail(errors, "空 catch 块会把异常吃掉、程序照常继续（用户只看到'没反应'）：" + h)
        print("     修复：块内至少写日志 / 降级 / 返回错误；确实要忽略时写一行注释说明原因")
    else:
        ok("产品代码无空 catch 块")


# ---------- ③ QML 零业务逻辑（铁律 4，补 R8 的漏网写法） ----------

# R8 只查了 `http` 字面量。实际能发起 IO / 调宿主能力 / 绕过 C++ 的写法还有这些：
QML_HOST_API = [
    (re.compile(r"\bXMLHttpRequest\b"), "XMLHttpRequest（QML 里直接发网络请求）"),
    (re.compile(r"(?<![.\w])fetch\s*\("), "fetch()（网络请求）"),
    (re.compile(r"\brequire\s*\("), "require()（加载外部 JS）"),
    (re.compile(r"\bprocess\s*\.\s*(?:env|argv|exit)\b"), "process.*（Node 宿主能力）"),
    (re.compile(r"\bQt\.createQmlObject\b"), "Qt.createQmlObject（运行时拼 QML，绕过静态检查）"),
    (re.compile(r"\bQt\.include\b"), "Qt.include（同步加载外部 JS）"),
]


def check_qml_no_logic(root, errors):
    """铁律 4：QML 零业务逻辑——补查 R8 未覆盖的宿主能力调用。

    为什么需要补：
      `check-ui-spec.py` 的 R8 查的是 `http` 字面量，能挡住直接写网址。
      但 QML 里还有别的口子能绕过 C++：`XMLHttpRequest` 完全不出现 `http`
      字样就能发请求；`require`/`Qt.include` 能加载任意 JS。
      这些写法的共同点是**把逻辑放回了视图层**，正是铁律 4 要禁止的。

    误报控制：
      只查 QML/JS 文件里的**代码行**（剥掉 `//` 注释），且用词边界匹配。
      注释里提到这些词是正常的（本项目就有解释性注释），不该拦。
    """
    print("[3] 铁律 4：QML 零业务逻辑（宿主能力调用）")
    hits = []
    for rel, full, text in iter_files(root, QML_EXTS):
        for i, raw in enumerate(text.splitlines(), 1):
            # 剥行注释再判——注释里解释"为什么不用 fetch"是合法的
            code = raw.split("//")[0]
            if not code.strip():
                continue
            for pat, why in QML_HOST_API:
                if pat.search(code):
                    hits.append(f"{rel}:{i}  用了 {why}")
                    break
    if hits:
        for h in hits:
            fail(errors, "QML 里出现了业务/宿主能力调用（铁律 4：QML 只做布局与绑定）：" + h)
        print("     修复：把这段逻辑移到 C++，QML 通过 context property 读结果")
    else:
        ok("QML/JS 无 XMLHttpRequest / fetch / require / process / createQmlObject")


def main():
    bad = _cliargs.reject_unknown(sys.argv, script_name="check-invariants.py")
    if bad:
        return bad
    root = sys.argv[1] if len(sys.argv) > 1 else os.path.dirname(
        os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    root = os.path.normpath(root)

    print(f"代码不变量检查  项目根：{root}")
    print("（把铁律 4/5/6 从「靠自觉」变成机械门禁——2026-12-14 用户要求）\n")

    present = [d for d in CODE_DIRS if os.path.isdir(os.path.join(root, d))]
    if not present:
        print("❌ 找不到任何源码目录（app/core/platform/...），无法检查")
        return 2

    errors = []
    check_registry_root(root, errors)
    check_empty_catch(root, errors)
    check_qml_no_logic(root, errors)

    print()
    if errors:
        print(f"❌ 发现 {len(errors)} 处违反铁律的代码：")
        for e in errors:
            print("   - " + e)
        return 1
    print("✅ 代码不变量检查通过：注册表只用 HKCU、无空 catch、QML 无宿主能力调用")
    return 0


if __name__ == "__main__":
    sys.exit(main())