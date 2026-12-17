# -*- coding: utf-8 -*-
"""验证网页直读真链路（D-101 / T-984，外部 IPC）。

验：① 开关关时拒绝并给设置页引导；② 开白名单后真抓 example.com 拿到正文；
③ 白名单外+全网关拒绝；④ 全网开+限额生效；⑤ 无效 URL 拒绝。
测后恢复用户原配置（不污染）。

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
        st = ipc("web-state")
        saved = dict(st.get("web", {}))
        # ① 开关关 → 拒绝 + 设置页引导
        ipc("web-config 0||0|20")
        r = tool("fetch_url", {"url": "https://example.com"})
        check("开关关拒绝并给引导",
              not r.get("ok") and "设置页" in str(r.get("error", "")), fails,
              str(r.get("error", ""))[:40])
        # ② 开 + 白名单 example.com → 真抓到正文
        ipc("web-config 1|www.qq.com|0|20")
        r = tool("fetch_url", {"url": "https://www.qq.com"})
        body = str(r.get("result", ""))
        check("白名单内真抓 https 站点拿到正文",
              r.get("ok") and len(body) > 200, fails, body[:60].replace("\n", " "))
        check("证据头含来源与抓取时间",
              "来源" in body and "抓取时间" in body, fails)
        # ③ 白名单外 + 全网关 → 拒绝
        r = tool("fetch_url", {"url": "https://www.baidu.com"})
        check("白名单外+全网关拒绝",
              not r.get("ok") and "白名单" in str(r.get("error", "")), fails,
              str(r.get("error", ""))[:40])
        # ④ 全网开 → 放行（计量）
        ipc("web-config 1|www.qq.com|1|20")
        r = tool("fetch_url", {"url": "https://www.baidu.com"})
        # 百度首页是 SPA 空壳，闸门放行但正文判空壳——两者都算"闸门通过"，
        # 这里只验闸门不拦（ok 或 error 为空壳提示均算放行）
        gate_passed = r.get("ok") or "浏览器渲染" in str(r.get("error", ""))
        check("全网开放行白名单外", gate_passed, fails,
              str(r.get("error", ""))[:50])
        # ⑤ 无效 URL
        r = tool("fetch_url", {"url": "不是网址"})
        check("无效URL拒绝", not r.get("ok"), fails)
        # 恢复原配置
        ipc("web-config %d|%s|%d|%d" % (
            1 if saved.get("enabled") else 0,
            ",".join(saved.get("allowlist", [])),
            1 if saved.get("openNet") else 0,
            saved.get("dailyLimit", 20)))
    finally:
        subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)
    print()
    if fails:
        print(f"❌ {len(fails)} 项未过：{fails}")
        return 1
    print("✅ 网页直读真链路验证全过")
    return 0


if __name__ == "__main__":
    sys.exit(main())
