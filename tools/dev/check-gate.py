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

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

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
        # 现在强制：标记后必须跟 ≥6 字理由，且理由自动追加进 DIRECTIVES 台账
        # （「direct-main 豁免留痕」节），事后可查谁、为什么直提了 main。
        if msg_file and os.path.isfile(msg_file):
            try:
                with open(msg_file, encoding="utf-8", errors="replace") as f:
                    msg = f.read()
                if "[direct-main]" in msg:
                    import re as _re
                    m = _re.search(r"\[direct-main\]\s*[:：]?\s*(.+)", msg)
                    reason = (m.group(1).strip() if m else "")
                    # 理由取标记后同一行剩余文字；若换行则取下一非空行
                    if not reason:
                        lines = msg.split("\n")
                        for i, ln in enumerate(lines):
                            if "[direct-main]" in ln and i + 1 < len(lines):
                                reason = lines[i + 1].strip()
                                break
                    if len(reason) < 6:
                        return fail([
                            "提交信息含 [direct-main] 但缺少 ≥6 字理由。",
                            "本项目的豁免必须留痕（D-46/T-259），否则与「没有门禁」没有区别。",
                            "修复：写成 [direct-main] 紧急修复安装包脚本笔误（理由≥6字）",
                            "更推荐的做法：开分支（git checkout -b fix/xxx），不豁免。",
                        ])
                    # 留痕进 DIRECTIVES 台账（追加，不覆盖）
                    _record_direct_main(reason)
                    print(f"     ⚠ main 直提已豁免，理由：{reason}（已记入 DIRECTIVES 台账）")
                    say_ok("main 直提已由 [direct-main] + 理由显式豁免（留痕已记录）")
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
            "WORKFLOW 阶段 5 要求：--selftest E1~E25 全 PASS + 退出码 0。",
            "修复：",
            "    .\\tools\\dev\\selftest.ps1          # 完整模式（提交前必须）",
            "      # 通过后会自动写入 build-ninja\\.selftest-passed 标记",
        ])

    try:
        with open(SELFTEST_STAMP, encoding="utf-8-sig", errors="replace") as f:
            info = f.read()
    except OSError:
        return fail(["自测标记不可读，请重新跑 .\\tools\\dev\\selftest.ps1"])

    # T-258：按**内容指纹**比对，不按 HEAD。
    # 原实现要求标记的 HEAD == 当前 HEAD，正常流程下永不成立（自测跑在提交之前），
    # 于是退化成"12 小时内即可"——门禁名字叫"改了代码必须有自测"，实际保护为零。
    recorded = ""
    for line in info.split("\n"):
        if "digest=" in line:
            recorded = line.split("digest=", 1)[1].strip().split()[0]
            break

    if not recorded:
        return fail([
            "自测标记是旧格式（没有内容指纹），无法判断它对应哪份代码。",
            "旧格式只记 HEAD，而自测必然跑在提交之前、HEAD 必然不同——",
            "这正是原先「宽限 12 小时」那条口子的来源（等于没门禁）。",
            "修复：重新跑一次完整自测（会写入带 digest 的新标记）",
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
            "修复：重新跑完整自测",
            "    .\\tools\\dev\\selftest.ps1",
        ])

    first = info.strip().split("\n")[0] if info.strip() else ""
    say_ok(f"自测覆盖的正是这份代码（内容指纹一致）：{first}")
    return 0


def main():
    if len(sys.argv) < 2:
        print("用法：python tools/dev/check-gate.py "
              "{branch|staged-docs|selftest|digest|all} [提交信息文件]")
        return 2
    # 子命令是位置参数，不按开关解析；但多余的 argv[2] 之外一律拒绝，
    # 否则拼错的子命令会落到"未知子命令"以外的分支里（T-266 / D-48）。
    if sys.argv[1].startswith("-"):
        print("❌ 第一个参数必须是子命令，不是开关：%s" % sys.argv[1])
        print("   可用：branch / staged-docs / selftest / digest / all")
        return 3
    if len(sys.argv) > 3:
        print("❌ 参数过多：%s" % " ".join(sys.argv[3:]))
        print("   最多两个参数：<子命令> [提交信息文件]")
        return 3
    what = sys.argv[1].lower()
    msg_file = sys.argv[2] if len(sys.argv) > 2 else None
    if what == "digest":
        # 供 selftest.ps1 写入标记用：输出当前**工作区**产品代码的内容指纹。
        # 注意这里必须用工作区而不是暂存区——自测跑的是刚构建出来的那份代码，
        # 此刻改动通常还没 git add。
        print(worktree_digest() or "unknown")
        return 0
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



def _record_direct_main(reason):
    """T-944：把 direct-main 豁免理由追加进 DIRECTIVES 台账（留痕闭环）。

    追加到「## 四、direct-main 豁免留痕」节（不存在则创建）。
    只追加不覆盖；每条含日期与理由，事后可查谁为什么直提了 main。
    """
    import datetime
    path = os.path.join(ROOT, "docs", "DIRECTIVES.md")
    try:
        with open(path, encoding="utf-8") as f:
            content = f.read()
    except OSError:
        return
    stamp = datetime.date.today().isoformat()
    entry = f"- {stamp}：{reason}\n"
    section = "## 四、direct-main 豁免留痕"
    if section in content:
        # 在该节末尾追加（下一个 ## 之前）
        idx = content.index(section)
        nxt = content.find("\n## ", idx + len(section))
        if nxt < 0:
            content = content.rstrip() + "\n" + entry
        else:
            content = content[:nxt].rstrip() + "\n" + entry + content[nxt:]
    else:
        content = content.rstrip() + f"\n\n---\n\n{section}\n\n> 每次 [direct-main] 豁免自动追加（T-944）。只追加不覆盖。\n\n" + entry
    try:
        with open(path, "w", encoding="utf-8", newline="") as f:
            f.write(content)
    except OSError:
        pass


if __name__ == "__main__":
    sys.exit(main())
