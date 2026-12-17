# -*- coding: utf-8 -*-
"""复现用户真实流程验证滚动（D-90 / T-973）。

用户报的缺陷流程（原话）：
  「发送一条消息，然后对方回复，回复后我们滚动条没办法滚动了，
    然后切换到其他页面，再回来，又可以滚动了」

旧代码根因：followBottom 自动跟随 + 16ms 定时器在回复期间持续抢 contentY，
与用户滚轮竞争 → 卡死；切页销毁定时器/重建列表 → 恢复。

本环境物理滚轮注入失效，故用 scroll-to 命令直接驱动 contentY（等价用户滚动），
检验**回复结束后滚动是否被程序抢占**：
  ① 发送一条消息，等对方回复结束（busy true→false）。
  ② 把列表滚到中间（scroll-to），静置 2 秒，读 contentY 是否被抢回底部。
     旧代码会被抢（自动跟随/定时器），新代码不会（无竞争机制）。
  ③ 切到待办页再切回对话页，再滚到中间，静置，确认仍不被抢。
  ④ 全程 contentY 可由 scroll-to 自由改变（证明"滚得动"）。

用法：python tools/test/verify_scroll_reply.py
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
    return ipc("scroll-state").get("scroll", {})


def busy():
    return ipc("conv-status").get("busy", False)


def wait_reply_done(timeout=60.0):
    """等回复结束：先等 busy 变 true（请求发出），再等变 false（回复完成）。"""
    deadline = time.time() + timeout
    saw_busy = False
    while time.time() < deadline:
        b = busy()
        if b:
            saw_busy = True
        elif saw_busy:
            return True
        time.sleep(0.3)
    return saw_busy  # 超时但曾 busy 也算回复结束


def scroll_holds(label, fails):
    """滚到中间，再注入一条消息触发内容增高，确认 contentY 不被程序抢占（核心判据）。

    旧缺陷的"抢"发生在内容长高时（回复流式增量/新消息）：自动跟随无条件贴底，
    把用户滚到的中间位置抢回底部。故判据必须**在内容增高后**比对，而非纯静置。
    """
    s = scroll()
    ch, vh = s.get("contentHeight", 0), s.get("viewportHeight", 0)
    if ch <= vh:
        print(f"  ⚠ {label}：内容未超视口（ch={ch:.0f} vh={vh:.0f}），无法测滚动")
        return
    mid = (ch - vh) / 2.0
    ipc(f"scroll-to {mid:.0f}")
    time.sleep(0.3)
    after_set = scroll().get("contentY", 0)
    # 触发内容增高（模拟回复增量/新消息）：旧代码会在此抢回底部。
    ipc("conv-inject assistant|又一条回复，触发内容增高，检验滚动是否被抢。")
    time.sleep(1.0)
    after_grow = scroll().get("contentY", 0)
    # 判据：滚得动（set 生效）且内容增高后不被抢回（用户停在中间，偏差 ≤2px）。
    moved = abs(after_set - mid) <= 2
    held = abs(after_grow - after_set) <= 2
    ok = moved and held
    print(f"  {'✅' if ok else '❌'} {label}：滚到 mid={mid:.0f} → set={after_set:.0f} "
          f"内容增高后={after_grow:.0f}（moved={moved} held={held}）")
    if not ok:
        fails.append(f"{label}：滚动被抢占或滚不动")


def main():
    bad = reject_unknown(sys.argv, script_name="verify_scroll_reply.py", max_positional=0)
    if bad:
        return bad
    proc = start()
    fails = []
    try:
        ipc("open-chat")
        time.sleep(0.5)
        base = ipc("conv-status").get("messageCount", 0)

        # 先注入足够历史让列表可滚（不依赖网络也有内容）。
        for i in range(20):
            role = "user" if i % 2 == 0 else "assistant"
            ipc(f"conv-inject {role}|历史消息 {i+1}，撑高列表用来验证滚动。")
        time.sleep(0.8)

        # ---- ① 发送一条消息，等对方回复结束 ----
        sent = ipc("conv-send 你好，请回复一句话").get("ok", False)
        print(f"  发送消息 ok={sent}（若未配置模型则走注入回复路径）")
        if sent:
            done = wait_reply_done(timeout=60.0)
            print(f"  对方回复结束={done}")
            # ---- ①b 回复完成后自动置底（用户要求：主动触发一次）----
            # 不手动 scroll-to，直接读：busy 下降沿应已触发 scrollToBottom。
            time.sleep(0.5)
            s = scroll()
            auto_bottom = s.get("atBottom", False)
            print(f"  {'✅' if auto_bottom else '❌'} 回复完成自动置底 atBottom={auto_bottom} "
                  f"contentY={s.get('contentY',0):.0f} target={max(0,s.get('contentHeight',0)-s.get('viewportHeight',0)):.0f}")
            if not auto_bottom:
                fails.append("回复完成后未自动置底")
        else:
            # 未配置模型：注入一条 assistant 回复模拟"对方回复"。
            ipc("conv-inject assistant|这是对方的一条回复，用来复现回复后滚动场景。")
            time.sleep(0.5)

        # ---- ② 回复结束后滚到中间，静置看是否被抢（核心）----
        scroll_holds("回复结束后滚动", fails)

        # ---- ③ 切页往返后再滚 ----
        ipc("open-todo")
        time.sleep(0.6)
        ipc("open-chat")
        time.sleep(0.6)
        scroll_holds("切页往返后滚动", fails)

        # ---- ④ 置底仍可用（右键菜单/发送语义保留）----
        s = scroll()
        ch, vh = s.get("contentHeight", 0), s.get("viewportHeight", 0)
        ipc(f"scroll-to {max(0, ch - vh):.0f}")
        time.sleep(0.3)
        at_bottom = scroll().get("atBottom", False)
        print(f"  {'✅' if at_bottom else '❌'} 置底可用 atBottom={at_bottom}")
        if not at_bottom:
            fails.append("置底失效")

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
    print("✅ 用户流程验证全过：回复后滚得动且不被抢 + 切页往返正常 + 置底可用")
    return 0


if __name__ == "__main__":
    sys.exit(main())
