"""真机验证 T-249：启动后自动连接（AI 接口 + 飞书），不需要用户主动触发。

用户原话（2026-12-13）
----------------------
"ai配置和飞书配置，如果上一次打开配置了的话，需要登陆后直接连接，
不需要我主动给你说，飞书连接也别每次都授权"

拆成两条可判定的事实：
① **配过就自动连**：启动后不需要任何命令，AI 与飞书都应自己恢复到"已连接"。
② **不用重复授权**：飞书 token 必须真的落在凭据管理器里（重启后仍在），
   而不是只活在进程内存——这是"每次都要重新授权"的根因。

为什么必须是真机验证（D-35）
---------------------------
① 是"启动时发生了什么"，只能在真实启动过程中观察；
② 是"凭据管理器里有没有东西"，替身没有 2560 字节上限，永远测不出来。

验什么
------
1. 启动前记录 conn-state 的 lastModelOkAt
2. 启动程序（不发任何命令）
3. 等自检完成 → lastModelOkAt 必须被刷新（证明 AI 启动时真的连了）
4. feishu-status 必须 state=2 已连接（证明飞书启动时真的恢复了）
5. 凭据管理器里必须有 feishu.accessToken#count 与分片（证明 token 真落盘）
6. 杀掉重启 → 以上 4、5 仍然成立（证明"不用重复授权"）
7. feishu-check 与 conn-check-state 均给出可读结论

用法
----
    python tools/test/verify_autoconnect.py

脚本自己启停程序。**不需要人工授权**——它验的是"已有授权能否自动恢复"，
前置条件是本机已经授权过一次（没有授权时会明确报出来，不是假装通过）。
"""
import ctypes
import ctypes.wintypes as wt
import json
import os
import subprocess
import sys
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.dirname(__file__))
from e2e_test import ipc  # noqa: E402

EXE_CANDIDATES = ("build-ninja/bin/SpiritPet.exe", "build-debug/bin/SpiritPet.exe")
CONN_STATE = os.path.join(os.path.expanduser("~"), ".workbuddy", "pet-conn-state.json")

CRED_TYPE_GENERIC = 1


class CREDENTIAL(ctypes.Structure):
    _fields_ = [
        ("Flags", wt.DWORD), ("Type", wt.DWORD),
        ("TargetName", wt.LPWSTR), ("Comment", wt.LPWSTR),
        ("LastWritten", wt.FILETIME), ("CredentialBlobSize", wt.DWORD),
        ("CredentialBlob", ctypes.POINTER(ctypes.c_byte)), ("Persist", wt.DWORD),
        ("AttributeCount", wt.DWORD), ("Attributes", ctypes.c_void_p),
        ("TargetAlias", wt.LPWSTR), ("UserName", wt.LPWSTR),
    ]


advapi = ctypes.WinDLL("advapi32", use_last_error=True)
advapi.CredReadW.argtypes = [wt.LPCWSTR, wt.DWORD, wt.DWORD, ctypes.POINTER(ctypes.POINTER(CREDENTIAL))]
advapi.CredReadW.restype = wt.BOOL
advapi.CredFree.argtypes = [ctypes.c_void_p]

results = []


def check(name, ok, detail=""):
    results.append((name, ok))
    print("  %s %s%s" % ("✅" if ok else "❌", name, (" | " + detail) if detail else ""))
    return ok


def cred_size(name):
    """返回凭据条目的 blob 字节数；不存在返回 None。"""
    p = ctypes.POINTER(CREDENTIAL)()
    if not advapi.CredReadW("SpiritPet/" + name, CRED_TYPE_GENERIC, 0, ctypes.byref(p)):
        return None
    try:
        return p.contents.CredentialBlobSize
    finally:
        advapi.CredFree(p)


def cred_value(name):
    """返回凭据条目的内容字符串；不存在返回 None。

    别用 cred_size 当内容读——#count 里存的是 "6" 这样的块数文本，
    它的 blobSize 恒为 1。我曾把 blobSize 当成块数，于是断言报
    「1 块」，与真实 6 块矛盾。**长度和内容是两个字段**，类似
    「删了多少行」和「丢了哪些事实」是两件事。
    """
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


def find_exe():
    for rel in EXE_CANDIDATES:
        p = os.path.join(ROOT, rel)
        if os.path.exists(p):
            return p
    return None


def read_last_ok_at():
    try:
        with open(CONN_STATE, encoding="utf-8") as f:
            return json.load(f).get("lastModelOkAt") or ""
    except Exception:
        return ""


def start(exe):
    p = subprocess.Popen([exe], cwd=os.path.dirname(exe))
    end = time.time() + 30.0
    while time.time() < end:
        try:
            if ipc("status").get("ok"):
                return p
        except Exception:
            pass
        time.sleep(0.4)
    return p


def stop(p):
    if not p:
        return
    try:
        p.kill()
        p.wait(timeout=10)
    except Exception:
        pass
    time.sleep(1.5)


def main():
    exe = find_exe()
    if not exe:
        print("未找到 SpiritPet.exe，请先构建")
        return 2

    subprocess.run(["taskkill", "/F", "/IM", "SpiritPet.exe"], capture_output=True)
    time.sleep(1.2)

    # ---- 前置：本机是否已经授权过飞书 ----
    # 没授权过的话，"自动恢复"这件事无从验证——必须如实报出来，不能假装 PASS。
    has_token = cred_size("feishu.accessToken#count") is not None
    print("前置检查：凭据管理器里是否有飞书 token =", has_token)
    if not has_token:
        print("\n⚠ 本机还没有飞书授权（或 token 是旧版整块存储）。")
        print("  请先在程序里点一次「连接飞书」完成授权，再跑本脚本。")
        print("  这条不是失败——是「没东西可恢复」，脚本拒绝在无授权时假装通过。")
        return 3

    before_ok_at = read_last_ok_at()
    print("启动前 lastModelOkAt =", before_ok_at or "(无)")
    print()

    proc = None
    try:
        # ---- 第 1 次启动：不发任何命令，纯观察它自己做了什么 ----
        print("① 启动程序（不发任何命令，看它是否自己连上）")
        proc = start(exe)
        # AI 自检是异步的，给它足够时间跑完一轮最小请求
        time.sleep(14)

        after_ok_at = read_last_ok_at()
        check("AI 启动时自动自检（lastModelOkAt 被刷新）",
              bool(after_ok_at) and after_ok_at != before_ok_at,
              "%s → %s" % (before_ok_at or "(无)", after_ok_at or "(无)"))

        st = ipc("feishu-status")
        check("飞书启动时自动恢复连接",
              st.get("state") == 2,
              "state=%s %s 用户=%s 错误=%s" % (
                  st.get("state"), st.get("stateText"),
                  st.get("authorizedUser") or "-", st.get("lastError") or "-"))

        print("\n② 凭据真的落盘了（这是「不用每次授权」的前提）")
        cnt_txt = cred_value("feishu.accessToken#count")
        check("凭据里有 accessToken 分片块数", cnt_txt is not None,
              "#count 内容=%r" % cnt_txt)
        part0 = cred_size("feishu.accessToken#0")
        check("分片内容存在且不超过 2560 字节", part0 is not None and part0 <= 2560,
              "#0 blobSize=%s" % part0)
        if cnt_txt:
            # 读回全部分片验证能拼起来（不打印内容，只看长度）
            try:
                n_parts = int(cnt_txt)
            except ValueError:
                n_parts = 0
            p = ctypes.POINTER(CREDENTIAL)()
            total = 0
            ok_parts = n_parts > 0
            for i in range(n_parts):
                if advapi.CredReadW("SpiritPet/feishu.accessToken#%d" % i, CRED_TYPE_GENERIC,
                                    0, ctypes.byref(p)):
                    total += p.contents.CredentialBlobSize
                    advapi.CredFree(p)
                else:
                    ok_parts = False
            check("全部分片可读且能拼回完整 token",
                  ok_parts and total > 2560,
                  "%d 块 / 合计 %d 字节（超过单条 2560 上限即证明分片生效）" % (n_parts, total))

        print("\n③ 自检接口给出可读结论")
        fc = ipc("feishu-check")
        check("feishu-check 结论可读且指向已连接",
              "连接正常" in (fc.get("result") or ""), fc.get("result") or "-")
        cc = ipc("conn-check-state")
        check("conn-check-state 有上次成功时间",
              bool(cc.get("lastOkAt")) and not cc.get("checking"),
              "lastOkAt=%s text=%s" % (cc.get("lastOkAt"), cc.get("text")))

        # ---- 第 2 次启动：证明"重启不用重新授权" ----
        print("\n④ 杀掉重启，验证不需要重新授权")
        stop(proc)
        proc = None
        proc = start(exe)
        time.sleep(10)
        st2 = ipc("feishu-status")
        check("重启后仍是已连接（不需要重新授权）",
              st2.get("state") == 2,
              "state=%s %s 用户=%s" % (
                  st2.get("state"), st2.get("stateText"), st2.get("authorizedUser") or "-"))
        check("重启后用户名仍然记得", bool(st2.get("authorizedUser")),
              st2.get("authorizedUser") or "-")

        print("\n⑤ 重启后真查一次考勤（回归 99992402）")
        q = ipc("feishu-query attendance|2026-12-01|2026-12-13")
        qerr = q.get("error") or ""
        check("考勤查询成功（不再报 99992402）",
              bool(q.get("ok")) and "99992402" not in qerr,
              "ok=%s err=%s" % (q.get("ok"), qerr[:80] if qerr else "-"))
        if q.get("ok"):
            data = q.get("data") or ""
            try:
                o = json.loads(data) if isinstance(data, str) else data
                n = len(o.get("user_task_results") or [])
                check("返回了真实打卡记录", n > 0, "%d 条" % n)
            except Exception:
                check("返回数据可解析", False, str(data)[:100])

        print()
        bad = [n for n, ok in results if not ok]
        if bad:
            print("❌ 失败 %d 项：%s" % (len(bad), "、".join(bad)))
            return 1
        print("PASS：启动自动连接 %d 项全部符合预期（AI + 飞书，含重启复验）" % len(results))
        return 0
    finally:
        stop(proc)


if __name__ == "__main__":
    sys.exit(main())