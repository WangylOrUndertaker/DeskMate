"""验证 T-243：① 模型连通性自检 ② 飞书跨重启保持连接。

为什么必须真机验证：这两个问题用户都是在"界面上看着挺好、实际用不了"之后才报的。
只看代码有没有把状态存下来不算数——要杀进程重启，再看真实状态。
"""
import json
import os
import subprocess
import sys
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.dirname(__file__))
from e2e_test import ipc  # noqa: E402

EXE = os.path.join(ROOT, "build-ninja", "bin", "SpiritPet.exe")
results = []


def check(name, ok, detail=""):
    results.append((name, ok))
    print("  %s %s%s" % ("✅" if ok else "❌", name,
                        ("  | " + detail) if detail else ""))
    return ok


def kill():
    subprocess.run(["taskkill", "/F", "/IM", "SpiritPet.exe"], capture_output=True)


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


print("=" * 64)
print("一、模型连通性自检")
print("=" * 64)
kill()
time.sleep(0.8)
check("程序能启动", start())

st = ipc("conn-check-state")
print("  初始状态: text =", repr(st.get("text")),
      " lastOkAt =", repr(st.get("lastOkAt")))

print("\n  触发自检（真发一次最小请求）…")
r = ipc("conv-check-model")
check("自检命令被接受", r.get("ok") is True, "ok=%r" % r.get("ok"))

# 等真实结果落下来（网络请求快慢不定，最多等 100 秒——首字超时是 90s）
deadline = time.time() + 100
final = None
while time.time() < deadline:
    s = ipc("conn-check-state")
    if not s.get("checking"):
        final = s
        break
    time.sleep(2.0)

if final is None:
    check("自检在 100 秒内结束", False, "一直停在 checking")
else:
    check("自检在 100 秒内结束", True)
    text = final.get("text", "")
    print("  结果: ", text)
    ok_time = bool(final.get("lastOkAt"))
    fail = final.get("failReason") or ""
    if ok_time:
        check("记录下「上次连接成功」时间", True, final["lastOkAt"])
        check("成功时没有残留失败原因", fail == "", "failReason=%r" % fail)
    else:
        # 当前网络/密钥确实不通时，也必须给出可操作原因，不能是空
        check("失败时给出可读原因（不是空）", len(fail) > 0, fail)
        check("失败原因不是「无法识别」这类废话",
              "无法识别" not in fail and len(fail) > 4, fail)

print("\n  重启后自检结论是否保留（这就是「下次打开还能看到」）：")
kill()
time.sleep(0.8)
start()
s2 = ipc("conn-check-state")
print("  重启后: text =", repr(s2.get("text")),
      " lastOkAt =", repr(s2.get("lastOkAt")))
check("自检结论跨重启保留", s2.get("text") == final.get("text") if final else False,
      "before=%r after=%r" % (final.get("text") if final else None, s2.get("text")))

print()
print("=" * 64)
print("二、飞书跨重启保持连接")
print("=" * 64)
f1 = ipc("feishu-check")
print("  重启后首次自检结果:", repr(f1.get("result")))
print("  stateText =", repr(f1.get("stateText")),
      " lastConnectedAt =", repr(f1.get("lastConnectedAt")))
check("飞书自检给出可读结论", len(f1.get("result") or "") > 0,
      str(f1.get("result")))

kill()
time.sleep(0.8)
start()
f2 = ipc("feishu-check")
print("  再重启一次:", repr(f2.get("result")), "| stateText =", repr(f2.get("stateText")))
check("飞书状态在两次重启间一致",
      f1.get("stateText") == f2.get("stateText"),
      "%r vs %r" % (f1.get("stateText"), f2.get("stateText")))

kill()
print()
print("=" * 64)
ok = sum(1 for _, v in results if v)
print("%d/%d 项通过" % (ok, len(results)))
print("=" * 64)
sys.exit(0 if ok == len(results) else 1)
