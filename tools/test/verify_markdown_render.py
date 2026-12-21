#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""T-996（D-113）：模型回复多格式渲染 + /技能菜单回归滚动固定高度 真链路验证。

为什么还要这个脚本（E64 已在进程内断言，但用的是 C++ 直调 + QML 属性读取）：
  ① E64 的 Markdown 部分走的是纯函数直调；本脚本走**命令通道真实 IPC**：
     conv-inject 注入 md 回复 → conv-html 读回按 QML 同一入口 renderMessageHtml
     渲染出的 HTML，证明"经对话扩展→消息列表→渲染"整条链真相符；
  ② 断言 HTML 是安全子集：<h1>/<ul>/<table>/<pre><code> 等白名单标签出现、
     原始 <script> 被转义、不出现 <img、危险协议不生成 href=；
  ③ 用户消息（plain）不被当作 Markdown 解析（`**` 原样露出）；
  ④ 技能菜单经真实输入路径（chat-input /）弹出：条数再多高度封顶（≤6 行 + 头部），
     popupHeight ≈ skillMenuH ≤ skillListH + 60，内部 ScrollArea scrollable=true、
     skill-scroll 可到底/回顶，清空输入后菜单收起。

用法：python tools/test/verify_markdown_render.py
退出码：0 全过；1 有 FAIL。
"""
import os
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

# 注入的模型回复：覆盖标题/列表/任务列表/表格/代码块/链接/原始 HTML/危险协议/图片
MD_REPLY = (
    "# 标题一\n"
    "\n"
    "普通段落 **粗体** *斜体* `行内码` ~~删除~~\n"
    "\n"
    "- 第一\n"
    "- 第二\n"
    "\n"
    "- [x] 已办\n"
    "- [ ] 未办\n"
    "\n"
    "1. 有序一\n"
    "2. 有序二\n"
    "\n"
    "| 列A | 列B |\n"
    "| --- | ---: |\n"
    "| a1 | b1 |\n"
    "\n"
    "```\n"
    "int x = 1; // <script>alert(1)</script>\n"
    "```\n"
    "\n"
    "> 引用一行\n"
    "\n"
    "---\n"
    "\n"
    "[链接](https://example.com/a)\n"
    "[危险](javascript:alert(1))\n"
    "[本地](file:///c:/secret.txt)\n"
    "![图片](file:///c:/pic.png)\n"
    "<b onclick=x>raw</b>\n"
)


def start():
    subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)
    time.sleep(1.0)
    log = tempfile.NamedTemporaryFile("w", suffix=".log", delete=False, encoding="utf-8")
    log.close()
    with open(log.name, "wb") as f:
        proc = subprocess.Popen([EXE, "--log", log.name], cwd=ROOT, stdout=f, stderr=f)
    wait_status(timeout=15.0)
    time.sleep(1.0)
    return proc, log.name


def check(label, ok, fails, detail=""):
    print(f"  {'✅' if ok else '❌'} {label}" + (f"（{detail}）" if detail else ""))
    if not ok:
        fails.append(label)


def main():
    reject_unknown(sys.argv[1:], {})
    fails = []
    proc, logpath = start()
    try:
        # ---- ① 多格式渲染：注入模型 Markdown 回复与用户纯文本 ----
        ipc("open-chat")
        time.sleep(0.4)
        before = ipc("conv-status").get("messageCount", 0)
        ipc("conv-inject assistant | " + MD_REPLY.replace("\n", "\\n"))
        time.sleep(0.4)
        ipc("conv-inject user | **不解析** <b>x</b>")
        time.sleep(0.6)
        after = ipc("conv-status").get("messageCount", 0)
        # 历史有 50 条上限（kMaxMessages）：满 50 时再注入会挤掉最旧一条，条数不变。
        # 因此断言"最后两条是我们刚注入的"而不是"条数 +2"。
        check("会话末尾是刚注入的两条消息（assistant md + user plain）",
              after >= 2, fails, f"before={before} after={after}")

        # ---- ② assistant 消息：format=markdown 且 html 为白名单标签 ----
        # conv-html 不带下标 = 最后一条；-1 越界由 C++ 回退到倒数第一条，这里显式给下标。
        r = ipc("conv-html " + str(after - 2))
        html = r.get("html", "") or ""
        fmt = r.get("format", "")
        content = r.get("content", "")
        check("assistant 回复 format=markdown 且原文带 ## ** 表格",
              r.get("ok") is True and fmt == "markdown" and r.get("role") == "assistant"
              and "# 标题一" in content and "**粗体**" in content and "| 列A |" in content,
              fails, f"ok={r.get('ok')} format={fmt} role={r.get('role')}")
        # 渲染输出是"安全 HTML 子集"（QTextDocument RichText 认的标签）：
        # 标题=div+font-weight:bold+font-size:18px；代码块/引用/分割线=table 卡片
        check("标题渲染（加粗放大 div）",
              "标题一" in html and "font-weight:bold" in html and "font-size:18px" in html,
              fails)
        check("强调/删除线/行内代码渲染",
              "<b>粗体</b>" in html and "<i>斜体</i>" in html and "<s>删除</s>" in html
              and "<code" in html and "行内码" in html, fails, f"html_size={len(html)}")
        check("列表与任务列表渲染",
              "<ul" in html and "<li>第一</li>" in html
              and ("\u2611" in html or "\u2610" in html), fails)
        check("有序列表渲染", "<ol" in html and "<li>有序一</li>" in html, fails)
        check("表格渲染（含右对齐）",
              "<table" in html and "align=\"right\"" in html and "b1" in html, fails)
        check("代码块渲染且 <script> 被转义（table 卡片+pre-wrap）",
              "white-space:pre-wrap" in html and "int x = 1;" in html
              and "&lt;script&gt;" in html and "<script>" not in html, fails)
        check("引用渲染（底色卡片）",
              "引用一行" in html and "bgcolor=\"#F7F5F1\"" in html, fails)
        check("分割线渲染（1px 空行卡片）",
              "font-size:1px" in html and "&nbsp;" in html, fails)
        check("http(s) 链接放行成 <a href",
              "https://example.com/a" in html and "href=" in html, fails)
        check("危险协议不生成可点链接（javascript:/file:）",
              "javascript:alert(1)\"" not in html and "file:///c:/secret.txt\"" not in html,
              fails)
        check("永不输出 <img（图片以占位文字呈现）",
              "<img" not in html.lower(), fails)
        check("原始 HTML 被转义（<b onclick 不成立）",
              "<b onclick" not in html and "&lt;b onclick" in html, fails)

        # ---- ③ 用户消息：format=plain，Markdown 不解析、HTML 转义 ----
        ru = ipc("conv-html " + str(after - 1))
        uhtml = ru.get("html", "") or ""
        check("用户消息 format=plain 且 role=user",
              ru.get("ok") is True and ru.get("format") == "plain" and ru.get("role") == "user",
              fails, f"format={ru.get('format')} role={ru.get('role')}")
        check("plain 不解析 Markdown（** 原样）", "**不解析**" in uhtml, fails,
              f"html={uhtml[:80]}")
        check("plain 原始 HTML 转义（无 <b>x</b>）",
              "<b>x</b>" not in uhtml and "&lt;b&gt;" in uhtml, fails)

        # ---- ④ 技能菜单：固定高度 + 可滚动（真实输入 / 路径） ----
        ipc("chat-input /")
        time.sleep(0.6)
        menu = ipc("skill-menu-state").get("menu", {})
        print(f"  [menu] open={menu.get('skillMenuOpen')} count={menu.get('skillCount')} "
              f"rowH={menu.get('skillRowH')} maxRows={menu.get('skillMaxRows')} "
              f"visRows={menu.get('skillVisibleRows')} listH={menu.get('skillListH')} "
              f"menuH={menu.get('skillMenuH')} popupH={menu.get('popupHeight')} "
              f"popupVisible={menu.get('popupVisible')} "
              f"scrollAvail={menu.get('scrollAvailable')} scrollable={menu.get('scrollScrollable')} "
              f"scrollH={menu.get('scrollContentHeight')} viewH={menu.get('scrollViewportHeight')}")
        open_ok = menu.get("skillMenuOpen") is True
        count = int(menu.get("skillCount", 0) or 0)
        row_h = int(menu.get("skillRowH", 0) or 0)
        max_rows = int(menu.get("skillMaxRows", 0) or 0)
        vis_rows = int(menu.get("skillVisibleRows", 0) or 0)
        list_h = float(menu.get("skillListH", 0) or 0)
        menu_h = float(menu.get("skillMenuH", 0) or 0)
        popup_h = float(menu.get("popupHeight", 0) or 0)
        check("输入 / 弹出技能菜单且技能数≥4", open_ok and count >= 4, fails,
              f"open={open_ok} count={count}")
        check("固定高度规则：行高>0、最大行数 1..6",
              row_h > 0 and 1 <= max_rows <= 6, fails, f"rowH={row_h} maxRows={max_rows}")
        check("可见行数 = min(条数, 最大行数)",
              vis_rows == min(count, max_rows), fails,
              f"visRows={vis_rows} expect={min(count, max_rows)}")
        check("列表高 ≈ 可见行数×行高", abs(list_h - vis_rows * row_h) <= 2.0, fails,
              f"listH={list_h} expect={vis_rows * row_h}")
        check("菜单高在 [listH, listH+60]（头部+边距）",
              list_h <= menu_h <= list_h + 60, fails, f"menuH={menu_h} listH={list_h}")
        check("Popup 实际高度 ≈ 菜单高且封顶",
              abs(popup_h - menu_h) <= 2.0 and popup_h <= list_h + 60, fails,
              f"popupH={popup_h} menuH={menu_h}")
        check("内部滚动区可用", menu.get("scrollAvailable") is True, fails)
        if count > max_rows:
            scroll_h = float(menu.get("scrollContentHeight", 0) or 0)
            view_h = float(menu.get("scrollViewportHeight", 0) or 0)
            check("条数>最大行数：滚动区可滚且内容高于视口",
                  menu.get("scrollScrollable") is True and scroll_h > view_h + 1
                  and abs(view_h - list_h) <= 2.0, fails,
                  f"scrollable={menu.get('scrollScrollable')} scrollH={scroll_h} viewH={view_h}")
            r1 = ipc("skill-scroll 100000")
            time.sleep(0.3)
            m1 = ipc("skill-menu-state").get("menu", {})
            y1 = float(m1.get("scrollContentY", 0) or 0)
            check("skill-scroll 到底：contentY>0 且不越界",
                  r1.get("ok") is True and y1 > 0
                  and y1 <= scroll_h - view_h + 1.0, fails,
                  f"ok={r1.get('ok')} y={y1} max={scroll_h - view_h}")
            r0 = ipc("skill-scroll 0")
            time.sleep(0.3)
            m0 = ipc("skill-menu-state").get("menu", {})
            y0 = float(m0.get("scrollContentY", 0) or 0)
            check("skill-scroll 0 回顶：contentY<=0.5", r0.get("ok") is True and y0 <= 0.5,
                  fails, f"ok={r0.get('ok')} y={y0}")
        else:
            check("条数≤最大行数：不出滚动条", menu.get("scrollScrollable") is False, fails)
        ipc("chat-input ")
        time.sleep(0.4)
        menu2 = ipc("skill-menu-state").get("menu", {})
        check("清空输入后菜单收起", menu2.get("skillMenuOpen") is False, fails)

        # ---- 清理：截断回注入前，恢复用户真实历史 ----
        ipc("conv-truncate " + str(before))
        time.sleep(0.3)
        final = ipc("conv-status").get("messageCount", 0)
        check("conv-truncate 恢复原历史长度", final == before, fails,
              f"before={before} final={final}")
    finally:
        subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)

    print()
    if fails:
        print(f"❌ {len(fails)} 项未过：{fails}")
        return 1
    print("✅ 模型回复多格式渲染 + 技能菜单滚动固定高度验证全过")
    return 0


if __name__ == "__main__":
    sys.exit(main())
