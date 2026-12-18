#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""验证站点内检索真链路（D-108 / T-991，外部 IPC）。

验：① 未配令牌域 search_site 拒绝且含「令牌」引导；
② 配令牌无检索模板拒绝且含「检索模板」引导；
③ 缺 query 拒绝；
④ 配模板+白名单外+全网关 → 闸门拒绝含「白名单」（请求前拦截，不真联网）；
⑤ 配模板+白名单内 → 闸门放行（不真联网，error 不含「白名单」即放行）；
⑥ 检索模板可设可清（web-search-set / web-state 无关，直接 tool-run 验配置面）。
测后恢复用户原配置与令牌（不污染）。令牌只进凭据管理器，脚本用假值验链路。

用法：python tools/test/verify_web_search.py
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
from e2e_test import ipc, wait_status  # noqa: E402
from _cliargs import reject_unknown  # noqa: E402

EXE = os.path.join(ROOT, "build-ninja", "bin", "DeskMate.exe")
HOST = "verify-search.example.com"
FAKE_TOKEN = "verify_search_fake_not_real"  # secret-allow B12: 测试假令牌非真实凭据，测后删除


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
    return ipc("tool-run %s|%s" % (name, json.dumps(args, ensure_ascii=False)))


def search(host, query):
    return tool("search_site", {"host": host, "query": query})


def main():
    reject_unknown(sys.argv, script_name="verify_web_search.py", max_positional=0)
    fails = []
    start()
    try:
        st = ipc("web-state").get("web", {})
        saved_wl = st.get("allowlist", [])
        saved_open = st.get("openNet", False)
        saved_limit = st.get("dailyLimit", 20)
        # 清掉可能残留的测试域配置
        ipc("web-search-set %s|" % HOST)
        ipc("web-token-remove %s" % HOST)

        # ① 未配令牌 → 拒绝含「令牌」
        r = search(HOST, "客户配置")
        check("未配令牌拒绝+引导", not r.get("ok") and "令牌" in str(r.get("error", "")),
              fails, str(r.get("error", ""))[:40])
        # ② 配令牌无检索模板 → 拒绝含「检索模板」
        ipc("web-token-set %s|bearer|%s" % (HOST, FAKE_TOKEN))
        r = search(HOST, "客户配置")
        check("配令牌无检索模板拒绝+引导",
              not r.get("ok") and "检索模板" in str(r.get("error", "")),
              fails, str(r.get("error", ""))[:40])
        # ③ 缺 query → 拒绝
        r = search(HOST, "")
        check("缺query拒绝", not r.get("ok"), fails)
        # ④ 配模板 + 白名单外 + 全网关 → 闸门拒绝含「白名单」
        ipc("web-search-set %s|{scheme}://{host}/rest/api/search?cql={query}" % HOST)
        ipc("web-config other.example.com|0|20")
        r = search(HOST, "客户配置")
        check("白名单外+全网关闸门拒绝",
              not r.get("ok") and "白名单" in str(r.get("error", "")),
              fails, str(r.get("error", ""))[:40])
        # ⑤ 白名单内 → 闸门放行（不真联网；error 不含「白名单」即闸门通过）
        ipc("web-config %s|0|20" % HOST)
        r = search(HOST, "客户配置")
        gate_passed = r.get("ok") or "白名单" not in str(r.get("error", ""))
        check("白名单内闸门放行（请求前不拦）", gate_passed, fails,
              str(r.get("error", ""))[:50])
        # ⑥ 检索模板清除后回到「未配检索模板」
        ipc("web-search-set %s|" % HOST)
        r = search(HOST, "客户配置")
        check("清除模板后回到未配引导",
              not r.get("ok") and "检索模板" in str(r.get("error", "")), fails)
        # 恢复原配置
        ipc("web-config %s|%d|%d" % (",".join(saved_wl), 1 if saved_open else 0, saved_limit))
        ipc("web-token-remove %s" % HOST)
    finally:
        subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)
    print()
    if fails:
        print(f"❌ {len(fails)} 项未过：{fails}")
        return 1
    print("✅ 站点内检索真链路验证全过")
    return 0


if __name__ == "__main__":
    sys.exit(main())
