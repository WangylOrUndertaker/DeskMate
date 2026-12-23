# -*- coding: utf-8 -*-
"""验证意图匹配（D-95 / T-978，外部 IPC 路径）。

复现用户痛点：同义表述命中、否定/询问不执行、兜底给候选。
进程内 E35-E40 已验算法，本脚本补外部可观测路径（无 AI 配置时）。

用法：python tools/test/verify_intent_match.py
退出码：0 全过；1 有 FAIL。
"""
import json
import os
import subprocess
import sys
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "test"))
sys.path.insert(0, os.path.join(ROOT, "tools", "dev"))
from e2e_test import ipc, ipc_authed, wait_status, data_file  # noqa: E402
from _cliargs import reject_unknown  # noqa: E402

EXE = os.path.join(ROOT, "build-ninja", "bin", "DeskMate.exe")
HIST = data_file("conversation.json")  # D-111


def start():
    subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)
    time.sleep(1.0)
    proc = subprocess.Popen([EXE], cwd=ROOT)
    wait_status(timeout=15.0)
    time.sleep(1.0)
    return proc


def last_assistant():
    # D-118 多会话：conversation.json 只存 sessionStorage 指针，正文在
    # conversations/sessions/<activeSessionId>.json；旧单文件结构兜底。
    try:
        with open(HIST, encoding="utf-8") as f:
            root = json.load(f)
        msgs = root.get("messages", [])
        if not msgs:
            idx_path = os.path.join(os.path.dirname(HIST), "conversations", "index.json")
            with open(idx_path, encoding="utf-8") as f:
                idx = json.load(f)
            sid = idx.get("activeSessionId", "")
            sp = os.path.join(os.path.dirname(HIST), "conversations", "sessions", sid + ".json")
            with open(sp, encoding="utf-8") as f:
                msgs = json.load(f).get("messages", [])
        for m in reversed(msgs):
            if m.get("role") == "assistant":
                return m.get("content", "")
    except Exception:
        pass
    return ""


def check(label, ok, fails, detail=""):
    print(f"  {'✅' if ok else '❌'} {label}" + (f"（{detail}）" if detail else ""))
    if not ok:
        fails.append(label)


def main():
    reject_unknown(sys.argv[1:], {})
    fails = []
    proc = start()
    try:
        st = ipc("conv-status")
        if st.get("configured"):
            print("  ⏭ 已配置 AI，本地意图路由项跳过（有AI走function calling+否决）")
            # Ph2 否决：否定句不声明工具→模型只问答不执行。验回复不含工具执行结果。
            ipc_authed("conv-send 我不想读文件")
            # 等回复结束（busy true→false）
            deadline = time.time() + 40
            saw = False
            while time.time() < deadline:
                b = ipc("conv-status").get("busy", False)
                if b:
                    saw = True
                elif saw:
                    break
                time.sleep(0.4)
            time.sleep(0.5)
            r = last_assistant()
            # 否决成功的判据：模型正常问答回复（非空），且不是 read_file 的工具结果
            # （工具结果会含文件内容/报错；否定句应得到"好的/理解"类问答）。
            ok = len(r) > 0 and "文件不存在" not in r and "需要绝对路径" not in r
            check("有AI否定句不执行工具（Ph2否决，模型问答而非工具结果）", ok, fails, r[:50])
            return 0 if not fails else 1

        import tempfile
        marker = "INTENT978%d" % int(time.time())
        tmp = tempfile.NamedTemporaryFile("w", suffix=".txt", delete=False, encoding="utf-8")
        tmp.write("标记 %s" % marker)
        tmp.close()

        # ① 同义表述命中
        ipc_authed("conv-send 看看 %s" % tmp.name)
        time.sleep(0.8)
        r1 = last_assistant()
        check("同义「看看」命中 read_file 读到内容", marker in r1, fails, r1[:40])

        # ② 否定不执行
        ipc_authed("conv-send 我不想读文件")
        time.sleep(0.6)
        r2 = last_assistant()
        check("否定句不执行（先不执行）", "先不执行" in r2 or "否定" in r2, fails, r2[:40])

        # ③ 询问不执行
        ipc_authed("conv-send 读取文件是什么意思")
        time.sleep(0.6)
        r3 = last_assistant()
        check("询问句不执行", "先不执行" in r3 or "询问" in r3, fails, r3[:40])

        # ④ 兜底给候选（不命中时）
        ipc_authed("conv-send 今天天气怎么样")
        time.sleep(0.6)
        r4 = last_assistant()
        check("不命中给候选/引导（非空）", len(r4) > 0, fails, r4[:40])

        os.unlink(tmp.name)
    finally:
        subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)

    print()
    if fails:
        print(f"❌ {len(fails)} 项未过：{fails}")
        return 1
    print("✅ 意图匹配验证全过")
    return 0


if __name__ == "__main__":
    sys.exit(main())
