#!/usr/bin/env python3
"""设置页提示图标与气泡的真机截图（T-257）。

为什么需要专门的脚本：
  自测能证明"图标存在、objectName 对"，但**证明不了"气泡长什么样、有没有出界"**。
  本项目已两次栽在这上面（T-250 的空状态不显示、气泡被裁 2px），
  规范 §10.4 也明确"布局类缺陷只能靠真机截图发现"。

悬停怎么拍的：
  本环境无法注入真实鼠标移动（拖记事本同样失败，见 MEMORY 环境硬限制）。
  所以不模拟 hover，而是**直接调 QML 的 showHint()** 把气泡显示出来——
  这与 hover 走的是同一条渲染路径（同一个 Rectangle、同一定位逻辑），
  差别只在"触发源"，而本轮要验的正是布局，不是事件投递。

做法：通过 IPC 让程序执行一段 QML？没有这种通道。
  退路：改用一个极小的 QML 测试壳 —— 不可行，SettingsPanel 依赖 C++ context property。
  实际采用：临时给 SettingsPanel 加一个"截图模式"环境变量，启动即显示某个提示。

用法：python tools/test/capture_hint.py
产物：docs/design/screenshots/T-257-settings-hints.png
退出码：0 = 成功；1 = 失败
"""
import os
import shutil
import subprocess
import sys
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "tools", "test"))
from e2e_test import ipc  # noqa: E402
from capture_ui import grab, stop_app  # noqa: E402

EXE = os.path.join(ROOT, "build-ninja", "bin", "DeskMate.exe")
OUT_DIR = os.path.join(ROOT, "docs", "design", "screenshots")


def wait_ready(tries=60):
    for _ in range(tries):
        try:
            r = ipc("status", timeout=1.0)
            if r and r.get("ok"):
                return True
        except Exception:
            pass
        time.sleep(0.25)
    return False


def main():
    stop_app()
    # DESKMATE_HINT_PROBE=<图标 objectName>：启动后自动打开设置页并显示该图标的提示气泡。
    # 这是**测试专用**入口，不启用时行为与生产完全一致（见 SettingsPanel 里对
    # hintProbeName 的用法说明）。
    env = dict(os.environ)
    env["DESKMATE_HINT_PROBE"] = "hintActiveChannel"

    print("启动程序（提示气泡探针模式）…")
    subprocess.Popen([EXE], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    if not wait_ready():
        print("❌ 程序未能就绪")
        return 1

    time.sleep(1.0)
    print("打开设置页…")
    ipc("open-settings", timeout=2.0)
    time.sleep(1.8)

    out = os.path.join(OUT_DIR, "T-257-settings-hints.png")
    size = grab("DeskMate设置", out)
    if not size:
        print("❌ 未找到设置窗口")
        stop_app()
        return 1
    print("✅ 截图 %s (%dx%d)" % (out, size[0], size[1]))

    # 第二张：页面最下方的图标，验"气泡靠近窗口底是否上翻、是否被裁"。
    # 这张不能用第一张替代——第一条气泡在页面中部，永远碰不到下边界，
    # 而"会不会被窗口底裁掉"正是最容易出问题的地方。
    #
    # T-279 修正：原目标 hintFeishuRedirect 已随飞书配置迁到功能手册页（T-277），
    # 设置页里不再有那个图标，探针会什么都拿不到、第二张图永远是"未找到窗口"。
    # 改用设置页当前最靠下的图标 hintCustomReady（自定义通道就绪提示）。
    # 探针机制本身只在设置页生效（SettingsPanel.probeHint），手册页没有该入口。
    stop_app()
    env["DESKMATE_HINT_PROBE"] = "hintCustomReady"
    print("启动程序（底部图标探针）…")
    subprocess.Popen([EXE], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    if not wait_ready():
        print("❌ 第二次启动未能就绪")
        return 1
    time.sleep(1.0)
    ipc("open-settings", timeout=2.0)
    time.sleep(2.2)
    out2 = os.path.join(OUT_DIR, "T-257-settings-hints-bottom.png")
    size2 = grab("DeskMate设置", out2)
    if size2:
        print("✅ 底部图标截图 %s (%dx%d)" % (out2, size2[0], size2[1]))
    else:
        print("❌ 未找到设置窗口（第二次）")
        stop_app()
        return 1

    stop_app()
    print("程序已关闭")
    return 0


if __name__ == "__main__":
    sys.exit(main())