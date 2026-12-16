#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""推送前静态门禁共享模块（T-956 / D-82，堵 D-20 老坑）。

为什么单独抽一个模块：真实提交路径有三条——git commit 钩子、sync-github.ps1、
git_push_history.py（API 直传回退）。前两条已有门禁，第三条此前**裸奔**：
代理阻断 git 协议时走它直传远端，任何静态违规都拦不住（D-20 同构暗道）。
判据必须同源：本模块直接复用 sp.py 的 GATES 清单（单一事实源），
三条路径查同一套规则，不再各抄一份漂移。

豁免必须留痕（铁律 20）：--skip-gate-reason 理由 ≥6 字，自动追加进
DIRECTIVES「## 五、推送门禁豁免留痕」台账；缺理由拒绝执行。

用法（被 git_push_history.py 调用，也可独立跑）：
    python tools/dev/push_gate.py [--root .] [--skip-gate-reason "理由"]
退出码：0 门禁通过（或合法豁免）；1 门禁失败；2 豁免缺理由。
"""
import io
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import _cliargs

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def run_push_gate(root, skip_reason=""):
    """跑 sp.py GATES 同款静态门禁。返回退出码（0 通过 / 1 失败 / 2 豁免缺理由）。

    skip_reason 非空 = 申请豁免：理由必须 ≥6 字，记入 DIRECTIVES 台账后放行。
    """
    if skip_reason is not None and skip_reason != "":
        reason = skip_reason.strip()
        if len(reason) < 6:
            print("❌ 推送门禁豁免必须带 ≥6 字理由（铁律 20：豁免必须留痕）。")
            print("   修复：--skip-gate-reason \"门禁本身刚修好，静态检查暂不可用\"")
            return 2
        _record_skip(reason)
        print(f"⚠ 推送门禁已豁免，理由：{reason}（已记入 DIRECTIVES 台账）")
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
    """把推送门禁豁免理由追加进 DIRECTIVES 台账（只追加不覆盖）。"""
    import datetime
    path = os.path.join(ROOT, "docs", "DIRECTIVES.md")
    try:
        with io.open(path, encoding="utf-8") as f:
            content = f.read()
    except OSError:
        return
    stamp = datetime.date.today().isoformat()
    entry = f"- {stamp}：{reason}\n"
    section = "## 五、推送门禁豁免留痕"
    if section in content:
        idx = content.index(section)
        nxt = content.find("\n## ", idx + len(section))
        if nxt < 0:
            content = content.rstrip() + "\n" + entry
        else:
            content = content[:nxt].rstrip() + "\n" + entry + content[nxt:]
    else:
        content = content.rstrip() + (
            f"\n\n---\n\n{section}\n\n"
            "> 每次推送门禁豁免（--skip-gate-reason）自动追加（T-956）。只追加不覆盖。\n\n"
        ) + entry
    try:
        with io.open(path, "w", encoding="utf-8", newline="") as f:
            f.write(content)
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