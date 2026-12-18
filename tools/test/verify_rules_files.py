# -*- coding: utf-8 -*-
"""验证外部规则 + 本地文件读写真链路（D-103 / T-986，外部 IPC）。

验：① 默认路径正确（%LOCALAPPDATA%/DeskMate 与 DeskMateRule）；
② write_file 相对名落配置目录（不存在自动创建）+ 读回一致；
③ write_file ..逃逸拒绝 / 空内容拒绝；
④ match_rule 目录不存在如实报 + 引导；
⑤ match_rule 有规则命中含完整路径；⑥ 未匹配列出现有文件。
测后恢复用户原配置（不污染）。

用法：python tools/test/verify_rules_files.py
退出码：0 全过；1 有 FAIL。
"""
import json
import os
import subprocess
import sys
import tempfile
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "test"))
sys.path.insert(0, os.path.join(ROOT, "tools", "dev"))
from e2e_test import ipc, wait_status  # noqa: E402
from _cliargs import reject_unknown  # noqa: E402

EXE = os.path.join(ROOT, "build-ninja", "bin", "DeskMate.exe")


def start():
    subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)
    time.sleep(1.0)
    proc = subprocess.Popen([EXE], cwd=ROOT)
    wait_status(timeout=15.0)
    time.sleep(1.0)
    return proc


def check(label, ok, fails, detail=""):
    print(f"  {'✅' if ok else '❌'} {label}" + (f"（{detail}）" if detail else ""))
    if not ok:
        fails.append(label)


def tool(name, args):
    return ipc("tool-run %s|%s" % (name, json.dumps(args, ensure_ascii=False)))


def main():
    reject_unknown(sys.argv[1:], {})
    fails = []
    start()
    tmp = tempfile.mkdtemp()
    try:
        ps = ipc("path-state").get("paths", {})
        check("默认保存路径=%LOCALAPPDATA%/DeskMate",
              ps.get("defaultSaveDir", "").endswith("/DeskMate")
              and "AppData/Local" in ps.get("defaultSaveDir", ""),
              fails, ps.get("defaultSaveDir", ""))
        check("默认规则目录=%LOCALAPPDATA%/DeskMateRule",
              ps.get("defaultRuleDir", "").endswith("/DeskMateRule"),
              fails, ps.get("defaultRuleDir", ""))

        saved = ipc("path-state").get("paths", {})
        # ② write_file 相对名 → 配置目录（自动创建子目录）+ 读回
        sub = os.path.join(tmp, "auto_sub").replace("\\", "/")
        ipc("path-config %s|" % sub)
        w = tool("write_file", {"path": "probe.txt", "content": "探针内容ABC"})
        check("write_file 相对名落配置目录(自动创建)", w.get("ok", False), fails,
              str(w.get("result", w.get("error", "")))[:60])
        probe = os.path.join(sub.replace("/", os.sep), "probe.txt")
        content_ok = os.path.exists(probe) and open(probe, encoding="utf-8").read() == "探针内容ABC"
        check("write_file 读回内容一致", content_ok, fails)

        # ③ ..逃逸 / 空内容拒绝
        esc = tool("write_file", {"path": "../escape.txt", "content": "x"})
        check("write_file ..逃逸拒绝", not esc.get("ok", False), fails)
        empty = tool("write_file", {"path": "e.txt", "content": ""})
        check("write_file 空内容拒绝", not empty.get("ok", False), fails)

        # ④ match_rule 目录不存在
        ipc("path-config |C:/__no_such_rule_dir_verify__")
        miss = tool("match_rule", {"query": "工时"})
        check("match_rule 目录不存在如实报+引导",
              not miss.get("ok", False) and "规则目录" in str(miss.get("error", "")), fails)

        # ⑤ 有规则命中含完整路径
        rule_dir = os.path.join(tmp, "rules").replace("\\", "/")
        os.makedirs(rule_dir, exist_ok=True)
        with open(os.path.join(rule_dir.replace("/", os.sep), "工时规则.txt"), "w", encoding="utf-8") as f:
            f.write("午休扣1.25h，周标准46.5h")
        ipc("path-config |%s" % rule_dir)
        hit = tool("match_rule", {"query": "工时"})
        check("match_rule 有规则命中含完整路径",
              hit.get("ok", False) and "工时规则.txt" in str(hit.get("result", ""))
              and rule_dir in str(hit.get("result", "")), fails)

        # ⑥ 未匹配列出现有文件
        no = tool("match_rule", {"query": "zzzz"})
        check("match_rule 未匹配列出现有文件",
              not no.get("ok", False) and "工时规则" in str(no.get("error", "")), fails)

        # 恢复原配置
        ipc("path-config %s|%s" % (saved.get("saveDir", ""), saved.get("ruleDir", "")))
    finally:
        subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)
        import shutil
        shutil.rmtree(tmp, ignore_errors=True)

    print()
    if fails:
        print(f"未过 {len(fails)} 项：{fails}")
        return 1
    print("全过")
    return 0


if __name__ == "__main__":
    sys.exit(main())
