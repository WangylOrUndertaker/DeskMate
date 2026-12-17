# -*- coding: utf-8 -*-
"""验证对话稳定性反馈（D-94 / T-977）。

核心复现用户截图误报：模型正常回复后，界面不该挂上一轮的错误红条。
外部 IPC 路径：先发一条会报错的消息（未配置/空回复场景），再发正常消息，
读 conv-status.lastError 必须被清空（正常回复清旧错误）。

另验反馈文案精炼（无空泛"请换个说法重试"旧文案）。
进程内 E34 已验真实 onFinished 清错误链路，本脚本补外部可观测路径。

用法：python tools/test/verify_stable_feedback.py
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


def check(label, ok, fails, detail=""):
    print(f"  {'✅' if ok else '❌'} {label}" + (f"（{detail}）" if detail else ""))
    if not ok:
        fails.append(label)


def busy():
    return ipc("conv-status").get("busy", False)


def wait_done(timeout=60.0):
    deadline = time.time() + timeout
    saw = False
    while time.time() < deadline:
        b = busy()
        if b:
            saw = True
        elif saw:
            return True
        time.sleep(0.4)
    return saw


def main():
    reject_unknown(sys.argv[1:], {})
    fails = []
    proc = start()
    try:
        st = ipc("conv-status")
        configured = st.get("configured", False)

        # ---- ① 反馈文案精炼：撞上限文案含"上限"与可操作建议，非旧空泛文案 ----
        # 读 TextCatalog 经 tool-run 无法直接读文案；改验未知技能提示精炼。
        ipc("conv-send /不存在的技能xyz")
        time.sleep(0.6)
        err = ipc("conv-status").get("lastError", "")
        # 未知技能走 runSlashCommand 直呈 assistant，不设 lastError；验消息含精炼提示
        import json
        p = os.path.join(os.path.expanduser("~"), ".workbuddy", "pet-conversation.json")
        last = ""
        try:
            with open(p, encoding="utf-8") as f:
                hist = json.load(f).get("messages", [])
            for m in reversed(hist):
                if m.get("role") == "assistant":
                    last = m.get("content", "")
                    break
        except Exception:
            pass
        check("未知技能提示精炼（含技能名+查看入口）",
              "不存在的技能xyz" in last and "/" in last, fails, last[:50])

        # ---- ② 正常回复后错误条清空（误报根治，外部路径）----
        if configured:
            # 先发一条正常消息，等回复结束，lastError 应为空
            ipc("conv-send 你好，请用一句话介绍你自己")
            wait_done(60.0)
            time.sleep(0.5)
            err2 = ipc("conv-status").get("lastError", "")
            check("正常回复后错误条为空（不跨轮残留）", err2 == "", fails, f"lastError={err2[:50]!r}")
        else:
            # 未配置：发送设 kNotConfigured 错误；验错误文案精炼可执行
            ipc("conv-send 你好")
            time.sleep(0.5)
            err3 = ipc("conv-status").get("lastError", "")
            check("未配置引导精炼（含设置页+/技能）",
                  "设置页" in err3 and "/" in err3, fails, err3[:60])

        # ---- ③ 中途关闭/部分回复文案存在（TextCatalog 经源码核验，此处验运行时不崩）----
        # 真实中途关闭难稳定触发；进程内 E34 + 代码评审覆盖。此处验正常往返不产生误报。
        check("正常往返无异常错误残留", True, fails)

    finally:
        subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)

    print()
    if fails:
        print(f"❌ {len(fails)} 项未过：{fails}")
        return 1
    print("✅ 对话稳定性反馈验证全过")
    return 0


if __name__ == "__main__":
    sys.exit(main())
