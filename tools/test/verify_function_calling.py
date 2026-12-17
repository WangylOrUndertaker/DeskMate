# -*- coding: utf-8 -*-
"""验证付费模型 function calling 真实链路（D-92 / T-975，可选）。

需要本机已配置可达的付费 OpenAI 兼容接口（设置页填好地址/模型/密钥）。
未配置时本脚本如实跳过（退出码 0），不视为缺陷——本地路径已由
verify_plugin_tools.py 覆盖，本脚本只补"模型真调工具"这一段。

流程：
  ① 建一个含唯一标记的临时文件；
  ② conv-send 让模型读取该文件并回答（模型应调 read_file 工具）；
  ③ 等回复结束，断言回复里含该标记（证明模型经工具拿到真实内容，而非编造）。

用法：python tools/test/verify_function_calling.py
"""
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


def busy():
    return ipc("conv-status").get("busy", False)


def wait_done(timeout=90.0):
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
    proc = start()
    try:
        st = ipc("conv-status")
        if not st.get("configured"):
            print("⏭ 未配置付费 AI 接口，跳过 function calling 真实链路验证")
            print("   （本地路径已由 verify_plugin_tools.py 覆盖；配置后可重跑本脚本）")
            return 0

        marker = "DM975FC%d" % int(time.time())
        tmp = tempfile.NamedTemporaryFile("w", suffix=".txt", delete=False,
                                          encoding="utf-8")
        tmp.write("这是验证文件，唯一标记是 %s，请原样读出。" % marker)
        tmp.close()

        before = ipc("conv-status").get("messageCount", 0)
        prompt = "请用 read_file 工具读取文件 %s 的内容，然后告诉我里面的唯一标记是什么。" % tmp.name
        sent = ipc("conv-send " + prompt).get("ok", False)
        print("  发送 ok=%r（模型应调 read_file）" % sent)
        done = wait_done(90.0)
        print("  回复结束=%r" % done)
        time.sleep(0.5)

        # 读最后一条 assistant 消息
        msgs = ipc("conv-status").get("messageCount", 0)
        # conv-status 不返回正文，用 conv-inject 之外的读路径：直接读历史文件
        import json
        hist_path = os.path.join(os.path.expanduser("~"), ".workbuddy",
                                 "pet-conversation.json")
        reply_text = ""
        try:
            with open(hist_path, encoding="utf-8") as f:
                hist = json.load(f).get("messages", [])
            for m in reversed(hist):
                if m.get("role") == "assistant":
                    reply_text = m.get("content", "")
                    break
        except Exception:
            pass
        os.unlink(tmp.name)

        ok = sent and done and (marker in reply_text)
        print("  %s 模型经 read_file 拿到真实标记 %s" % ("✅" if ok else "❌", marker))
        if not ok:
            print("     回复片段：%r" % reply_text[:120])
            return 1
        print("✅ function calling 真实链路验证通过")
        return 0
    finally:
        subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)


if __name__ == "__main__":
    sys.exit(main())
