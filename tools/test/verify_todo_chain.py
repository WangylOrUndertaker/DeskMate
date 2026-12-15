#!/usr/bin/env python3
"""T-276 待办链路的真机验证（不经 --selftest 的进程内断言）。

为什么需要这个脚本：E24 的进程内断言已经证明解析层正确、数量也对，
但 `handled`/`created` 两个字段回读为 false。这可能是
  (a) 产品逻辑真的没把结果填对，或
  (b) 断言取值/命令分发哪里绕了一层。
两者修法完全不同，而 --selftest 只能给出一个 PASS/FAIL，
分不清是哪一种。所以用真机驱动同一条命令，看**原始 JSON**。

用法（项目根目录，先确保DeskMate在运行）：
    python tools/test/verify_todo_chain.py
"""
import json
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from e2e_test import ipc   # 复用已有的管道驱动，不另写一套

EXE = r"F:\桌面宠物\build-ninja\bin\DeskMate.exe"


def say(text):
    """驱动 todo-say，返回原始回复 dict。"""
    return ipc("todo-say|" + text)


def todos():
    """当前待办列表。"""
    return ipc("todo-list").get("todos", [])


def main():
    # 确保有一个实例在跑
    try:
        running = ipc("status").get("ok", False)
    except Exception:
        running = False
    if not running:
        subprocess.Popen([EXE])
        for _ in range(30):
            time.sleep(0.5)
            try:
                if ipc("status").get("ok"):
                    break
            except Exception:
                pass
        else:
            print("FAIL: DeskMate没能启动")
            return 1

    print("=" * 62)
    print("T-276 待办链路真机验证")
    print("=" * 62)

    n_before = len(todos())
    print(f"\n初始待办数 = {n_before}")

    # ---- 用例 1：缺时间 → 必须反问，且不建 ----
    print("\n[1] 「提醒我交周报」——缺时间，必须反问且不建")
    r = say("提醒我交周报")
    print(f"    原始回复: {json.dumps(r, ensure_ascii=False)}")
    n1 = len(todos())
    c1 = (r.get("handled") is True
          and r.get("created") is False
          and "什么时候" in r.get("reply", "")
          and n1 == n_before)
    print(f"    → handled={r.get('handled')} created={r.get('created')} "
          f"数={n_before}→{n1}  {'PASS' if c1 else 'FAIL'}")

    # ---- 用例 2：补时间 → 必须真的建成 ----
    print("\n[2] 「明天九点」——补时间，必须真的建成")
    r = say("明天九点")
    print(f"    原始回复: {json.dumps(r, ensure_ascii=False)}")
    tl = todos()
    n2 = len(tl)
    c2 = (r.get("handled") is True
          and r.get("created") is True
          and n2 == n_before + 1)
    print(f"    → handled={r.get('handled')} created={r.get('created')} "
          f"数={n1}→{n2}  {'PASS' if c2 else 'FAIL'}")
    if n2 > n_before:
        print(f"    新建成: {json.dumps(tl[-1], ensure_ascii=False)}")

    # ---- 用例 3：一句含两槽 → 直接建 ----
    print("\n[3] 「后天下午3点提醒我开会」——两槽都齐，直接建")
    r = say("后天下午3点提醒我开会")
    print(f"    原始回复: {json.dumps(r, ensure_ascii=False)}")
    tl2 = todos()
    n3 = len(tl2)
    c3 = r.get("created") is True and n3 == n2 + 1
    print(f"    → created={r.get('created')} 数={n2}→{n3}  {'PASS' if c3 else 'FAIL'}")

    # ---- 用例 4：闲聊不得触发 ----
    print("\n[4] 「我今天好累」——闲聊，不得触发")
    r = say("我今天好累")
    n4 = len(todos())
    c4 = r.get("handled") is False and n4 == n3
    print(f"    → handled={r.get('handled')} 数={n3}→{n4}  {'PASS' if c4 else 'FAIL'}")

    # ---- 清理 ----
    say("取消")
    for t in todos():
        if t.get("title") in ("交周报", "开会"):
            ipc("todo-remove " + t.get("id", ""))
    n_after = len(todos())
    print(f"\n清理后待办数 = {n_after}（应回到 {n_before}）")

    results = [c1, c2, c3, c4]
    passed = sum(results)
    print("\n" + "=" * 62)
    print(f"合计 4 项：PASS {passed} / FAIL {4 - passed}")
    print("=" * 62)
    return 0 if passed == 4 else 1


if __name__ == "__main__":
    sys.exit(main())