#!/usr/bin/env python3
"""流程门禁：强制七阶段中的"结构性"规则（T-229）。

背景（为什么需要这个脚本）
--------------------------
`WORKFLOW.md` 定义了七阶段，但 `tools/dev/hooks/pre-commit` 只校验了其中少数几项
（分层依赖、文档同步、HTML 一致性、三个环境检查、禁止入库文件）。实测发现三个
**可被无声绕过** 的结构性缺口：

  1. **门禁读工作区，不读暂存区** —— `check-doc-sync.py` / `check-doc-facts.py`
     用 `open(path)` 读磁盘文件，而 `git commit` 提交的是 **index（暂存区）**。
     构造验证：把 README 改成错误值 → `git add` → 再把工作区文件还原成正确值 →
     门禁报"✅ 关联文档同步"，但**提交进仓库的是错值**。这是一条完全静默的绕过通道。
  2. **完全不检查分支** —— 在 `main` 上直接 `git add && git commit`，门禁全部放行。
     这正是 T-226 能"跳过阶段 3"的结构性原因：规则只写在文档里，物理上没有拦阻。
  3. **不检查自测是否真的跑过** —— 改了 C++ 但没跑 selftest 也能提交；
     `--selftest` 的 E1~E18 是行为正确性的唯一自动化证据，却无任何提交时约束。

本脚本把这三条变成**强限制**。设计原则：
  - 只在"确实该拦"时拦，避免让正常提交变痛苦（否则人会开始用 --no-verify，更糟）；
  - 每条拒绝都给出**可直接复制的修复命令**；
  - 允许显式豁免，但豁免必须留痕（写进提交信息 / 环境变量），便于事后追责。

用法（由 pre-commit 自动调用）：
    python tools/dev/check-gate.py branch      # 阶段 3：必须在特性分支上提交
    python tools/dev/check-gate.py staged-docs # 暂存区内容必须通过文档校验
    python tools/dev/check-gate.py selftest    # 改了产品代码必须有自测证据

退出码：0 = 通过；1 = 违规（拒绝提交）；2 = 无法判定（按失败处理，宁可拦错）。
"""
import hashlib
import os
import subprocess
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "lib"))
from repokit import ROOT

# 产品代码的判据（与 _product_code_changed 必须一致，否则哈希集合会对不上）
PRODUCT_EXTS = (".cpp", ".h", ".qml", ".qrc")
PRODUCT_NAMES = ("CMakeLists.txt",)


def _is_product(path):
    p = path.replace("\\", "/")
    return p.endswith(PRODUCT_EXTS) or os.path.basename(p) in PRODUCT_NAMES


def git(*args, cwd=None):
    """执行 git，返回 (退出码, stdout)。"""
    r = subprocess.run(["git", "-C", cwd or ROOT, *args],
                       capture_output=True, text=True, encoding="utf-8", errors="replace")
    return r.returncode, (r.stdout or "")


def say_ok(msg):
    print(f"  ✅ {msg}")


def say_fail(msg):
    print(f"  ❌ {msg}")


def fail(lines):
    """输出拒绝原因与修复指引，返回 1。"""
    for l in lines:
        print(f"     {l}")
    return 1


# ---------- 阶段 3：必须在特性分支上提交 ----------

def extract_direct_main_reason(msg):
    """从提交信息里取 [direct-main] 豁免理由。取不到返回空串。

    单列成模块级纯函数是为了**能被单测直接调用**——这段逻辑出过真 bug，
    且第一版修法本身也是错的（见下）。

    **真正的 bug 不是正则，是"回落下一行"这条规则。**
    旧实现：同行取不到就去下一非空行找。于是「标记写在行尾、正文在下面」
    这种最常见的写法下，它必然把**正文第一句**当成理由——实测把
    "四项交互均已自动化验证（E28~E31 + verify_chat_scroll.py 截图核对），"
    记成豁免理由，还断在半截。把正则从 `\\s` 改成 `[ \\t]` 根本没用：
    同行取到空串后照样回落到下一行，结果一字不差。
    （教训：改了正则就以为修好了，是没验证过"修完之后输出变成了什么"。）

    现在的规则**只有一条**：理由必须与标记**同一行**，分隔符（`:` `：` `=`）可有可无。
    同行取不到 → 返回空串 → 调用方按 <6 字拒绝。**没有"下一行兜底"**：
    宁可不给豁免，也不去猜哪一行才是理由。

    为什么不强制分隔符：仓库历史里 31 条豁免两种写法都有，且多数是
    `[direct-main] 理由`（无分隔符）或 `[direct-main] 在行首`。
    强制分隔符会把它们全部判成"缺理由"，等于把历史记录一笔勾销。
    """
    import re as _re
    m = _re.search(r"\[direct-main\][ \t]*[:：=]?[ \t]*([^\n]+)", msg)
    return m.group(1).strip() if m else ""


def check_branch(msg_file=None):
    """阶段 3：必须在特性分支上提交。

    关于豁免的实现细节（T-229 自查时踩过的坑）：
    git 的 **pre-commit 钩子运行时，提交信息还没写入**——`COMMIT_EDITMSG` 里是上一条
    提交的内容。因此"提交信息含 [direct-main]"这类豁免**只能在 commit-msg 钩子里判断**，
    那个钩子会收到提交信息文件的路径作为第一个参数。

    故本函数接受可选的 msg_file 参数：
      - 由 commit-msg 钩子调用时传入 → 能读到本次提交信息，支持 [direct-main] 标记；
      - 由 pre-commit 或手工调用时传 None → 只认环境变量豁免。
    """
    print("[阶段 3] 分支约束")
    code, branch = git("rev-parse", "--abbrev-ref", "HEAD")
    branch = branch.strip()
    if code != 0 or not branch:
        return fail(["无法读取当前分支名。", "修复：确认在 git 仓库内执行。"])
    if branch == "HEAD":
        return fail(["当前处于游离 HEAD 状态，提交会丢失分支归属。",
                     "修复：git checkout -b feature/T-###-<slug>"])

    # 允许的分支：main（仅限合并/留痕豁免）、feature/*、fix/*、docs/*、refactor/*、test/*、chore/*
    if branch == "main":
        # 合并提交必须放行——否则 branch.ps1 -Action Merge 无法工作。
        # 判据：存在 MERGE_HEAD（正在合并）。
        merge_head = os.path.join(ROOT, ".git", "MERGE_HEAD")
        if os.path.exists(merge_head):
            say_ok("当前在 main 上执行合并提交（MERGE_HEAD 存在），放行")
            return 0

        # 豁免一：环境变量（pre-commit 与 commit-msg 都可用）
        if os.environ.get("DESKMATE_ALLOW_MAIN_COMMIT") == "1":
            # T-259：豁免必须留痕。原来"设个环境变量就静默放行"，按下它的成本是零，
            # 事后也查不到谁按的、为什么——那与没有这条规则没有区别。
            # 用户 2026-12-13："不需要给我们开发中太多自定义的空间"。
            reason = (os.environ.get("DESKMATE_ALLOW_MAIN_COMMIT_REASON") or "").strip()
            if len(reason) < 6:
                return fail([
                    "DESKMATE_ALLOW_MAIN_COMMIT=1 已设置，但缺少 DESKMATE_ALLOW_MAIN_COMMIT_REASON。",
                    "本项目的豁免必须留痕，否则它与「没有门禁」没有区别。",
                    "修复：同时给出理由（至少 6 字）",
                    "    $env:DESKMATE_ALLOW_MAIN_COMMIT=1",
                    "    $env:DESKMATE_ALLOW_MAIN_COMMIT_REASON=\"紧急修复安装包脚本笔误\"",
                    "更推荐的做法：开分支（git checkout -b fix/xxx），不豁免。",
                ])
            print(f"     ⚠ main 直提已豁免，理由：{reason}")
            say_ok("main 直提已由 DESKMATE_ALLOW_MAIN_COMMIT=1 显式豁免（理由已记录）")
            return 0

        # 豁免二：提交信息含 [direct-main]（仅 commit-msg 钩子能判断）
        # T-944 / D-79：原来只认标记即放行——豁免可无痕，与「没有门禁」无异。
        # 现在强制：标记后必须跟 ≥6 字理由。
        #
        # T-968 / D-86：**不再把理由写进 DIRECTIVES.md**。
        # 原实现（T-944）在 commit-msg 阶段追加《四、direct-main 豁免留痕》节，
        # 时序上必然出错：commit-msg 在提交生成**之前**运行，它改的文件进不了本次
        # 提交 → 提交完成后工作区是脏的 → branch.ps1 要求干净才能建分支 → 只能再
        # 提交一次消账 → 那次若仍带标记又写一行，形成死循环。历史上已产生 3 次纯
        # 补账提交（f38550f / a4413f1 / aad1bb8）。
        #
        # 结论：审计记录要写进「提交本身」，而不是「要提交的文件」。
        # **git 提交信息就是不可篡改、随仓库分发、一条命令可查的审计日志**：
        #     git log --grep="direct-main"
        # 实测仓库内 31 条豁免记录全在提交信息里、理由完整可查，台账节是冗余副本。
        # 因此改为零副作用：只校验理由，不再触碰任何文件。
        if msg_file and os.path.isfile(msg_file):
            try:
                with open(msg_file, encoding="utf-8", errors="replace") as f:
                    msg = f.read()
                if "[direct-main]" in msg:
                    reason = extract_direct_main_reason(msg)
                    if len(reason) < 6:
                        return fail([
                            "提交信息含 [direct-main] 但缺少 ≥6 字理由。",
                            "本项目的豁免必须留痕（D-46/T-259），否则与「没有门禁」没有区别。",
                            "修复：写成 [direct-main] 紧急修复安装包脚本笔误（理由≥6字）",
                            "更推荐的做法：开分支（git checkout -b fix/xxx），不豁免。",
                        ])
                    print(f"     ⚠ main 直提已豁免，理由：{reason}")
                    say_ok("main 直提已由 [direct-main] + 理由显式豁免"
                           "（审计入口：git log --grep=\"direct-main\"）")
                    return 0
            except OSError:
                pass

        return fail([
            "当前在 main 分支上直接提交，违反 WORKFLOW 阶段 3（不得跳过分支）。",
            "修复（推荐）：",
            "    git checkout -b feature/T-###-<slug>",
            "    git commit ...",
            "    .\\tools\\dev\\branch.ps1 -Action Merge -Id T-### -Slug <slug>",
            "确需直改 main 时，二选一留痕（否则不予放行）：",
            "    ① 提交信息里加 [direct-main]（由 commit-msg 钩子判定）；",
            "    ② 临时设置 DESKMATE_ALLOW_MAIN_COMMIT=1",
        ])

    allowed_prefixes = ("feature/", "fix/", "docs/", "refactor/", "test/", "chore/")
    if branch.startswith(allowed_prefixes):
        say_ok(f"当前分支 {branch} 符合命名规范")
        return 0
    return fail([
        f"分支名 {branch} 不符合 WORKFLOW §2.3 命名规范。",
        "允许前缀：" + "、".join(p.rstrip("/") for p in allowed_prefixes),
        "修复：git branch -m feature/T-###-<slug>",
    ])


# ---------- 暂存区内容校验（文档类） ----------

def _staged_blob_text(path):
    """取暂存区里某文件的内容（而非工作区）。返回 None 表示不在暂存区。"""
    code, _ = git("cat-file", "-e", f":{path}")
    if code != 0:
        return None
    r = subprocess.run(["git", "-C", ROOT, "show", f":{path}"],
                       capture_output=True)
    if r.returncode != 0:
        return None
    return r.stdout.decode("utf-8", errors="replace")


def check_staged_docs():
    """用暂存区内容跑文档校验，防止"工作区改对了、暂存区还是错的"。

    做法：用 `git checkout-index -a --prefix=<tmp>/` 把**整个 index 原样导出**到临时目录，
    再在那里跑文档校验脚本。这与 `git commit` 实际写入仓库的内容完全一致，
    既不需要改动工作区（不污染用户正在编辑的文件），也不会因文件缺失产生假错误。
    """
    import shutil
    import tempfile

    print('[暂存区] 文档内容校验（防"工作区对、暂存区错"）')

    # 先判断"暂存区与工作区是否存在差异"——无差异则无需额外校验（省时间）。
    # 有差异说明工作区被改过而没重新 add，或反过来，这正是要防的场景。
    code, out = git("diff", "--name-only")
    dirty = [l.strip() for l in out.split("\n") if l.strip()] if code == 0 else []
    WATCH_EXT = (".md", ".qml", ".html")
    WATCH = [f for f in dirty if f.endswith(WATCH_EXT)]

    if not WATCH:
        say_ok("暂存区与工作区一致，无需额外校验")
        return 0

    tmp = tempfile.mkdtemp(prefix="deskmate-gate-")
    try:
        # 把 index（=将要提交的内容）完整导出到影子目录
        r = subprocess.run(["git", "-C", ROOT, "checkout-index", "-a", f"--prefix={tmp}/"],
                           capture_output=True, text=True, encoding="utf-8", errors="replace")
        if r.returncode != 0:
            shutil.rmtree(tmp, ignore_errors=True)
            return fail([f"无法导出暂存区内容：{r.stderr.strip()[:200]}",
                         "按失败处理：请检查暂存区状态后重试。"])

        ok = True
        for script, name in (("check-doc-sync.py", "关联文档同步"),
                             ("check-doc-facts.py", "文档事实"),
                             # T-256：UI 规范也必须在**暂存区版本**上校验。
                             # QML 就是产品外观本身，"工作区改对了、暂存区还是旧的"
                             # 在这里同样会静默放行——与本节开头三个缺口的性质一样。
                             ("check-ui-spec.py", "UI 设计规范")):
            sp = os.path.join(tmp, "tools", "dev", script)
            if not os.path.isfile(sp):
                continue
            rr = subprocess.run([sys.executable, sp, tmp],
                                capture_output=True, text=True,
                                encoding="utf-8", errors="replace")
            if rr.returncode != 0:
                ok = False
                say_fail(f"暂存区版本的{name}校验未通过（工作区可能是对的，但提交内容不对）：")
                shown = 0
                for line in (rr.stdout or "").split("\n"):
                    if "❌" in line and "发现" not in line:
                        print(f"     {line.strip()}")
                        shown += 1
                        if shown >= 8:
                            print("     ...（其余略）")
                            break
        if ok:
            say_ok(f"暂存区版本已通过文档校验（检测到 {len(WATCH)} 个工作区/暂存区不一致的文件）")
        else:
            print("     修复：git add <正确的文件>   # 把工作区的正确内容重新加入暂存区")
        shutil.rmtree(tmp, ignore_errors=True)
        return 0 if ok else 1
    except Exception as e:  # 影子树构造失败不应放行
        shutil.rmtree(tmp, ignore_errors=True)
        return fail([f"暂存区校验无法完成（{type(e).__name__}: {e}）",
                     "按失败处理：请先 git add 全部改动后重试。"])


# ---------- 阶段 5：产品代码改动必须有自测证据 ----------

SELFTEST_STAMP = os.path.join(ROOT, "build-ninja", ".selftest-passed")
ENVCHECK_STAMP = os.path.join(ROOT, "build-ninja", ".envcheck-passed")


def _registry():
    """加载断言注册表（唯一事实源，D-89）。"""
    import importlib.util
    p = os.path.join(ROOT, "tools", "dev", "assertion_registry.py")
    spec = importlib.util.spec_from_file_location("assertion_registry", p)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def _changed_product_paths():
    """本次改动（暂存区 + 工作区 + 未跟踪）里的产品代码路径。用于推导必跑集。"""
    paths = set()
    for args in (["diff", "--cached", "--name-only", "-z"],
                 ["diff", "--name-only", "-z"],
                 ["ls-files", "--others", "--exclude-standard", "-z"]):
        code, out = git_bytes(*args)
        if code == 0:
            for p in out.decode("utf-8", "replace").split("\0"):
                p = p.strip().replace("\\", "/")
                if p and _is_product(p):
                    paths.add(p)
    return sorted(paths)


def env_digest():
    """环境相关代码的内容指纹（D-89）。改业务代码不作废环境结论，改启动/子系统才作废。"""
    reg = _registry()
    paths = reg.env_files()
    return _digest_of_paths(paths, "worktree")


def check_envcheck(force=False):
    """环境检查按日摊销（D-89）：当日 + 环境指纹一致 → 复用；否则实跑两项并写标记。

    返回 0=通过（复用或实跑均 ok）；1=实跑失败。
    force=True 时忽略当日复用，强制实跑（发版/架构变更用）。
    """
    import datetime
    print("[环境检查] 无控制台 + 单实例（D-89 按日摊销）")
    today = datetime.date.today().isoformat()
    cur_env = env_digest()

    if not force and os.path.isfile(ENVCHECK_STAMP):
        try:
            with open(ENVCHECK_STAMP, encoding="utf-8-sig", errors="replace") as f:
                info = f.read()
        except OSError:
            info = ""
        d_ok = ("date=%s" % today) in info
        e_ok = ("envdigest=%s" % cur_env) in info
        c_ok = "console=ok" in info and "single=ok" in info
        if d_ok and e_ok and c_ok:
            say_ok("当日已跑且环境相关代码未变，复用结论（省 ~12s）")
            return 0
        why = []
        if not d_ok:
            why.append("跨日")
        if not e_ok:
            why.append("环境相关代码已变")
        if not c_ok:
            why.append("上次结论非 ok")
        print("     需重跑：%s" % "、".join(why))

    # 实跑两项环境检查
    exe = os.path.join(ROOT, "build-ninja", "bin", "DeskMate.exe")
    if not os.path.isfile(exe):
        return fail(["exe 未构建，无法跑环境检查。先 .\\tools\\dev\\build.ps1"])
    ok = True
    for script, label in (("check-no-console.py", "无控制台"),
                          ("check-single-instance.py", "单实例")):
        sp = os.path.join(ROOT, "tools", "dev", script)
        r = subprocess.run([sys.executable, sp], capture_output=True, text=True,
                           encoding="utf-8", errors="replace")
        if r.returncode != 0:
            ok = False
            say_fail("%s 检查失败（%s）" % (label, script))
            for line in (r.stdout or "").split("\n")[-6:]:
                if line.strip():
                    print("     %s" % line.strip())
        else:
            say_ok("%s 有效" % label)
    if not ok:
        return 1
    lines = ["date=%s envdigest=%s" % (today, cur_env), "console=ok single=ok"]
    with open(ENVCHECK_STAMP, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")
    say_ok("环境结论已写入 %s（当日+环境指纹绑定）" % os.path.basename(ENVCHECK_STAMP))
    return 0


def read_envcheck():
    """读环境标记，返回 (是否当日有效, info文本)。供 pre-commit/sync-github 秒级复核。"""
    import datetime
    if not os.path.isfile(ENVCHECK_STAMP):
        return False, ""
    try:
        with open(ENVCHECK_STAMP, encoding="utf-8-sig", errors="replace") as f:
            info = f.read()
    except OSError:
        return False, ""
    today = datetime.date.today().isoformat()
    valid = ("date=%s" % today) in info and "console=ok" in info and "single=ok" in info
    if valid:
        valid = ("envdigest=%s" % env_digest()) in info
    return valid, info


def _product_code_changed():
    """暂存区是否包含产品代码（C++ / QML / 构建脚本）。文档或 tools 不算。"""
    code, out = git("diff", "--cached", "--name-only")
    if code != 0:
        return None
    files = [l.strip() for l in out.split("\n") if l.strip()]
    return [f for f in files if _is_product(f)]


def git_bytes(*args, cwd=None):
    """执行 git，返回 (退出码, 原始字节)。用于读文件内容，避免编码/转义干扰。"""
    r = subprocess.run(["git", "-C", cwd or ROOT, *args], capture_output=True)
    return r.returncode, (r.stdout or b"")


def _git_show_index(path):
    """取 index（暂存区）里某文件的内容，返回 bytes；取不到返回 None。"""
    code, data = git_bytes("show", f":{path}")
    return data if code == 0 else None


def _git_show_rev(rev, path):
    code, data = git_bytes("show", f"{rev}:{path}")
    return data if code == 0 else None


def _digest_of_paths(paths, source):
    """按 git 自己的对象哈希汇总内容指纹。

    为什么用 `git hash-object` 而不是自己 sha1 原始字节（T-258 第三次修正）：
      本机 core.autocrlf=true，工作区是 CRLF、仓库里是 LF。手工哈希两边必然不等
      （实测 47 个文件全被判为"内容不同"，全是 `\r` 的差别）。
      `git hash-object` 会按**同一套规则**做换行归一化，得到的哈希与 index blob
      完全一致（已实测：未改动文件两边相同）。这样"自测跑的内容"与"提交的内容"
      才是在同一个口径上比较。

    source: "worktree" → 从工作区取；"index" → 从暂存区取（`git rev-parse :<path>`）。
    """
    h = hashlib.sha1()
    for path in sorted(paths):
        if source == "index":
            code, out = git("rev-parse", f":{path}")
            blob = out.strip() if code == 0 else ""
        else:
            code, out = git("hash-object", "--", path)
            blob = out.strip() if code == 0 else ""
        if not blob:
            continue
        # 同时把**路径**算进去：否则"文件改名/互换"这种改动能骗过指纹。
        h.update(path.encode("utf-8"))
        h.update(b"\0")
        h.update(blob.encode("ascii"))
        h.update(b"\0")
    return h.hexdigest()


def _product_paths_lists():
    """返回 (已跟踪, 未跟踪) 两组产品代码路径。

    未跟踪那组不能漏：本轮新加的 PetHintIcon.qml 在 add 之前不在 `git ls-files` 里，
    自测记录的指纹会漏掉它，`git add` 之后指纹就变了 → 门禁误报。
    自测跑的是工作区，工作区里的新增产品文件当然属于被测代码。
    """
    code, out = git("ls-files")
    if code != 0:
        return [], []
    tracked = [l.strip() for l in out.split("\n") if l.strip() and _is_product(l.strip())]
    code, out = git("ls-files", "--others", "--exclude-standard")
    untracked = ([l.strip() for l in out.split("\n") if l.strip() and _is_product(l.strip())]
                 if code == 0 else [])
    return tracked, untracked


def product_digest(rev=None):
    """产品代码的内容指纹（暂存区或某个提交）。用于判断"自测跑的是不是这份代码"。

    为什么不用 HEAD 比对（T-258 的核心修正）
    ---------------------------------------
    原实现记录 `HEAD=<sha>`，并要求"标记的 HEAD 必须等于当前 HEAD"。但这在正常流程里
    **永远不成立**：自测跑在提交**之前**，此时 HEAD 还是上一个提交。于是原代码只好
    退让成"HEAD 不同就宽限 12 小时"——门禁退化为「12 小时内跑过一次自测」，
    与你此刻要提交的代码毫无关系。这正是本项目的既有失败模式：
    **规则看着在，实际保护为零**（与 D-43 那个"名字对、语义错"的 isConfigured() 同类）。

    正确判据是内容：产品代码文件按路径排序后逐个取 git 对象哈希再汇总，
    得到与提交时机无关的指纹。自测跑过时记录它，提交时重算一次比对——
    **改过任何一个字节都会变**，没改就完全相同，与 HEAD 是不是最新无关。
    """
    if rev is not None:
        code, out = git("ls-tree", "-r", "--name-only", rev)
        if code != 0:
            return None
        paths = [l.strip() for l in out.split("\n") if l.strip() and _is_product(l.strip())]
        h = hashlib.sha1()
        for path in sorted(paths):
            code, out = git("rev-parse", f"{rev}:{path}")
            if code != 0:
                continue
            h.update(path.encode("utf-8"))
            h.update(b"\0")
            h.update(out.strip().encode("ascii"))
            h.update(b"\0")
        return h.hexdigest()

    tracked, untracked = _product_paths_lists()
    return _digest_of_paths(tracked + untracked, "index")


def worktree_digest():
    """工作区产品代码的内容指纹。selftest 通过时用它写标记。"""
    tracked, untracked = _product_paths_lists()
    return _digest_of_paths(tracked + untracked, "worktree")


def check_selftest():
    print("[阶段 5] 自测证据")
    hits = _product_code_changed()
    if hits is None:
        return fail(["无法读取暂存区文件列表。"])

    if not hits:
        say_ok("本次提交未改动产品代码（无 .cpp/.h/.qml/.qrc/CMakeLists），无需自测证据")
        return 0

    print(f"     检测到产品代码改动 {len(hits)} 个，例如：{hits[0]}")

    # 显式豁免：允许，但**必须留痕且可审计**。
    # 原实现是"设个环境变量就静默放行"——那等于没有门禁，因为按下它的成本是零。
    # 现在要求同时给出理由，否则拒绝。理由会打进日志，事后能查。
    if os.environ.get("DESKMATE_SELFTEST_OK") == "1":
        reason = (os.environ.get("DESKMATE_SELFTEST_REASON") or "").strip()
        if len(reason) < 6:
            return fail([
                "DESKMATE_SELFTEST_OK=1 已设置，但缺少 DESKMATE_SELFTEST_REASON。",
                "本项目的豁免必须留痕——否则它与「没有门禁」没有区别（用户 2026-12-13：",
                "「不需要给我们开发中太多自定义的空间」）。",
                "修复：同时设置理由，例如",
                "    $env:DESKMATE_SELFTEST_OK=1",
                "    $env:DESKMATE_SELFTEST_REASON=\"只改了注释，无行为变化\"",
            ])
        print(f"     ⚠ 已显式豁免自测证据，理由：{reason}")
        say_ok("已由 DESKMATE_SELFTEST_OK=1 显式声明自测通过（理由已记录）")
        return 0

    if not os.path.isfile(SELFTEST_STAMP):
        return fail([
            "本次提交改动了产品代码，但没有自测通过的证据。",
            "WORKFLOW 阶段 5（D-89）：内容指纹一致 + 本次必跑集 ⊆ 已通过集。",
            "修复：",
            "    .\\tools\\dev\\selftest.ps1          # 按改动自动定向（core 恒跑）",
            "      # 通过后会自动写入 build-ninja\\.selftest-passed 标记（含 scope）",
        ])

    try:
        with open(SELFTEST_STAMP, encoding="utf-8-sig", errors="replace") as f:
            info = f.read()
    except OSError:
        return fail(["自测标记不可读，请重新跑 .\\tools\\dev\\selftest.ps1"])

    # T-258：按**内容指纹**比对，不按 HEAD（D-89 保留此机制，一条不改）。
    recorded = ""
    scope_str = ""
    for line in info.split("\n"):
        if "digest=" in line and not recorded:
            recorded = line.split("digest=", 1)[1].strip().split()[0]
        if "scope=" in line:
            scope_str = line.split("scope=", 1)[1].strip()

    if not recorded:
        return fail([
            "自测标记是旧格式（没有内容指纹），无法判断它对应哪份代码。",
            "修复：重新跑自测（会写入带 digest 的新标记）",
            "    .\\tools\\dev\\selftest.ps1",
        ])

    current = product_digest(None)
    if current is None:
        return fail(["无法计算暂存区产品代码指纹。"])

    if recorded != current:
        return fail([
            f"自测跑的不是这份代码（标记 digest={recorded[:12]}…，当前暂存区 {current[:12]}…）。",
            "说明自测之后又改过产品代码，或改动没有一起提交。",
            "本检查按**内容**比对，与先后顺序、HEAD 无关：改一个字节就会变。",
            "修复：重新跑自测",
            "    .\\tools\\dev\\selftest.ps1",
        ])

    # D-89：证据口径从"完整模式"改为"本次必跑集 ⊆ 已通过集"。
    # 必跑集 = A 档核心契约 ∪ 改动命中的 B 档；碰串行区 → 全量。
    reg = _registry()
    changed = _changed_product_paths()
    required = reg.required_set(changed)
    if scope_str.upper() == "FULL":
        passed = set(reg.active())
    else:
        passed = set()
        for tok in scope_str.replace("E", " ").replace("e", " ").split():
            if tok.isdigit():
                passed.add(int(tok))
    missing = [n for n in required if n not in passed]
    if missing:
        return fail([
            "自测通过集未覆盖本次必跑集（D-89 证据口径）。",
            f"必跑集缺：{', '.join('E%d' % n for n in missing)}",
            f"已通过集 scope={scope_str or '(无)'}；改动碰串行区={reg.is_serial(changed)}",
            "修复：跑覆盖必跑集的自测（碰串行区需 -Full 全量）",
            "    .\\tools\\dev\\selftest.ps1            # 自动定向",
            "    .\\tools\\dev\\selftest.ps1 -Full      # 串行区/发版全量",
        ])

    first = info.strip().split("\n")[0] if info.strip() else ""
    say_ok(f"自测覆盖的正是这份代码（指纹一致 + 必跑集 {len(required)} 条全覆盖）：{first}")
    return 0


def main():
    if len(sys.argv) < 2:
        print("用法：python tools/dev/check-gate.py "
              "{branch|staged-docs|selftest|digest|env-digest|envcheck|env-status|all} [提交信息文件]")
        return 2
    # 子命令是位置参数，不按开关解析；但多余的 argv[2] 之外一律拒绝，
    # 否则拼错的子命令会落到"未知子命令"以外的分支里（T-266 / D-48）。
    if sys.argv[1].startswith("-"):
        print("❌ 第一个参数必须是子命令，不是开关：%s" % sys.argv[1])
        print("   可用：branch / staged-docs / selftest / digest / env-digest / envcheck / env-status / all")
        return 3
    if len(sys.argv) > 3:
        print("❌ 参数过多：%s" % " ".join(sys.argv[3:]))
        print("   最多两个参数：<子命令> [提交信息文件]")
        return 3
    what = sys.argv[1].lower()
    msg_file = sys.argv[2] if len(sys.argv) > 2 else None
    if what == "digest":
        # 供 selftest.ps1 写入标记用：输出当前**工作区**产品代码的内容指纹。
        print(worktree_digest() or "unknown")
        return 0
    if what == "env-digest":
        # 环境相关代码指纹（D-89）：改业务代码不变，改启动/子系统才变。
        print(env_digest() or "unknown")
        return 0
    if what == "envcheck":
        # 环境检查按日摊销：当日+环境指纹一致复用，否则实跑。--force 强制实跑。
        force = (msg_file == "--force")
        return check_envcheck(force=force)
    if what == "env-status":
        # 供 pre-commit/sync-github 秒级复核：输出 valid/invalid + 原因。
        valid, info = read_envcheck()
        print("valid" if valid else "invalid")
        return 0 if valid else 1
    if what == "all":
        rc = 0
        for fn in (check_branch, check_staged_docs, check_selftest):
            rc = max(rc, fn())
        return rc
    if what == "branch":
        return check_branch(msg_file)
    fn = {"staged-docs": check_staged_docs, "selftest": check_selftest}.get(what)
    if not fn:
        print(f"未知检查项：{what}")
        return 2
    return fn()



if __name__ == "__main__":
    sys.exit(main())
