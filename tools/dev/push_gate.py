#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""推送前静态门禁共享模块（T-956 / D-82，堵 D-20 老坑）。

为什么单独抽一个模块：真实提交路径有三条——git commit 钩子、sync-github.ps1、
git_push_history.py（API 直传回退）。前两条已有门禁，第三条此前**裸奔**：
代理阻断 git 协议时走它直传远端，任何静态违规都拦不住（D-20 同构暗道）。
判据必须同源：本模块直接复用 sp.py 的 GATES 清单（单一事实源），
三条路径查同一套规则，不再各抄一份漂移。

豁免必须留痕（铁律 20）：--skip-gate-reason 理由 ≥6 字，记入
`.git/deskmate-push-exemptions.log`（T-968/D-86 起；原先写 DIRECTIVES 台账，
会让每次豁免都弄脏工作区，与 direct-main 那个死循环同源）；缺理由拒绝执行。

用法（被 git_push_history.py 调用，也可独立跑）：
    python tools/dev/push_gate.py [--root .] [--skip-gate-reason "理由"]
退出码：0 门禁通过（或合法豁免）；1 门禁失败；2 豁免缺理由。
"""
import io
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import _cliargs

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "lib"))
from repokit import ROOT


def run_push_gate(root, skip_reason=""):
    """跑 sp.py GATES 同款静态门禁。返回退出码（0 通过 / 1 失败 / 2 豁免缺理由）。

    skip_reason 非空 = 申请豁免：理由必须 ≥6 字，记入 .git 内日志后放行。
    """
    if skip_reason is not None and skip_reason != "":
        reason = skip_reason.strip()
        if len(reason) < 6:
            print("❌ 推送门禁豁免必须带 ≥6 字理由（铁律 20：豁免必须留痕）。")
            print("   修复：--skip-gate-reason \"门禁本身刚修好，静态检查暂不可用\"")
            return 2
        _record_skip(reason)
        print(f"⚠ 推送门禁已豁免，理由：{reason}"
              f"（已记入 .git/deskmate-push-exemptions.log）")
        return 0

    # 复用 sp.py 的 GATES（单一事实源，不另抄清单）
    import importlib.util
    sp_path = os.path.join(root, "tools", "dev", "sp.py")
    spec = importlib.util.spec_from_file_location("sp_for_gate", sp_path)
    sp = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(sp)

    print("── 推送前门禁（与 pre-commit / sync-github 同源 GATES）──")
    failed = []
    for label, cmd in sp.GATES:
        r = sp.run(cmd)
        code = r[0] if isinstance(r, tuple) else r
        if code == 0:
            print(f"  ✅ {label}")
        else:
            print(f"  ❌ {label}（退出码 {code}）")
            failed.append(label)
    if failed:
        print(f"❌ 推送门禁未通过：{'、'.join(failed)}。修复后重推，或带理由豁免。")
        return 1
    print("✅ 推送前门禁全部通过")
    return 0


def _record_skip(reason):
    """记录推送门禁豁免理由（T-968 改：不再写 DIRECTIVES.md）。

    为什么与 [direct-main] 处理方式不同：提交豁免的理由**本身就在提交信息里**，
    `git log --grep="direct-main"` 即可审计，不必另存；而推送不是提交，没有可
    承载理由的提交信息，所以必须落一处。

    但落点不能是工作区文件。原来写 DIRECTIVES「## 五、推送门禁豁免留痕」节，
    副作用是每次豁免都让工作区变脏，下次提交莫名多带一条文档改动——与
    direct-main 那个死循环同源：审计被写进「要提交的文件」而非「提交本身」。

    改为写 `.git/deskmate-push-exemptions.log`：不进版本控制、不脏工作区、
    仍在本地可查（`.git` 是仓库内部目录，git status 不会列出）。
    """
    import datetime
    git_dir = os.path.join(ROOT, ".git")
    if not os.path.isdir(git_dir):
        return
    path = os.path.join(git_dir, "deskmate-push-exemptions.log")
    stamp = datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S")
    try:
        with io.open(path, "a", encoding="utf-8", newline="") as f:
            f.write(f"{stamp}\t{reason}\n")
    except OSError:
        pass


def main():
    # --root / --skip-gate-reason 是**带值**开关：先手工解析并把值从 argv 摘掉，
    # 再交 reject_unknown 守卫剩余参数（否则值会被当位置参数误报）。
    root = ROOT
    skip = ""
    argv = sys.argv[1:]
    cleaned = [sys.argv[0]]
    i = 0
    while i < len(argv):
        a = argv[i]
        if a in ("--root", "--skip-gate-reason"):
            if i + 1 >= len(argv):
                print(f"❌ {a} 需要一个值")
                return 3
            if a == "--root":
                root = os.path.abspath(argv[i + 1])
            else:
                skip = argv[i + 1]
            i += 2
            continue
        cleaned.append(a)
        i += 1
    bad = _cliargs.reject_unknown(
        cleaned, allow_flags=(), script_name="push_gate.py", max_positional=0)
    if bad:
        return bad
    return run_push_gate(root, skip)


if __name__ == "__main__":
    sys.exit(main())