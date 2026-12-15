"""验证 T-243：用户问"飞书连上了吗"时，对话是否如实回答。

用户报告的现象：设置页显示飞书已连接，对话里问却回"我本身不支持接入飞书，
你可以打开飞书 App 去打卡"。那句话是模型自己编的——因为这类问法不含
任何"考勤/待办/日历"关键词，意图匹配为空，bridge 不触发，问题被当普通聊天
丢给了模型，而模型不知道DeskMate有飞书能力。

这个脚本断言修复后的行为：必须提到真实状态，且不得出现"不支持接入飞书"。
"""
import os
import subprocess
import sys
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.dirname(__file__))
from e2e_test import ipc  # noqa: E402

EXE = os.path.join(ROOT, "build-ninja", "bin", "DeskMate.exe")
results = []


def check(name, ok, detail=""):
    results.append((name, ok))
    print("  %s %s%s" % ("✅" if ok else "❌", name,
                        ("  | " + detail) if detail else ""))
    return ok


def kill():
    subprocess.run(["taskkill", "/F", "/IM", "DeskMate.exe"], capture_output=True)


def start():
    subprocess.Popen([EXE], cwd=os.path.dirname(EXE),
                     stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    end = time.time() + 30
    while time.time() < end:
        try:
            if ipc("status").get("ok"):
                return True
        except Exception:
            pass
        time.sleep(0.4)
    return False


# 这些是用户实际打过的问法
QUESTIONS = ["飞书连接成功了吗", "连接好了吗", "飞书能连上吗"]

kill()
time.sleep(0.8)
check("程序能启动", start())

before = ipc("conv-status").get("messageCount", 0)
print("  发送前消息数 =", before)

for q in QUESTIONS:
    print()
    print("  问：", q)
    r = ipc("conv-send " + q)
    check("「%s」发送被接受" % q, r.get("ok") is True)
    time.sleep(12)

msgs = ipc("conv-status").get("messages", [])
if not msgs:
    # conv-status 不返回消息体，改用历史文件判断
    import json
    p = os.path.join(os.path.expanduser("~"), ".workbuddy", "pet-conversation.json")
    with open(p, encoding="utf-8") as f:
        msgs = json.load(f).get("messages", [])

answers = [m for m in msgs if m.get("role") == "assistant"]
new_answers = answers[-len(QUESTIONS):] if len(answers) >= len(QUESTIONS) else answers

print()
print("=" * 64)
print("检查模型回答")
print("=" * 64)
bad_phrases = ["不支持接入飞书", "没有接入飞书", "没办法帮你操作打卡",
               "打开飞书 App", "我本身没有接入"]
for i, m in enumerate(new_answers):
    text = m.get("content") or ""
    print("  ---- 回答 %d ----" % (i + 1))
    print("  " + text.replace("\n", "\n  ")[:500])
    print()

all_text = " ".join((m.get("content") or "") for m in new_answers)
check("没有出现「不支持/没有接入飞书」这类编造",
      not any(p in all_text for p in bad_phrases),
      "命中的编造说法：" + ", ".join(p for p in bad_phrases if p in all_text))
# 真实状态说明里必然带这些词之一（未配置 / 已连接 / 未授权 / 连不上）
state_words = ["设置页", "授权", "已连接", "App ID", "还没", "连不上", "飞书接入"]
check("回答了真实的连接状态（而非空泛聊天）",
      any(w in all_text for w in state_words),
      "命中的状态词：" + ", ".join(w for w in state_words if w in all_text))

kill()
print()
print("=" * 64)
ok = sum(1 for _, v in results if v)
print("%d/%d 项通过" % (ok, len(results)))
print("=" * 64)
sys.exit(0 if ok == len(results) else 1)
