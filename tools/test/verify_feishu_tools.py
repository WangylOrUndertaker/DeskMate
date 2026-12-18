# -*- coding: utf-8 -*-
"""验证飞书直连与能力工具化（D-97 / T-980，外部 IPC 真链路）。

验：① 13 个能力全部注册为工具（模型看得见）；② query_feishu 未授权时给设置页
可操作引导（不编数据）；③ 待办查/完成/删三工具真链路可执行。

进程内 E41-E43 已验断言，本脚本补外部可观测路径。
用法：python tools/test/verify_feishu_tools.py
退出码：0 全过；1 有 FAIL。
"""
import os
import subprocess
import sys
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "test"))
sys.path.insert(0, os.path.join(ROOT, "tools", "dev"))
from e2e_test import ipc, wait_status  # noqa: E402
from _cliargs import reject_unknown  # noqa: E402

EXE = os.path.join(ROOT, "build-ninja", "bin", "DeskMate.exe")
EXPECT = ["read_file", "list_dir", "write_file", "match_rule",
          "create_todo", "list_tasks", "list_todos", "complete_todo",
          "remove_todo", "query_feishu", "fetch_url", "search_site", "web_search"]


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


def main():
    reject_unknown(sys.argv[1:], {})
    fails = []
    start()
    try:
        # ① 13 工具全注册
        tools = ipc("tool-list").get("tools", [])
        names = [t.get("name") for t in tools]
        miss = [n for n in EXPECT if n not in names]
        check("13 个能力全注册为工具", not miss, fails,
              f"实际 {len(names)} 个" + (f"，缺 {miss}" if miss else ""))

        # ② query_feishu：未授权给引导 / 已授权返数据（都不许编）
        r = ipc("tool-run query_feishu|{\"text\":\"查本月考勤\"}")
        ok = r.get("ok", False)
        if ok:
            res = str(r.get("result", ""))
            check("飞书已授权：返回真实数据非空", len(res) > 0, fails, res[:50])
        else:
            err = str(r.get("error", ""))
            actionable = ("设置页" in err) or ("授权" in err) or ("连接" in err)
            check("飞书未授权：给可操作引导（不编数据）", actionable, fails, err[:60])

        # ③ 待办三工具真链路：建 → 查 → 完成
        add = ipc('tool-run create_todo|{"text":"明天九点 验证待办工具"}')
        check("create_todo 可执行", add.get("ok", False), fails, str(add.get("error", ""))[:40])
        lst = ipc("tool-run list_todos|{}")
        lst_ok = lst.get("ok", False) and "验证待办工具" in str(lst.get("result", ""))
        check("list_todos 列出刚建的待办", lst_ok, fails, str(lst.get("result", ""))[:50])

        # 从结果里取 id 后标完成
        import re
        m = re.search(r"id=(\d+)", str(lst.get("result", "")))
        if m:
            tid = m.group(1)
            comp = ipc('tool-run complete_todo|{"id":"%s"}' % tid)
            check("complete_todo 标记完成", comp.get("ok", False), fails,
                  str(comp.get("result", comp.get("error", "")))[:40])
            # 不存在的 id 应如实失败
            bad = ipc('tool-run remove_todo|{"id":"99999"}')
            check("remove_todo 不存在 id 如实失败", not bad.get("ok", False), fails)
        else:
            check("complete_todo 标记完成", False, fails, "未能从列表取到 id")

        # 清理探针待办
        for line in str(lst.get("result", "")).splitlines():
            mm = re.search(r"id=(\d+)", line)
            if mm and "验证待办工具" in line:
                ipc('tool-run remove_todo|{"id":"%s"}' % mm.group(1))
    finally:
        subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)

    print()
    if fails:
        print(f"❌ {len(fails)} 项未过：{fails}")
        return 1
    print("✅ 飞书直连与能力工具化验证全过")
    return 0


if __name__ == "__main__":
    sys.exit(main())
