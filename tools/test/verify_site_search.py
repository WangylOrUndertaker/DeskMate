#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""验证站点读搜能力增强真链路（T-997 / D-114，外部 IPC，站点无关假域）。

验：① 带协议尾斜杠的站点键配令牌（web-token-set http://HOST/ …）后，
     web-state 的令牌元数据键被归一为纯域名，且 siteScheme=http；
② search_site 用纯 host 能找到令牌（不再报「没配访问令牌」），用带协议网址也能；
③ 配检索模板（web-search-set）后，模板中的 http 协议被尊重——给 .invalid 假域
     不真联网，只判未出现「没配访问令牌」与 https 强制；
④ web-api-set 写 API 模板可按纯 host 回读（web-state apiTemplateSet）；
⑤ web-token-remove 用带协议网址也能清掉（元数据同步清 access/scheme）；
⑥ 未配域仍如实报「令牌」引导。
测后恢复用户原配置（清测试域模板与令牌）。令牌只进凭据管理器，脚本用假值验链路。

用法：python tools/test/verify_site_search.py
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
HOST = "verify-site.example.com"
HOST_URL = "http://Verify-Site.example.com/"
FAKE_TOKEN = "verify_site_fake_token_not_real"  # secret-allow B12: 测试假令牌非真实凭据，测后删除
API_TPL = "{scheme}://{host}/rest/api/content/{param:pageId}?expand=body.storage"
SEARCH_TPL = "{scheme}://{host}/rest/api/search?cql={query}"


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


def token_hosts():
    return ipc("web-state").get("web", {}).get("tokenHosts", {})


def main():
    reject_unknown(sys.argv, script_name="verify_site_search.py", max_positional=0)
    fails = []
    start()
    try:
        # 清掉可能残留的测试域配置
        ipc("web-search-set %s|" % HOST)
        ipc("web-api-set %s|" % HOST)
        ipc("web-token-remove %s" % HOST)

        # ① 带协议尾斜杠的站点键配令牌 → 元数据键归一为纯域名 + 站点协议 http
        r = ipc("web-token-set %s|bearer|%s" % (HOST_URL, FAKE_TOKEN))
        th = token_hosts()
        one = th.get(HOST, {})
        check("带协议网址配令牌：元数据键归一为纯域名", one.get("scheme") == "bearer", fails,
              f"keys={list(th.keys())[:4]}")
        check("带协议网址配令牌：记下站点协议 http", one.get("siteScheme") == "http", fails,
              str(one.get("siteScheme")))
        check("带协议网址配令牌：用途默认 read", one.get("access") == "read", fails)

        # ② search_site 用纯 host 能找到令牌（.invalid 抓取失败属预期，只判非「没配令牌」）
        r = search(HOST, "部署")
        err = str(r.get("error", ""))
        check("纯 host 搜索能找到令牌（不再报没配令牌）",
              "没配访问令牌" not in err and "未配" not in err, fails, err[:50])
        r = search(HOST_URL, "部署")
        err = str(r.get("error", ""))
        check("带协议网址作 host 搜索也能找到令牌",
              "没配访问令牌" not in err, fails, err[:50])

        # ③ 检索模板：http 站点用 {scheme} 开头的模板 → 协议取站点协议 http（非 https 强制）
        ipc("web-search-set %s|%s" % (HOST, SEARCH_TPL))
        check("检索模板可设（元数据回读）", token_hosts().get(HOST, {}).get("searchTemplateSet") is True, fails)
        r = search(HOST, "部署 文档")
        err = str(r.get("error", ""))
        check("自定义检索模板 + http 站点：不报未配令牌/未配模板",
              "没配访问令牌" not in err and "未配检索模板" not in err, fails, err[:50])

        # ④ API 模板可写可按纯 host 回读
        ipc("web-api-set %s|%s" % (HOST, API_TPL))
        one = token_hosts().get(HOST, {})
        check("API 模板可设（{param:pageId} 原样保存）", one.get("apiTemplateSet") is True, fails)
        # .invalid 域名 API 请求失败，但不报「未识别的占位符」
        r = tool("fetch_url", {"url": "http://%s/pages/viewpage.action?pageId=123" % HOST})
        err = str(r.get("error", ""))
        check("fetch_url 走 API 模板不报未识别占位符", "未识别的占位符" not in err, fails, err[:50])

        # ⑤ 清除：web-token-remove 用带协议网址也能清掉（元数据同步清）
        ipc("web-search-set %s|" % HOST)
        ipc("web-api-set %s|" % HOST)
        ipc("web-token-remove %s" % HOST_URL)
        check("删令牌（带协议网址）：元数据键移除", HOST not in token_hosts(), fails,
              str(list(token_hosts().keys())[:4]))

        # ⑥ 未配域仍如实报令牌引导
        r = search(HOST, "部署")
        check("未配域搜索如实报令牌引导",
              not r.get("ok") and "令牌" in str(r.get("error", "")), fails, str(r.get("error", ""))[:40])
        # 清理确认
        ipc("web-search-set %s|" % HOST)
        ipc("web-api-set %s|" % HOST)
        ipc("web-token-remove %s" % HOST)
    finally:
        subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)
    print()
    if fails:
        print(f"❌ {len(fails)} 项未过：{fails}")
        return 1
    print("✅ 站点读搜能力增强真链路验证全过（D-114）")
    return 0


if __name__ == "__main__":
    sys.exit(main())
