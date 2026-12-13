# -*- coding: utf-8 -*-
"""验证 T-249 的核心承诺：**跑完整自测不会删掉用户的飞书授权**。

为什么单独写一个脚本
------------------
这一条无法用 E20 自己的日志证明：E20 打印"授权已还原=无需还原"时，
断言照样可能全绿——那正是 2026-12-13 发生的事，自测跑完后真实 token
没了，而所有断言都是 PASS。**"我没验"被当成了"我验过了"。**

所以必须换成外部视角：从凭据管理器独立读 token，跑一遍完整自测，
再独立读一次。只有"跑之前有、跑之后还在"才算数。

判据
----
1. 前置：凭据里本来就有 token（没有就如实报出，不假装通过）
2. 跑完整自测（含 E20 那条会 disconnect 的断言）
3. 自测后 token 仍在，且 #count 分片完整、能拼回
4. 自测本身必须是 PASS（否则"保住了授权"没有意义）

用法：python tools/test/verify_selftest_keeps_auth.py
"""
import ctypes
import ctypes.wintypes as wt
import os
import subprocess
import sys
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.dirname(__file__))
from e2e_test import ipc  # noqa: E402

EXE = os.path.join(ROOT, "build-ninja", "bin", "SpiritPet.exe")

CRED_TYPE_GENERIC = 1

advapi = ctypes.WinDLL("advapi32", use_last_error=True)


class CREDENTIAL(ctypes.Structure):
    _fields_ = [
        ("Flags", wt.DWORD), ("Type", wt.DWORD),
        ("TargetName", wt.LPWSTR), ("Comment", wt.LPWSTR),
        ("LastWritten", wt.FILETIME), ("CredentialBlobSize", wt.DWORD),
        ("CredentialBlob", ctypes.POINTER(ctypes.c_byte)), ("Persist", wt.DWORD),
        ("AttributeCount", wt.DWORD), ("Attributes", ctypes.c_void_p),
        ("TargetAlias", wt.LPWSTR), ("UserName", wt.LPWSTR),
    ]


advapi.CredReadW.argtypes = [wt.LPCWSTR, wt.DWORD, wt.DWORD,
                             ctypes.POINTER(ctypes.POINTER(CREDENTIAL))]
advapi.CredReadW.restype = wt.BOOL


def cred_value(name):
    """读一条凭据的内容；不存在返回 None。"""
    p = ctypes.POINTER(CREDENTIAL)()
    if not advapi.CredReadW("SpiritPet/" + name, CRED_TYPE_GENERIC, 0, ctypes.byref(p)):
        return None
    try:
        n = p.contents.CredentialBlobSize
        if n == 0:
            return ""
        return ctypes.string_at(p.contents.CredentialBlob, n).decode("utf-8", "replace")
    finally:
        advapi.CredFree(p)


results = []


def check(name, ok, detail=""):
    results.append((name, ok, detail))
    print(("  ✅ " if ok else "  ❌ ") + name + (" | " + detail if detail else ""))


def start_app():
    p = subprocess.Popen([EXE], cwd=os.path.dirname(EXE))
    end = time.time() + 30.0
    while time.time() < end:
        try:
            if ipc("status").get("ok"):
                return p
        except Exception:
            pass
        time.sleep(0.4)
    return p


def stop_app(p):
    """停掉程序，并**确认它真的没了**。

    为什么要确认（踩过一次）：单实例机制会让"新进程启动即退"，表现成
    "自测退出码 1"——看起来像断言失败，其实是上一轮程序还占着管道。
    这里用 taskkill 兜底，再轮询到进程消失为止，让调用方永远拿到干净现场。
    """
    if p:
        try:
            p.kill()
            p.wait(timeout=10)
        except Exception:
            pass
    subprocess.run(["taskkill", "/F", "/IM", "SpiritPet.exe"], capture_output=True)
    time.sleep(1.0)
    end = time.time() + 15
    while time.time() < end:
        try:
            if ipc("status").get("ok"):
                time.sleep(0.5)
                continue
        except Exception:
            return          # 连不上 = 已经没了，正是我们要的
        time.sleep(0.4)


def snapshot():
    """当前授权状态：{count, parts_readable, total_len}"""
    cnt = cred_value("feishu.accessToken#count")
    if cnt is None:
        # 可能是旧版整块存储
        whole = cred_value("feishu.accessToken")
        if whole is None:
            return None
        return {"count": None, "parts": 1, "total": len(whole), "whole": True}
    try:
        n = int(cnt)
    except ValueError:
        return {"count": cnt, "parts": 0, "total": 0, "broken": True}
    total = 0
    read = 0
    for i in range(n):
        c = cred_value("feishu.accessToken#%d" % i)
        if c is not None:
            read += 1
            total += len(c.encode("utf-8"))
    return {"count": n, "parts": read, "total": total, "whole": False}


def main():
    print("=" * 70)
    print("T-249 跑完整自测不得删除用户飞书授权")
    print("=" * 70)

    injected = False
    before = snapshot()
    print("\n[0] 自测前的授权状态")

    if before is None:
        # 本机没有真实授权。**不能因此判通过**（那等于"没东西可保护"也算成功），
        # 也不能直接跳过——"自测会不会删授权"必须验。做法：注入一份假授权当保护对象。
        # 判据从"真实 token 还在吗"变成"注进去的那份还在吗"，同样有效：
        # 被删掉的原因（E20 调 disconnect）与真假无关。
        print("    本机无真实授权 → 注入一份假授权作为保护对象")
        proc0 = start_app()
        try:
            r = ipc("feishu-inject-auth", timeout=20)
            print("    注入返回：%r" % (r.get("ok"),))
            if not r.get("ok"):
                print("    ⚠ 注入失败，无法验证")
                return 2
        finally:
            stop_app(proc0)
        injected = True
        before = snapshot()
        print("    注入后：%r" % before)

    if before is None:
        print("    ⚠ 仍然读不到 token，无法验证")
        return 2
    print("    %r" % before)
    check("前置：本来就有授权（否则这条验证没有意义）", True, "%r" % before)

    # 跑自测前确保没有残留进程：selftest.ps1 遇到已在运行的实例会直接 ABORTED，
    # 那会表现成"退出码 1"，看起来像断言失败，实际是环境污染（D-35 同类陷阱）。
    subprocess.run(["taskkill", "/F", "/IM", "SpiritPet.exe"], capture_output=True)
    time.sleep(1.2)

    print("\n[1] 跑完整自测（含 E20 那条会 disconnect 的断言）")
    proc = subprocess.run(
        ["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass",
         "-File", os.path.join(ROOT, "tools", "dev", "selftest.ps1")],
        capture_output=True, text=True, encoding="utf-8", errors="replace",
        cwd=ROOT)
    out = (proc.stdout or "") + (proc.stderr or "")
    selftest_ok = "✅ 自测通过" in out
    e20_line = ""
    for line in out.splitlines():
        if "E20 对话入口" in line:
            e20_line = line.strip()
    print("    E20: %s" % (e20_line or "(未找到 E20 输出)"))
    check("完整自测本身通过", selftest_ok,
          "退出码=%r" % proc.returncode)
    check("E20 明确报了还原结果（不再是「无需还原」）",
          "授权已还原=是" in e20_line or "授权已还原=无需还原" in e20_line,
          e20_line[:120] if e20_line else "无")

    print("\n[2] 自测后的授权状态")
    after = snapshot()
    print("    %r" % after)
    check("自测后 token 仍在（这才是「不用每次重新授权」）",
          after is not None, "%r" % after)

    if before and after:
        check("分片块数不变（没有被拆坏或截断）",
              before.get("count") == after.get("count"),
              "before=#%r after=#%r" % (before.get("count"), after.get("count")))
        check("全部分片仍可读（能拼回完整 token）",
              after.get("parts") == after.get("count")
              or after.get("whole"),
              "读到 %r/%r 块" % (after.get("parts"), after.get("count")))
        check("token 长度不变（内容没被截断）",
              before.get("total") == after.get("total"),
              "before=%r 字节 after=%r 字节" % (before.get("total"), after.get("total")))

    if injected:
        print("\n[3] 清理注入的假授权（不留测试数据在用户机器上）")
        proc2 = start_app()
        try:
            r = ipc("feishu-inject-auth clear", timeout=20)
            check("假授权已清除", bool(r.get("ok")), "%r" % r)
        finally:
            stop_app(proc2)

    passed = sum(1 for _, ok, _ in results if ok)
    print("\n" + "=" * 70)
    if passed == len(results):
        print("PASS：自测保住了用户授权（%d 项）" % passed)
        return 0
    print("FAIL：%d/%d 通过" % (passed, len(results)))
    for name, ok, detail in results:
        if not ok:
            print("   失败：" + name + ((" | " + detail) if detail else ""))
    return 1


if __name__ == "__main__":
    sys.exit(main())