# -*- coding: utf-8 -*-
"""验证网页直读真链路（D-101 / T-984；D-109 / T-992 放开，外部 IPC）。

D-109：网页随时可访问（去白名单/全网开关/每日限额），仅协议+私有IP防护。
验：① 公网 https 真抓到正文（无需任何开关/白名单）；② 私有 IP 拒绝（防 SSRF）；
③ 非 http/https 协议拒绝；④ 无效 URL 拒绝。测后不污染用户配置。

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
    return ipc("tool-run %s|%s" % (name, json.dumps(args, ensure_ascii=False)))


def main():
    reject_unknown(sys.argv[1:], {})
    fails = []
    start()
    try:
        # ① 公网 https 随时可访问（D-109 无白名单/开关/限额）→ 真抓到正文
        r = tool("fetch_url", {"url": "https://www.qq.com"})
        body = str(r.get("result", ""))
        check("公网 https 随时可访问，真抓到正文",
              r.get("ok") and len(body) > 200, fails, body[:60].replace("\n", " "))
        check("证据头含来源与抓取时间",
              "来源" in body and "抓取时间" in body, fails)
        # ② 另一个公网域名也放行（不再需要白名单/全网开关）
        r = tool("fetch_url", {"url": "https://www.baidu.com"})
        # 百度首页是 SPA 空壳，闸门放行但正文判空壳——两者都算"闸门通过"
        gate_passed = r.get("ok") or "浏览器渲染" in str(r.get("error", ""))
        check("另一公网域名闸门放行（无白名单限制）", gate_passed, fails,
              str(r.get("error", ""))[:50])
        # ③ 私有 IP 拒绝（防 SSRF，请求前拦截）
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
        subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)
    print()
    if fails:
        print(f"❌ {len(fails)} 项未过：{fails}")
        return 1
    print("✅ 网页直读真链路验证全过（D-109 放开）")
    return 0


if __name__ == "__main__":
    sys.exit(main())