# -*- coding: utf-8 -*-
"""验证 T-249 的授权快照/还原链路：快照 → 清空 → 还原必须逐字段一致。

为什么需要这个脚本
----------------
自测 E20 为了造出"未连接"状态会调 disconnectFeishu()，而它按语义会连 token
一起清掉（对用户主动点"断开"来说，这是正确行为）。修法是断言前快照、断言后
还原。但如果本机当前没有授权，E20 只会打印「无需还原」——**等于什么也没验**。
2026-12-13 就正好撞上：E20 已经把真实 token 删掉了，自测全绿却证明不了还原有效。

所以这条链路必须自己造假 token 来验，不依赖用户是否授权过。

判据
----
1. 导入假授权后能导出非空快照
2. 清空后导出必须为空（否则"还原"什么也没证明）
3. 还原后 accessToken / refreshToken / scope **逐字段**一致
   （不只比长度：长度相同、内容不同同样是失败）
4. 结束后不留下测试用的假 token

用法：python tools/test/verify_auth_snapshot.py
"""
import json
import os
import subprocess
import sys
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.dirname(__file__))
from e2e_test import ipc  # noqa: E402

EXE_CANDIDATES = ("build-ninja/bin/SpiritPet.exe", "build-debug/bin/SpiritPet.exe")

results = []


def check(name, ok, detail=""):
    results.append((name, ok, detail))
    print(("  ✅ " if ok else "  ❌ ") + name + (" | " + detail if detail else ""))


def find_exe():
    for rel in EXE_CANDIDATES:
        p = os.path.join(ROOT, rel)
        if os.path.exists(p):
            return p
    return None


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


def main():
    print("=" * 68)
    print("T-249 授权快照/还原：快照 → 清空 → 还原逐字段一致")
    print("=" * 68)

    exe = find_exe()
    if not exe:
        print("未找到 SpiritPet.exe，请先构建")
        return 2

    subprocess.run(["taskkill", "/F", "/IM", "SpiritPet.exe"], capture_output=True)
    time.sleep(1.2)

    proc = None
    try:
        proc = start(exe)
        print("\n[1] 真实 C++ 层跑一遍快照往返")
        r = ipc("feishu-auth-snapshot-selftest", timeout=30)
        print("    原始返回：", json.dumps(r, ensure_ascii=False)[:400])

        if "_raw" in r:
            print("    ⚠ 没拿到 JSON 回复，命令可能未注册")
            check("命令可用", False, r["_raw"][:200])
            return 1

        check("导入假授权成功", r.get("importFakeOk") is True,
              "importFakeOk=%r" % r.get("importFakeOk"))
        check("导出快照非空", (r.get("snapshotLen") or 0) > 0,
              "snapshotLen=%r" % r.get("snapshotLen"))
        check("清空后确实读不到（还原才有意义）", r.get("afterClearEmpty") is True,
              "afterClearEmpty=%r" % r.get("afterClearEmpty"))
        check("还原调用成功", r.get("restoreOk") is True,
              "restoreOk=%r" % r.get("restoreOk"))
        check("accessToken 逐字段一致（3000 字符，覆盖分片路径）",
              r.get("accessTokenRoundTrip") is True,
              "accessTokenRoundTrip=%r" % r.get("accessTokenRoundTrip"))
        check("refreshToken 一致", r.get("refreshTokenRoundTrip") is True,
              "refreshTokenRoundTrip=%r" % r.get("refreshTokenRoundTrip"))
        check("scope 一致", r.get("scopeRoundTrip") is True,
              "scopeRoundTrip=%r" % r.get("scopeRoundTrip"))
        check("现场已清理（不留假 token）", r.get("cleanupOk") is True,
              "cleanupOk=%r hadRealAuth=%r" % (r.get("cleanupOk"), r.get("hadRealAuth")))

        # 补一条：自测跑完后，凭据里不该残留测试串
        print("\n[2] 确认没有残留的测试 token")
        st = ipc("feishu-status")
        # state 0 = 未连接（本机无真实授权时的正常表现），不该因为测试变成别的
        check("测试未把飞书状态搞成已连接", st.get("state") in (0, 2),
              "state=%r stateText=%r" % (st.get("state"), st.get("stateText")))

        check("整体结论 ok", r.get("ok") is True, "ok=%r" % r.get("ok"))

    finally:
        if proc:
            try:
                proc.kill()
                proc.wait(timeout=10)
            except Exception:
                pass

    passed = sum(1 for _, ok, _ in results if ok)
    print("\n" + "=" * 68)
    if passed == len(results):
        print("PASS：授权快照/还原 %d 项全部符合预期" % passed)
        return 0
    print("FAIL：%d/%d 通过" % (passed, len(results)))
    for name, ok, detail in results:
        if not ok:
            print("   失败：" + name + ((" | " + detail) if detail else ""))
    return 1


if __name__ == "__main__":
    sys.exit(main())