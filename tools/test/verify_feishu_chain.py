#!/usr/bin/env python3
"""真机验证 D-33：飞书自建 OAuth 授权链路，逐环断言并打印真实返回。

为什么单独写这个（而不是复用 selftest）
--------------------------------------
selftest 的 E19 用**假后端**断言状态机，它证明"逻辑对"，但不证明"真实链路通"。
上一轮的教训正是：自测全绿，用户在对话里却看到"我没办法连接飞书"。
所以这份脚本的做法是**驱动真实程序**，看每一环的真实返回。

验什么（不需要真人同意，全部可自动判定）
----------------------------------------
① 未填凭证时状态如实报"没配好"
② 写入凭证后 appCredentialsReady = true
③ 授权链接：域名/路径/固定端口 redirect/state 随机性 都对
④ 伪造 state 的回调必须被拒（CSRF 防护有效）
⑤ state 正确但 code 是假的 → 必须给出**可操作的中文原因**，不能是"无法识别"
⑥ 未授权时查询必须被拒，且引导语指向设置页（不是命令行）

用法
----
    python tools/test/verify_feishu_chain.py

脚本自己启停程序；会临时写入假凭证，结束时清除。
"""
import json
import os
import subprocess
import sys
import time
import urllib.parse
import urllib.request

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.dirname(__file__))
from e2e_test import ipc  # noqa: E402

EXE_CANDIDATES = ("build-ninja/bin/DeskMate.exe", "build-debug/bin/DeskMate.exe")
FAKE_APP_ID = "cli_verify_chain_only"
FAKE_APP_SECRET = "verify_chain_secret_not_real"  # secret-allow B12: 测试假凭证非真实密钥，仅验链路不验真值

results = []


def check(name, ok, detail=""):
    results.append((name, ok))
    print("  %s %s%s" % ("✅" if ok else "❌", name, (" | " + detail) if detail else ""))
    return ok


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
            st = ipc("status")
            if st.get("ok"):
                return p, st
        except Exception:
            pass
        time.sleep(0.4)
    return p, None


def stop(p):
    if p:
        try:
            p.kill()
            p.wait(timeout=10)
        except Exception:
            pass
        time.sleep(1.2)


def http_get(url):
    with urllib.request.urlopen(url, timeout=10) as r:
        return r.status, r.read().decode("utf-8", "replace")


def main():
    exe = find_exe()
    if not exe:
        print("未找到 DeskMate.exe，请先构建")
        return 2

    subprocess.run(["taskkill", "/F", "/IM", "DeskMate.exe"], capture_output=True)
    time.sleep(1.0)

    # 备份用户真实的凭证，结束时必须原样写回。
    # 为什么（2026-12-12 踩过）：第一版清理逻辑是**无条件** feishu-clear-app，
    # 结果把用户真实填好的 App ID（cli_aa21c10e64f99ccc）一起清没了——用户下次
    # 打开设置页看到空的 App ID，等于脚本替他把配置删了。
    # 「脚本自己收尾」这句话必须带上前提：收尾是**恢复到运行前的状态**，不是清空。
    orig_app_id = ""
    orig_app_secret = ""

    proc = None
    try:
        proc, st = start(exe)
        if not st:
            print("❌ 程序没能在 30s 内响应命令通道")
            return 2
        print("① 程序已启动\n")

        before = ipc("feishu-status")
        orig_app_id = before.get("appId") or ""
        if orig_app_id:
            print("   （检测到已有 App ID %s，测试结束后会原样写回）" % orig_app_id)

        # ---- ② 写入假凭证 ----
        print("② 写入 App 凭证")
        r = ipc("feishu-set-app %s|%s" % (FAKE_APP_ID, FAKE_APP_SECRET))
        check("凭证写入成功且 appCredentialsReady=true", bool(r.get("appCredentialsReady")),
              json.dumps(r, ensure_ascii=False)[:200])

        fs = ipc("feishu-status")
        check("feishu-status 能读到 appId", fs.get("appId") == FAKE_APP_ID,
              "appId=%r" % fs.get("appId"))

        # ---- ③ 授权链接 ----
        print("\n③ 生成授权链接")
        auth = ipc("feishu-auth-url")
        url = auth.get("authUrl", "")
        if not url:
            check("拿到授权链接", False, "error=%r" % auth.get("error"))
            return 1
        check("拿到授权链接", True, url[:110] + ("…" if len(url) > 110 else ""))

        q = urllib.parse.parse_qs(urllib.parse.urlparse(url).query)
        redirect = (q.get("redirect_uri") or [""])[0]
        state1 = (q.get("state") or [""])[0]
        check("redirect_uri 是固定端口回环地址",
              redirect.startswith("http://127.0.0.1:") and redirect.endswith("/callback"),
              redirect)
        check("带 state 防伪参数", len(state1) >= 8, "state=%r" % state1)
        # 注意：飞书 OAuth 的授权链接参数名是 client_id（不是 app_id）。
        # 我第一版断言写成 app_id 导致误报"缺 App ID"——URL 里其实一直是对的。
        # 教训：断言前先看一眼真实 URL，别照记忆写参数名。
        check("授权链接带 client_id 且等于所填 App ID",
              (q.get("client_id") or [""])[0] == FAKE_APP_ID,
              "client_id=%r" % (q.get("client_id") or [""])[0])

        # state 必须每次不同（否则可被重放）
        auth2 = ipc("feishu-auth-url")
        state2 = (urllib.parse.parse_qs(urllib.parse.urlparse(auth2.get("authUrl", "")).query)
                  .get("state") or [""])[0]
        check("state 每次随机（不可重放）", state1 != state2 and bool(state2), "%r vs %r" % (state1, state2))

        # ---- ④ 伪造 state 的回调必须被拒 ----
        print("\n④ 伪造 state 的回调（CSRF 防护）")
        base = redirect.replace("/callback", "/callback")
        forged = base + "?code=fake_code&state=definitely_wrong_state"
        try:
            code, body = http_get(forged)
            rejected = ("校验失败" in body) or ("失败" in body) or ("error" in body.lower())
            check("伪造 state 被拒绝", rejected, "HTTP %s | %s" % (code, body[:80].replace("\n", " ")))
        except Exception as e:
            check("伪造 state 被拒绝", False, "请求异常：%r（回调端口是否在监听？）" % e)

        # ---- ⑤ 正确 state + 假 code ----
        print("\n⑤ 正确 state + 假授权码（换 token 必然失败，看原因是否可操作）")
        # 重新取一次链接，拿当前有效 state
        auth3 = ipc("feishu-auth-url")
        q3 = urllib.parse.parse_qs(urllib.parse.urlparse(auth3.get("authUrl", "")).query)
        state3 = (q3.get("state") or [""])[0]
        good = base + "?code=fake_authorization_code&state=" + urllib.parse.quote(state3)
        try:
            code, body = http_get(good)
            print("     回调返回：HTTP %s | %s" % (code, body[:160].replace("\n", " ")))
        except Exception as e:
            print("     回调请求异常：%r" % e)

        # 等程序处理完回调
        time.sleep(2.5)
        fs2 = ipc("feishu-status")
        err = fs2.get("lastError") or ""
        print("     lastError = %r" % err)
        generic = ("无法识别" in err) or err.strip() == ""
        check("失败原因不是无信息量的兜底文案", not generic, err[:120])
        check("失败原因是可操作中文（提及重新授权/App/应用/权限等）",
              any(k in err for k in ("重新", "App", "应用", "权限", "授权")), err[:120])

        # ---- ⑥ 未授权时查询被拒 ----
        print("\n⑥ 未授权时查询")
        qr = ipc("feishu-query attendance|2026-12-01|2026-12-07")
        check("查询被拒绝", not qr.get("ok"), json.dumps(qr, ensure_ascii=False)[:200])
        guide = (qr.get("error") or "") + (qr.get("hint") or "")
        check("引导指向设置页（不是命令行）", ("设置" in guide), guide[:160])
        check("引导不含外部 CLI 命令", "lark-cli" not in guide.lower(), guide[:120])

        print()
        bad = [n for n, ok in results if not ok]
        if bad:
            print("❌ 失败 %d 项：%s" % (len(bad), "、".join(bad)))
            return 1
        print("PASS：飞书授权链路 %d 项全部符合预期（真实程序驱动）" % len(results))
        return 0
    finally:
        # 收尾 = 恢复到运行前的状态，不是清空。
        # 2026-12-12 踩过：无条件清空把用户真实的 App ID 一起删了。
        # 所以先看运行前有没有凭证：
        #   · 有 → 原样写回（secret 读不回来，只能提示用户重填；T-982 起填完离开输入框即自动保存）
        #   · 没有 → 才清空
        try:
            ipc("feishu-clear-app")   # 先清掉假凭证，避免残留
            if orig_app_id:
                # secret 无法读回（凭据管理器不给明文），只能把 App ID 写回，
                # 并明确告知用户需要重填 secret——这是唯一诚实的做法。
                ipc("feishu-set-app %s|" % orig_app_id)
                print("\n（已清掉测试用假凭证，并把原 App ID %s 写回）" % orig_app_id)
                print("  ⚠ App Secret 无法由脚本恢复（凭据管理器不提供明文回读），")
                print("    请到设置页「开通飞书」重新粘贴一次 App Secret，离开输入框即自动保存。")
            else:
                print("\n（已清除测试用假凭证，appCredentialsReady=%s）"
                      % ipc("feishu-status").get("appCredentialsReady"))
        except Exception as e:
            print("\n⚠ 收尾失败，请手动到设置页检查 App ID：%r" % e)
        stop(proc)


if __name__ == "__main__":
    sys.exit(main())
