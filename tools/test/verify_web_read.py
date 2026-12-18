# -*- coding: utf-8 -*-
"""验证网页直读真链路（D-101 / T-984；D-109 / T-992 全网开关；D-110 / T-993 异步）。

D-109：去白名单/每日限额，**保留全网开关（默认关）**——开关关仅已配令牌站点，
开关开任意公网；协议+私有IP防护恒在。
D-110：tool-run 真实 socket 路径改异步（工具在 worker 线程执行，GUI 不冻结），
本脚本经外部 IPC 驱动该异步路径，验证结果仍能正确写回。
验：① 开关开公网 https 真抓到正文；② 开关关未配 host 拒绝含「全网开关」引导；
③ 私有 IP 拒绝（防 SSRF，无论开关）；④ 非 http/https 协议拒绝；⑤ 无效 URL 拒绝。
测后恢复用户原开关状态（不污染）。

用法：python tools/test/verify_web_read.py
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


def tool(name, args):
    import json
    # D-110：tool-run 真实 socket 路径异步执行（worker 线程），网络抓取最长 15s，
    # IPC 超时给足 30s（默认 3s 会在工具完成前断开）。
    return ipc("tool-run %s|%s" % (name, json.dumps(args, ensure_ascii=False)), timeout=30.0)


def main():
    reject_unknown(sys.argv[1:], {})
    fails = []
    start()
    saved_open = None
    try:
        saved_open = ipc("web-state").get("web", {}).get("openNet", False)
        # ① 开关开 → 公网 https 真抓到正文（D-110 异步 tool-run 真链路）
        ipc("web-open-net 1")
        r = tool("fetch_url", {"url": "https://www.qq.com"})
        body = str(r.get("result", ""))
        check("开关开公网https真抓到正文（异步tool-run）",
              r.get("ok") and len(body) > 200, fails, body[:60].replace("\n", " "))
        check("证据头含来源与抓取时间",
              "来源" in body and "抓取时间" in body, fails)
        # ② 开关关 + 未配令牌公网 → 拒绝含「全网开关」引导（D-109）
        ipc("web-open-net 0")
        r = tool("fetch_url", {"url": "https://www.baidu.com"})
        check("开关关未配host拒绝+全网开关引导",
              not r.get("ok") and "全网开关" in str(r.get("error", "")), fails,
              str(r.get("error", ""))[:50])
        # ③ 私有 IP 拒绝（防 SSRF，请求前拦截，无论开关）
        ipc("web-open-net 1")
        r = tool("fetch_url", {"url": "http://127.0.0.1:1/x"})
        check("私有IP拒绝（防SSRF）",
              not r.get("ok") and "内网" in str(r.get("error", "")), fails,
              str(r.get("error", ""))[:40])
        # ④ 非 http/https 协议拒绝
        r = tool("fetch_url", {"url": "file:///c:/x"})
        check("非http/https协议拒绝", not r.get("ok"), fails)
        # ⑤ 无效 URL
        r = tool("fetch_url", {"url": "不是网址"})
        check("无效URL拒绝", not r.get("ok"), fails)
    finally:
        if saved_open is not None:
            ipc("web-open-net %d" % (1 if saved_open else 0))   # 恢复原开关
        subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)
    print()
    if fails:
        print(f"❌ {len(fails)} 项未过：{fails}")
        return 1
    print("✅ 网页直读真链路验证全过（D-109 全网开关 + D-110 异步）")
    return 0


if __name__ == "__main__":
    sys.exit(main())