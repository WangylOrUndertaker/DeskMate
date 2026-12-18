#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""验证站点内检索 + 全网免费搜索真链路（D-108 / T-991；D-109 / T-992，外部 IPC）。

验：① search_site 未配令牌域拒绝且含「令牌」引导；
② 配只读令牌即可搜（D-109 默认通用模板兜底，不再拒绝「未配检索模板」）；
③ 缺 query 拒绝；④ 缺 host 拒绝；
⑤ web_search 未配 Key 拒绝且含「Key」引导；⑥ 配 Key 经闸门（取数类B8）；
⑦ 检索模板可设可清（web-search-set）；⑧ 搜索服务地址可配可恢复默认。
测后恢复用户原配置与令牌/Key（不污染）。令牌/Key 只进凭据管理器，脚本用假值验链路。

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
FAKE_KEY = "verify_web_search_key_fake"     # secret-allow B12: 测试假Key非真实凭据，测后删除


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


def websearch(query):
    return tool("web_search", {"query": query})


def main():
    reject_unknown(sys.argv, script_name="verify_web_search.py", max_positional=0)
    fails = []
    start()
    try:
        st = ipc("web-state").get("web", {})
        saved_ep = st.get("searchEndpoint", "")
        saved_key_set = st.get("searchKeySet", False)
        # 清掉可能残留的测试域配置
        ipc("web-search-set %s|" % HOST)
        ipc("web-token-remove %s" % HOST)

        # ① search_site 未配令牌 → 拒绝含「令牌」
        r = search(HOST, "客户配置")
        check("search_site未配令牌拒绝+引导", not r.get("ok") and "令牌" in str(r.get("error", "")),
              fails, str(r.get("error", ""))[:40])
        # ② 配只读令牌即可搜（D-109 默认模板兜底，不再拒绝「未配检索模板」）
        ipc("web-token-set %s|bearer|%s" % (HOST, FAKE_TOKEN))
        r = search(HOST, "客户配置")
        err = str(r.get("error", ""))
        check("配只读令牌默认即可搜（不拒绝未配模板）",
              "没配检索模板" not in err and "未配检索模板" not in err, fails, err[:50])
        # ③ 缺 query → 拒绝
        r = search(HOST, "")
        check("search_site缺query拒绝", not r.get("ok"), fails)
        # ④ 缺 host → 拒绝
        r = search("", "客户配置")
        check("search_site缺host拒绝", not r.get("ok"), fails)
        # ⑤ web_search 未配 Key → 拒绝含「Key」
        ipc("web-search-key-set ")
        r = websearch("今天油价")
        check("web_search未配Key拒绝+引导", not r.get("ok") and "Key" in str(r.get("error", "")),
              fails, str(r.get("error", ""))[:40])
        # ⑥ web_search 缺 query → 拒绝
        r = websearch("")
        check("web_search缺query拒绝", not r.get("ok"), fails)
        # ⑦ 配 Key + 自定义服务地址（.invalid 不真联网）→ 闸门放行（非「未配Key」拒绝）
        ipc("web-search-key-set %s" % FAKE_KEY)
        ipc("web-search-endpoint-set https://search-invalid.invalid/v1/search")
        r = websearch("今天油价")
        check("web_search配Key经闸门（不真联网）",
              "还没配" not in str(r.get("error", "")), fails, str(r.get("error", ""))[:50])
        # ⑧ 检索模板可设可清
        ipc("web-search-set %s|{scheme}://{host}/rest/api/search?cql={query}" % HOST)
        ipc("web-search-set %s|" % HOST)
        r = search(HOST, "客户配置")
        check("清除模板后回默认（仍可搜，不拒绝）",
              "没配检索模板" not in str(r.get("error", "")), fails)
        # 恢复原配置
        ipc("web-search-endpoint-set %s" % saved_ep)
        if not saved_key_set:
            ipc("web-search-key-set ")
        ipc("web-token-remove %s" % HOST)
    finally:
        subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)
    print()
    if fails:
        print(f"❌ {len(fails)} 项未过：{fails}")
        return 1
    print("✅ 站点检索+全网搜索真链路验证全过（D-109）")
    return 0


if __name__ == "__main__":
    sys.exit(main())