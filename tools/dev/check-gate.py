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
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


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
        if os.environ.get("SPIRITPET_ALLOW_MAIN_COMMIT") == "1":
            say_ok("main 直提已由 SPIRITPET_ALLOW_MAIN_COMMIT=1 显式豁免")
            return 0

        # 豁免二：提交信息含 [direct-main]（仅 commit-msg 钩子能判断）
        if msg_file and os.path.isfile(msg_file):
            try:
                with open(msg_file, encoding="utf-8", errors="replace") as f:
                    if "[direct-main]" in f.read():
                        say_ok("main 直提已在提交信息中标注 [direct-main]，放行")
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
            "    ② 临时设置 SPIRITPET_ALLOW_MAIN_COMMIT=1",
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

    tmp = tempfile.mkdtemp(prefix="spiritpet-gate-")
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
                             ("check-doc-facts.py", "文档事实")):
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
    pats = (".cpp", ".h", ".qml", ".qrc", "CMakeLists.txt")
    hits = [f for f in files if f.endswith(pats)]
    return hits


def check_selftest():
    print("[阶段 5] 自测证据")
    hits = _product_code_changed()
    if hits is None:
        return fail(["无法读取暂存区文件列表。"])

    if not hits:
        say_ok("本次提交未改动产品代码（无 .cpp/.h/.qml/.qrc/CMakeLists），无需自测证据")
        return 0

    print(f"     检测到产品代码改动 {len(hits)} 个，例如：{hits[0]}")

    if os.environ.get("SPIRITPET_SELFTEST_OK") == "1":
        say_ok("已由 SPIRITPET_SELFTEST_OK=1 显式声明自测通过")
        return 0

    if os.path.isfile(SELFTEST_STAMP):
        try:
            with open(SELFTEST_STAMP, encoding="utf-8") as f:
                info = f.read().strip()
            say_ok(f"存在自测通过标记：{info}")
            return 0
        except OSError:
            pass

    return fail([
        "本次提交改动了产品代码，但没有自测通过的证据。",
        "WORKFLOW 阶段 5 要求：--selftest E1~E18 全 PASS + 退出码 0。",
        "修复：",
        "    .\\tools\\dev\\selftest.ps1          # 完整模式（提交前必须）",
        "      # 通过后会自动写入 build-ninja\\.selftest-passed 标记",
        "纯文档/工具改动但被判为代码时，可显式声明：",
        "    $env:SPIRITPET_SELFTEST_OK=1",
    ])


def main():
    if len(sys.argv) < 2:
        print("用法：python tools/dev/check-gate.py {branch|staged-docs|selftest|all} [提交信息文件]")
        return 2
    what = sys.argv[1].lower()
    msg_file = sys.argv[2] if len(sys.argv) > 2 else None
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
