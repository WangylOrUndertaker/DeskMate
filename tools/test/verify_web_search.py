#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""验证站点内检索 + 全网免费搜索真链路（D-108 / T-991；D-109 / T-992，外部 IPC）。

验：① search_site 未配令牌域拒绝且含「令牌」引导；
② 配只读令牌即可搜（D-109 默认通用模板兜底，不再拒绝「未配检索模板」）；
③ 缺 query 拒绝；④ 缺 host 拒绝；
⑤ web_search 未配 Key 拒绝且含「Key」引导；⑥ 配 Key 经闸门（取数类B8）；
⑦ 检索模板只在规则目录的站点模板规则文档里配（D-115 / T-998）：临时规则目录写文档
   → 可读；删文档 → 回默认模板（仍不拒绝）；⑧ 搜索服务地址可配可恢复默认。
测后恢复用户原配置（原规则目录）与令牌/Key（不污染）。令牌/Key 只进凭据管理器，脚本用假值验链路。

用法：python tools/test/verify_web_search.py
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
HOST = "verify-search.example.com"
FAKE_TOKEN = "verify_search_fake_not_real"  # secret-allow B12: 测试假令牌非真实凭据，测后删除
FAKE_KEY = "verify_web_search_key_fake"     # secret-allow B12: 测试假Key非真实凭据，测后删除
DOC_NAME = "站点模板规则.md"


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
    tmp_rules = tempfile.mkdtemp(prefix="dm_verify_rules_")
    saved_rule_dir = None
    try:
        st = ipc("web-state").get("web", {})
        saved_ep = st.get("searchEndpoint", "")
        saved_key_set = st.get("searchKeySet", False)
        paths = ipc("path-state").get("paths", {})
        saved_rule_dir = paths.get("ruleDir", "")
        # 清掉可能残留的测试域令牌；规则目录切到临时目录（不碰用户真实规则文档）
        ipc("web-token-remove %s" % HOST)
        ipc("path-config %s|%s" % (paths.get("saveDir", ""), tmp_rules))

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
        # ⑦ 检索模板只在规则目录的规则文档里配：写文档 → searchTemplateSet=true；删文档 → 回默认模板
        doc_path = os.path.join(tmp_rules, DOC_NAME)
        with open(doc_path, "w", encoding="utf-8") as f:
            f.write("<!-- " + DOC_NAME + " -->\n```json\n"
                    + json.dumps({"sites": {HOST: {"searchTemplate": "{scheme}://{host}/rest/api/search?cql={query}"}}},
                                 ensure_ascii=False, indent=2) + "\n```\n")
        check("规则文档检索模板已读（searchTemplateSet）",
              ipc("web-state").get("web", {}).get("tokenHosts", {}).get(HOST, {}).get("searchTemplateSet") is True,
              fails)
        os.remove(doc_path)
        check("删规则文档后检索模板回空（searchTemplateSet=false）",
              ipc("web-state").get("web", {}).get("tokenHosts", {}).get(HOST, {}).get("searchTemplateSet") is False,
              fails)
        r = search(HOST, "客户配置")
        check("无规则文档时回默认模板（仍可搜，不拒绝）",
              "没配检索模板" not in str(r.get("error", "")), fails)
        # 恢复原配置
        ipc("web-search-endpoint-set %s" % saved_ep)
        if not saved_key_set:
            ipc("web-search-key-set ")
        ipc("web-token-remove %s" % HOST)
    finally:
        try:
            if saved_rule_dir is not None:
                cur_save = ipc("path-state").get("paths", {}).get("saveDir", "")
                ipc("path-config %s|%s" % (cur_save, saved_rule_dir))
        except Exception:
            pass
        subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)
        shutil.rmtree(tmp_rules, ignore_errors=True)
    print()
    if fails:
        print(f"❌ {len(fails)} 项未过：{fails}")
        return 1
    print("✅ 站点检索+全网搜索真链路验证全过（D-109）")
    return 0


if __name__ == "__main__":
    sys.exit(main())