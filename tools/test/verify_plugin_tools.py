# -*- coding: utf-8 -*-
"""验证插件化工具注册表（D-92 / T-975）。

用户拍板的能力：
  ① 工具注册表为唯一事实源（AI function calling 与 /技能菜单共用）；
  ② 免费通道彻底删除，未配置给付费接口引导；
  ③ 无 AI 配置时输入 / 弹技能菜单，本地技能可直接执行（读文件/列目录/设提醒/查任务）；
  ④ 首个插件=本地文件读取，新增插件核心零改动。

本环境不依赖真实付费模型：验证本地路径（/菜单 + tool-run）与注册表接线。
function calling 的 tools 协议由 unit_tests + 代码评审覆盖（需真实模型端）。

用法：python tools/test/verify_plugin_tools.py
退出码：0 全过；1 有 FAIL。
"""
import json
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


def main():
    reject_unknown(sys.argv[1:], {})
    fails = []
    proc = start()
    try:
        # ---- ① 工具注册表：四个工具就位 ----
        tl = ipc("tool-list")
        names = {t["name"] for t in tl.get("tools", [])}
        check("工具注册表含 read_file/list_dir/create_todo/list_tasks",
              {"read_file", "list_dir", "create_todo", "list_tasks"} <= names,
              fails, f"names={sorted(names)}")

        # ---- ② 未配置 AI：conv-status 无免费通道字段，configured=false ----
        st = ipc("conv-status")
        check("免费通道字段已删（无 usingDefault/customEnabled）",
              "usingDefault" not in st and "customEnabled" not in st, fails)
        # 注：本机可能已配置付费接口，configured 真值不定；只验字段存在性。
        check("conv-status 含 customReady 字段", "customReady" in st, fails)

        # ---- ③ /技能菜单：输入 / 真的弹出（真实输入路径）----
        ipc("open-chat")
        time.sleep(0.5)
        ipc("chat-input /")
        time.sleep(0.6)
        menu = ipc("skill-menu-state").get("menu", {})
        check("输入 / 弹出技能菜单", menu.get("skillMenuOpen") is True, fails,
              f"open={menu.get('skillMenuOpen')} count={menu.get('skillCount')}")
        check("技能菜单含 4 个本地技能", menu.get("skillCount", 0) >= 4, fails,
              f"count={menu.get('skillCount')}")
        # 清空输入 → 菜单收起
        ipc("chat-input ")
        time.sleep(0.4)
        menu2 = ipc("skill-menu-state").get("menu", {})
        check("清空输入后菜单收起", menu2.get("skillMenuOpen") is False, fails)

        # ---- ④ read_file：真实文件读取 + 边界 ----
        tmp = tempfile.NamedTemporaryFile("w", suffix=".txt", delete=False,
                                          encoding="utf-8")
        tmp.write(" DeskMate 插件化验证内容 hello-975\n第二行")
        tmp.close()
        r = ipc(f'tool-run read_file|{{"path": "{tmp.name.replace(chr(92), chr(92)*2)}"}}')
        check("read_file 读到真实内容", r.get("ok") and "hello-975" in r.get("result", ""),
              fails, f"ok={r.get('ok')}")
        os.unlink(tmp.name)
        # 不存在的文件 → 如实报错
        r2 = ipc('tool-run read_file|{"path": "C:\\\\no_such_file_975.txt"}')
        check("read_file 不存在文件如实报错", not r2.get("ok") and r2.get("error"), fails)
        # 相对路径 → 拒绝
        r3 = ipc('tool-run read_file|{"path": "relative.txt"}')
        check("read_file 拒绝相对路径", not r3.get("ok"), fails)

        # ---- ⑤ list_dir：真实目录 ----
        r4 = ipc(f'tool-run list_dir|{{"path": "{ROOT.replace(chr(92), chr(92)*2)}"}}')
        check("list_dir 列出真实目录", r4.get("ok") and "features" in r4.get("result", ""),
              fails, f"ok={r4.get('ok')}")

        # ---- ⑥ create_todo：/提醒 自然语言解析（与待办页同一解析器）----
        r5 = ipc('tool-run create_todo|{"text": "明天九点 交周报975"}')
        check("create_todo 自然语言建成待办", r5.get("ok") and "已设好" in r5.get("result", ""),
              fails, f"ok={r5.get('ok')} result={r5.get('result','')[:40]}")
        # 缺时间 → 反问（不猜时间，D-56）
        r6 = ipc('tool-run create_todo|{"text": "提醒我交周报975"}')
        check("create_todo 缺时间反问不猜", not r6.get("ok") and "什么时候" in r6.get("error", ""),
              fails, f"error={r6.get('error','')[:40]}")
        # 清理测试待办
        todos = ipc("todo-list").get("todos", [])
        for t in todos:
            if "975" in t.get("title", ""):
                ipc(f"todo-remove {t['id']}")

        # ---- ⑦ list_tasks：确定事实直呈 ----
        r7 = ipc("tool-run list_tasks|{}")
        check("list_tasks 返回真实任务状态", r7.get("ok") and r7.get("result"), fails)

        # ---- ⑧ 未知工具 → 如实报错 ----
        r8 = ipc("tool-run no_such_tool|{}")
        check("未知工具如实报错", not r8.get("ok"), fails)

        # ---- ⑨ /技能命令经对话入口执行（runSlashCommand 真实路径）----
        tmp2 = tempfile.NamedTemporaryFile("w", suffix=".txt", delete=False,
                                           encoding="utf-8")
        tmp2.write("slash-path-content-975")
        tmp2.close()
        before = ipc("conv-status").get("messageCount", 0)
        ipc(f'conv-send /读取文件 {tmp2.name}')
        time.sleep(0.6)
        after = ipc("conv-status").get("messageCount", 0)
        check("/读取文件 经对话入口执行并进历史", after >= before + 2, fails,
              f"before={before} after={after}")
        os.unlink(tmp2.name)

    finally:
        subprocess.run(["taskkill", "/IM", "DeskMate.exe", "/F"], capture_output=True)

    print()
    if fails:
        print(f"❌ {len(fails)} 项未过：{fails}")
        return 1
    print("✅ 插件化工具注册表验证全过")
    return 0


if __name__ == "__main__":
    sys.exit(main())
