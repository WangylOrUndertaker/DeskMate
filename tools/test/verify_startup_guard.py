# -*- coding: utf-8 -*-
"""验证 T-249 启动自检的**通道判别**：自定义通道会查、内置免费通道不查。

为什么需要这个脚本（而不是只靠 verify_autoconnect.py）
----------------------------------------------------
`verify_autoconnect.py` 只证明了"当前配置（自定义通道）下启动会自检"。
真正容易错的是**边界**：首次安装的用户走内置免费通道，而内置通道的
`LlmConfig.authOptional = true` 让 `isComplete()` 恒真 —— 于是
`m_llm->isConfigured()` 对"从没配置过任何人"的用户也返回 true。

拿 `isConfigured()` 当"配过没有"的判据等于没判：保护形同虚设，启动时照样
真发一次请求，失败还把"模型连接失败"落盘 → 用户开机第一眼看到红字。
这个边界只能靠"真的切到免费通道再重启"来验，单元测试替身测不出来（D-35）。

判据（不看日志文案，只看可观测事实）
----------------------------------
· 自定义通道 + 重启 → `lastModelOkAt` **必须**被刷新（证明真发了请求）
· 免费通道 + 重启 → `lastModelOkAt` **不得**出现（证明没发请求）

用法
----
    python tools/test/verify_startup_guard.py

脚本自己启停程序，并在结束时把用户原始配置写回（含 customEnabled）。
"""
import json
import os
import shutil
import subprocess
import sys
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.dirname(__file__))
from e2e_test import ipc  # noqa: E402

EXE_CANDIDATES = ("build-ninja/bin/SpiritPet.exe", "build-debug/bin/SpiritPet.exe")
CONV = os.path.join(os.path.expanduser("~"), ".workbuddy", "pet-conversation.json")
CONN = os.path.join(os.path.expanduser("~"), ".workbuddy", "pet-conn-state.json")

results = []


def check(name, ok, detail=""):
    results.append((name, ok, detail))
    print(("  ✅ " if ok else "  ❌ ") + name + (" | " + detail if detail else ""))


def find_exe():
    for rel in EXE_CANDIDATES:
        p = os.path.join(ROOT, rel)
        if os.path.exists(p):
            return p
    return None


def read_json(path):
    try:
        with open(path, encoding="utf-8") as f:
            return json.load(f)
    except Exception:
        return {}


def last_ok_at():
    return read_json(CONN).get("lastModelOkAt") or ""


def kill_all():
    subprocess.run(["taskkill", "/F", "/IM", "SpiritPet.exe"], capture_output=True)
    time.sleep(1.5)


def start(exe):
    """启动并等到命令通道可用。返回 Popen。"""
    p = subprocess.Popen([exe], cwd=os.path.dirname(exe))
    end = time.time() + 30.0
    while time.time() < end:
        try:
            if ipc("status").get("ok"):
                return p
        except Exception:
            pass
        time.sleep(0.4)
    return p


def stop(p):
    if not p:
        return
    try:
        p.kill()
        p.wait(timeout=10)
    except Exception:
        pass
    time.sleep(1.5)


def main():
    print("=" * 70)
    print("T-249 启动自检通道判别：自定义会查、内置免费通道不查")
    print("=" * 70)

    exe = find_exe()
    if not exe:
        print("未找到 SpiritPet.exe，请先构建")
        return 2
    if not os.path.exists(CONV):
        print("找不到对话配置 %s（请先启动一次程序）" % CONV)
        return 2

    # 备份原始状态，结束时原样写回
    conv_backup = CONV + ".guard-backup"
    conn_backup = CONN + ".guard-backup"
    shutil.copy2(CONV, conv_backup)
    if os.path.exists(CONN):
        shutil.copy2(CONN, conn_backup)
    orig_enabled = read_json(CONV).get("customEnabled")
    print("\n原始 customEnabled = %r" % orig_enabled)

    kill_all()

    try:
        # ---------- 正向：自定义通道必须自检 ----------
        print("\n[1] 正向：自定义通道（customEnabled=true）启动后必须自检")
        write_conv(conv_backup, customEnabled=True)
        if os.path.exists(CONN):
            os.remove(CONN)          # 用"从无到有"作为判据，比比较时间戳更硬
        p = start(exe)
        print("    已启动，等自检完成（异步，最多 40s）…")
        got = wait(lambda: bool(last_ok_at()), 40)
        st = ipc("conv-status")
        using_default = st.get("usingDefault")
        stop(p)
        check("自定义通道启动后确实发了自检请求", got,
              "lastModelOkAt=%r" % last_ok_at())
        check("正向用例前提成立：此刻用的是自定义通道而非内置",
              using_default is False,
              "conv-status.usingDefault=%r" % using_default)

        # ---------- 反向：免费通道必须不查 ----------
        print("\n[2] 反向：内置免费通道（customEnabled=false）启动后不得自检")
        write_conv(conv_backup, customEnabled=False)
        if os.path.exists(CONN):
            os.remove(CONN)
        p = start(exe)
        print("    已启动，故意多等 20s（判据写错的话请求早该落地）…")
        time.sleep(20)
        st2 = ipc("conv-status")
        using_default2 = st2.get("usingDefault")
        leaked = last_ok_at()
        stop(p)
        check("反向前提成立：此刻确实走内置免费通道",
              using_default2 is True,
              "conv-status.usingDefault=%r" % using_default2)
        check("免费通道启动后没有发起自检", not leaked,
              "lastModelOkAt=%r（应为空）" % leaked)

    finally:
        # ---------- 还原 ----------
        print("\n[3] 还原用户原始配置")
        kill_all()
        shutil.copy2(conv_backup, CONV)
        if os.path.exists(conn_backup):
            shutil.copy2(conn_backup, CONN)
        os.remove(conv_backup)
        if os.path.exists(conn_backup):
            os.remove(conn_backup)
        restored = read_json(CONV).get("customEnabled")
        check("customEnabled 已还原为原始值", restored == orig_enabled,
              "customEnabled=%r" % restored)

    passed = sum(1 for _, ok, _ in results if ok)
    print("\n" + "=" * 70)
    if passed == len(results):
        print("PASS：启动自检通道判别 %d 项全部符合预期" % passed)
        return 0
    print("FAIL：%d/%d 通过" % (passed, len(results)))
    for name, ok, detail in results:
        if not ok:
            print("   失败：" + name + ((" | " + detail) if detail else ""))
    return 1


def write_conv(src, customEnabled):
    """以原始配置为底，只改 customEnabled 写入。"""
    with open(src, encoding="utf-8") as f:
        d = json.load(f)
    d["customEnabled"] = customEnabled
    with open(CONV, "w", encoding="utf-8") as f:
        json.dump(d, f, ensure_ascii=False, indent=2)


def wait(pred, seconds):
    end = time.time() + seconds
    while time.time() < end:
        if pred():
            return True
        time.sleep(0.5)
    return False


if __name__ == "__main__":
    sys.exit(main())