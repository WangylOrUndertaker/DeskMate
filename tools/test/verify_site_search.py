#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""验证站点读搜能力增强真链路（T-997 / D-114，外部 IPC，站点无关假域）。

验：① 带协议尾斜杠的站点键配令牌（web-token-set http://HOST/ …）后，
     web-state 的令牌元数据键被归一为纯域名，且 siteScheme=http；
② search_site 用纯 host 能找到令牌（不再报「没配访问令牌」），用带协议网址也能；
③ 规则目录的站点模板规则文档（D-115 / T-998：临时规则目录 + 文档）里配检索模板后，
     web-state tokenHosts.searchTemplateSet=true、siteTemplateDoc 诊断显示文档已读；
     http 站点按文档模板的 http 协议走——给 .invalid 假域不真联网，只判未出现
     「没配访问令牌」与 https 强制；
④ 规则文档写 API 模板后 apiTemplateSet=true，fetch_url 不报「未识别的占位符」；
⑤ 删掉规则文档 → 模板回空（只配令牌读不了，符合预期）；web-token-remove 用带协议
     网址也能清掉（元数据同步清 access/scheme）；
⑥ 未配域仍如实报「令牌」引导。
测后恢复用户原配置（恢复原规则目录、删临时规则文档与测试域令牌）。令牌只进凭据管理器，脚本用假值验链路。

用法：python tools/test/verify_site_search.py
退出码：0 全过；1 有 FAIL。
"""
import json
import os
import shutil
import subprocess
import sys
import tempfile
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
DOC_NAME = "站点模板规则.md"


def write_rule_doc(rule_dir, api_tpl=None, search_tpl=None):
    """写规则文档（注释头 + JSON 块，格式见 core/SiteTemplateDoc.h）。"""
    site = {}
    if api_tpl:
        site["apiTemplate"] = api_tpl
    if search_tpl:
        site["searchTemplate"] = search_tpl
    site["scheme"] = "http"
    body = ("<!--\n" + DOC_NAME + "：站点模板规则（读取 API 模板 / 检索模板 / 站点协议）\n-->\n"
            "```json\n"
            + json.dumps({"sites": {HOST: site}}, ensure_ascii=False, indent=2) + "\n```\n")
    with open(os.path.join(rule_dir, DOC_NAME), "w", encoding="utf-8") as f:
        f.write(body)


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


def web_state():
    return ipc("web-state").get("web", {})


def token_hosts():
    return web_state().get("tokenHosts", {})


def main():
    reject_unknown(sys.argv, script_name="verify_site_search.py", max_positional=0)
    fails = []
    start()
    tmp_rules = tempfile.mkdtemp(prefix="dm_verify_rules_")
    saved_rule_dir = None
    try:
        paths = ipc("path-state").get("paths", {})
        saved_rule_dir = paths.get("ruleDir", "")
        # 清掉可能残留的测试域令牌；规则目录切到临时目录（不碰用户真实规则文档）
        ipc("web-token-remove %s" % HOST)
        ipc("path-config %s|%s" % (paths.get("saveDir", ""), tmp_rules))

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

        # ③ 规则文档：配检索模板 + API 模板 → 元数据回读 true；http 协议按文档 scheme 走
        write_rule_doc(tmp_rules, api_tpl=API_TPL, search_tpl=SEARCH_TPL)
        one = token_hosts().get(HOST, {})
        check("规则文档检索模板已读（searchTemplateSet）", one.get("searchTemplateSet") is True, fails)
        check("规则文档 API 模板已读（apiTemplateSet）", one.get("apiTemplateSet") is True, fails)
        doc = web_state().get("siteTemplateDoc", {})
        check("web-state 报规则文档诊断态（sites>=1、无 error）",
              int(doc.get("sites", 0)) >= 1 and not doc.get("error"), fails, str(doc))
        r = search(HOST, "部署 文档")
        err = str(r.get("error", ""))
        check("规则文档检索模板 + http 站点：不报未配令牌/未配模板",
              "没配访问令牌" not in err and "未配检索模板" not in err, fails, err[:50])

        # ④ fetch_url 走规则文档 API 模板（.invalid 不真联网）：不报「未识别的占位符」
        r = tool("fetch_url", {"url": "http://%s/pages/viewpage.action?pageId=123" % HOST})
        err = str(r.get("error", ""))
        check("fetch_url 走规则文档 API 模板不报未识别占位符", "未识别的占位符" not in err, fails, err[:50])

        # ⑤ 删掉规则文档 → 模板回空（只配令牌读不了，符合预期）；删令牌清元数据
        os.remove(os.path.join(tmp_rules, DOC_NAME))
        one = token_hosts().get(HOST, {})
        check("删规则文档后模板回空（apiTemplateSet=false）", one.get("apiTemplateSet") is False, fails)
        check("删规则文档后模板回空（searchTemplateSet=false）", one.get("searchTemplateSet") is False, fails)
        doc = web_state().get("siteTemplateDoc", {})
        check("删规则文档后诊断态 path 空", not doc.get("path"), fails, str(doc))
        ipc("web-token-remove %s" % HOST_URL)
        check("删令牌（带协议网址）：元数据键移除", HOST not in token_hosts(), fails,
              str(list(token_hosts().keys())[:4]))

        # ⑥ 未配域仍如实报令牌引导
        r = search(HOST, "部署")
        check("未配域搜索如实报令牌引导",
              not r.get("ok") and "令牌" in str(r.get("error", "")), fails, str(r.get("error", ""))[:40])
    finally:
        # 恢复原规则目录（须在关进程前，ipc 才通）+ 删测试令牌
        try:
            if saved_rule_dir is not None:
                cur_save = ipc("path-state").get("paths", {}).get("saveDir", "")
                ipc("path-config %s|%s" % (cur_save, saved_rule_dir))
                ipc("web-token-remove %s" % HOST)
        except Exception:
            pass
        subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)
        shutil.rmtree(tmp_rules, ignore_errors=True)
    print()
    if fails:
        print(f"❌ {len(fails)} 项未过：{fails}")
        return 1
    print("✅ 站点读搜能力增强真链路验证全过（D-114）")
    return 0


if __name__ == "__main__":
    sys.exit(main())
