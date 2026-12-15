#!/usr/bin/env python3
"""T-288 步骤 1 的一次性探针：验证外壳路径下命令通道真的走 AppShell。

为什么单独写这个而不是直接跑 selftest.ps1：
selftest 验的是**旧宠物路径**下的 E1~E28。步骤 1 的验收点是
「外壳下的 status / open-* 由 AppShell 回答」，这必须在对端**实际是
--shell 进程**时才有意义。selftest 起的是宠物进程，验不到这条。

用法：python tools/test/probe_shell_cmd.py
退出码 0 = 全部通过。
"""
import json
import os
import subprocess
import sys
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "test"))
EXE = os.path.join(ROOT, "build-ninja", "bin", "DeskMate.exe")

from e2e_test import ipc   # noqa: E402  复用已有的命名管道客户端


def main():
    subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"],
                   capture_output=True)
    time.sleep(0.5)

    proc = subprocess.Popen([EXE, "--shell"])
    # 等管道就绪：单实例守卫要拿锁、QML 要加载，2.5s 是实测的稳妥值。
    time.sleep(3.0)

    fail = 0

    def check(cond, name, detail=""):
        nonlocal fail
        if cond:
            print(f"  \u2705 {name}")
        else:
            fail += 1
            print(f"  \u274c {name} {detail}")

    try:
        r = ipc("status")
        st = r.get("status", {})
        print("status =", json.dumps(st, ensure_ascii=False)[:400])

        # 关键判据 1：status 由外壳回答 —— 必须含 shell 段。
        # 宠物路径的 statusJson 没有 "shell" 键（它有 bubble/skin/petSize）。
        check("shell" in st, "status 含 shell 段（证明由 AppShell 回答）",
              f"keys={list(st)}")
        check(st.get("shell", {}).get("trayTip") == "DeskMate",
              "status.shell.trayTip = DeskMate",
              st.get("shell", {}).get("trayTip"))

        # 关键判据 2：宠物时代的字段必须消失。
        # 这是"真的换宿主了"而不是"两个都报"的证据。
        for dead in ("bubble", "skin", "petSize"):
            check(dead not in st, f"status 不再报 {dead}")

        # 命令通道 open-settings 要能让外壳切页
        r = ipc("open-settings")
        check(r.get("ok") is True, "open-settings 返回 ok")
        time.sleep(0.4)
        st = ipc("status").get("status", {})
        check(st.get("shell", {}).get("page") == "settings",
              "open-settings 后 page=settings",
              st.get("shell", {}).get("page"))

        # open-chat 要能切回对话页，且诊断计数器递增（QML→C++ 链路通）
        before = ipc("status").get("status", {}).get("shell", {}).get("page")
        r = ipc("open-chat")
        check(r.get("ok") is True, "open-chat 返回 ok")
        check(r.get("page") == "chat", "open-chat 返回 page=chat", r.get("page"))
        check(isinstance(r.get("panelRequestCount"), int)
              and r["panelRequestCount"] > 0,
              "open-chat 触发 conversation->openPanel()",
              r.get("panelRequestCount"))

        # 提醒链路：加一条立即到点的待办，气泡状态必须由外壳记录并进 status。
        # 这是 T-288 最容易断的一条——PetEngine 删了之后没人订阅 bus 信号
        # 的话，待办照常存盘、命令照常返回 ok，但永远不会弹。
        r = ipc("todo-add 探针提醒 | +50")
        tid = r.get("id")
        check(bool(tid), "todo-add 返回 id", r)
        time.sleep(1.2)
        rem = ipc("status").get("status", {}).get("reminder", {})
        check(rem.get("visible") is True, "到点后 reminder.visible=true", rem)
        check(rem.get("id") == tid, "reminder.id 与新增待办一致",
              f"{rem.get('id')} vs {tid}")
        # 布局契约：横幅不得压住导航、不得被内容区盖住、不得压住消息区。
        # 这三条是本轮**真图才发现**的故障，此前所有断言全绿。
        # 数据全对（title/body/visible 都对）但用户看见的是被裁一半的卡片。
        lay = ipc("status").get("reminderLayout", {})
        print("reminderLayout =", json.dumps(lay, ensure_ascii=False))
        check(lay.get("available") is True, "能读到 QML 布局几何", lay)
        check(lay.get("clearsNav") is True,
              "横幅不压住导航栏", f"banner.x={lay.get('banner', {}).get('x')} nav.right={lay.get('nav', {}).get('x', 0) + lay.get('nav', {}).get('width', 0)}")
        check(lay.get("aboveContent") is True, "横幅在内容区上方（不重叠）", lay)
        check(lay.get("notClipped") is True,
              "横幅高度完整（按钮行没被裁）",
              f"h={lay.get('banner', {}).get('height')}")

        if tid:
            ipc(f"todo-remove {tid}")

    finally:
        try:
            ipc("quit")
        except Exception:
            pass
        time.sleep(0.4)
        if proc.poll() is None:
            proc.kill()

    print(f"\n结果：{'PASS' if fail == 0 else f'{fail} FAIL'}")
    return 0 if fail == 0 else 1


if __name__ == "__main__":
    sys.exit(main())