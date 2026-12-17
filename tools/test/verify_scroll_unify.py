# -*- coding: utf-8 -*-
"""滚动统一验证（D-90 / T-973）：IPC 读几何 + 截图，不注入滚轮。

本环境滚轮注入整体失效（交接文档 4.7），故用 IPC 读 ScrollArea 几何 +
截图核对，不依赖物理滚轮。验证三件事：
  ① 聊天置底：注入多条消息后，最后一条完整可见（atBottom 且 contentY 合理）。
  ② 静置不漂移：contentY 在静置期间无人改写（不弹来弹去）。
  ③ 四页可滚动容器都走 ScrollArea（scroll-state available=true）。

用法：python tools/test/verify_scroll_unify.py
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


def start():
    subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)
    time.sleep(1.0)
    proc = subprocess.Popen([EXE], cwd=ROOT)
    wait_status(timeout=15.0)
    time.sleep(1.0)
    return proc


def scroll():
    r = ipc("scroll-state")
    return r.get("scroll", {})


def main():
    bad = reject_unknown(sys.argv, script_name="verify_scroll_unify.py", max_positional=0)
    if bad:
        return bad
    proc = start()
    fails = []
    try:
        # ---- ① 四页 ScrollArea 可达 ----
        for page in ("chat", "todo", "features", "settings"):
            ipc("open-" + page)
            time.sleep(0.6)
            s = scroll()
            ok = s.get("available") is True
            print(f"  {'✅' if ok else '❌'} {page} 页 ScrollArea 可达 available={s.get('available')}")
            if not ok:
                fails.append(f"{page} ScrollArea 不可达")

        # ---- ② 聊天置底：注入 30 条消息，最后一条应完整可见 ----
        ipc("open-chat")
        time.sleep(0.5)
        base = ipc("conv-status").get("messageCount", 0)
        for i in range(30):
            role = "user" if i % 2 == 0 else "assistant"
            ipc(f"conv-inject {role}|滚动验证消息第 {i+1} 条，这是一段用来撑高列表的文字。")
        time.sleep(1.0)
        # 置底由 ScrollArea.stickToBottom + 进页/注入触发；这里显式确认几何。
        s = scroll()
        cy, ch, vh = s.get("contentY", 0), s.get("contentHeight", 0), s.get("viewportHeight", 0)
        at_bottom = s.get("atBottom", False)
        # 贴底判据：contentY ≈ contentHeight - viewportHeight（高度稳定，Column 立即创建）。
        target = max(0, ch - vh)
        near = abs(cy - target) <= 2
        ok = at_bottom and near and ch > vh
        print(f"  {'✅' if ok else '❌'} 聊天置底：contentY={cy:.0f} target={target:.0f} "
              f"contentHeight={ch:.0f} viewport={vh:.0f} atBottom={at_bottom}")
        if not ok:
            fails.append("聊天注入 30 条后未贴底")

        # ---- ③ 静置不漂移：contentY 在 3 秒内无人改写 ----
        before = scroll().get("contentY", 0)
        time.sleep(3.0)
        after = scroll().get("contentY", 0)
        stable = abs(after - before) <= 1
        print(f"  {'✅' if stable else '❌'} 静置不漂移：before={before:.0f} after={after:.0f}")
        if not stable:
            fails.append("静置期间 contentY 漂移")

        # 恢复用户对话现场
        ipc(f"conv-truncate {base}")
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()

    print()
    if fails:
        print(f"❌ {len(fails)} 项未过：{'；'.join(fails)}")
        return 1
    print("✅ 滚动统一验证全过：四页 ScrollArea 可达 + 聊天置底 + 静置不漂移")
    return 0


if __name__ == "__main__":
    sys.exit(main())
