# -*- coding: utf-8 -*-
"""验证启动自检的**配置判别**（D-92 重写；原 T-249 免费通道版已废）。

D-92 起免费通道彻底删除：只有用户配置的付费 OpenAI 兼容接口。
启动自检的判据从"是否走内置免费通道"改为"配置是否齐全（customReady）"：
  · 地址+模型+密钥齐全 + 重启 → `lastModelOkAt` **必须**被刷新（真发了请求）
  · 配置不全（首次安装）+ 重启 → `lastModelOkAt` **不得**出现（没发请求，
    不给首次用户落红字）

注意：正向用例需要一个真实可达的付费端点才能刷新 lastModelOkAt；
若本机未配置有效端点，正向用例会如实报"未刷新"（这是环境前提，不是产品缺陷）。
反向用例（未配置不查）不依赖网络，恒可验。

用法：python tools/test/verify_startup_guard.py
脚本自己启停程序，结束时把用户原始配置写回。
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

EXE_CANDIDATES = ("build-ninja/bin/DeskMate.exe", "build-debug/bin/DeskMate.exe")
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
    subprocess.run(["taskkill", "/F", "/IM", "DeskMate.exe"], capture_output=True)
    time.sleep(1.5)


def start(exe):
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


def write_conv(base, configured):
    """以原始配置为底，写一个"齐全"或"不全"的配置。"""
    with open(base, encoding="utf-8") as f:
        d = json.load(f)
    if configured:
        # 保留原始 baseUrl/model（若有），否则给一个占位（正向需真实端点才刷新）
        d.setdefault("baseUrl", "https://example.invalid/v1")
        d.setdefault("model", "probe-model")
    else:
        d["baseUrl"] = ""
        d["model"] = ""
    d.pop("customEnabled", None)   # D-92：该键已废
    with open(CONV, "w", encoding="utf-8") as f:
        json.dump(d, f, ensure_ascii=False, indent=2)


def wait(pred, seconds):
    end = time.time() + seconds
    while time.time() < end:
        if pred():
            return True
        time.sleep(0.5)
    return False


def main():
    print("=" * 70)
    print("D-92 启动自检配置判别：配置齐全才查、未配置不查")
    print("=" * 70)

    exe = find_exe()
    if not exe:
        print("未找到 DeskMate.exe，请先构建")
        return 2

    conv_backup = CONV + ".guard-backup"
    conn_backup = CONN + ".guard-backup"
    had_conv = os.path.exists(CONV)
    if had_conv:
        shutil.copy2(CONV, conv_backup)
    else:
        with open(conv_backup, "w", encoding="utf-8") as f:
            json.dump({}, f)
    if os.path.exists(CONN):
        shutil.copy2(CONN, conn_backup)

    kill_all()

    try:
        # ---------- 反向（不依赖网络，恒可验）：未配置不得自检 ----------
        print("\n[1] 反向：配置不全（首次安装）启动后不得自检")
        write_conv(conv_backup, configured=False)
        if os.path.exists(CONN):
            os.remove(CONN)
        p = start(exe)
        print("    已启动，故意多等 15s（判据写错的话请求早该落地）…")
        time.sleep(15)
        st = ipc("conv-status")
        ready = st.get("customReady")
        leaked = last_ok_at()
        stop(p)
        check("反向前提成立：此刻配置不全", ready is False,
              "conv-status.customReady=%r" % ready)
        check("未配置启动后没有发起自检", not leaked,
              "lastModelOkAt=%r（应为空）" % leaked)

        # ---------- 正向：配置齐全必须自检（需真实端点）----------
        print("\n[2] 正向：配置齐全启动后必须自检（需真实可达端点）")
        write_conv(conv_backup, configured=True)
        if os.path.exists(CONN):
            os.remove(CONN)
        p = start(exe)
        print("    已启动，等自检完成（异步，最多 40s）…")
        got = wait(lambda: bool(last_ok_at()), 40)
        st2 = ipc("conv-status")
        ready2 = st2.get("customReady")
        stop(p)
        check("正向前提成立：此刻配置齐全", ready2 is True,
              "conv-status.customReady=%r" % ready2)
        check("配置齐全启动后确实发了自检请求", got,
              "lastModelOkAt=%r（若端点不可达则为空，属环境前提）" % last_ok_at())

    finally:
        print("\n[3] 还原用户原始配置")
        kill_all()
        if had_conv:
            shutil.copy2(conv_backup, CONV)
        elif os.path.exists(CONV):
            os.remove(CONV)
        if os.path.exists(conn_backup):
            shutil.copy2(conn_backup, CONN)
        os.remove(conv_backup)
        if os.path.exists(conn_backup):
            os.remove(conn_backup)
        check("原始配置已还原", True)

    passed = sum(1 for _, ok, _ in results if ok)
    print("\n" + "=" * 70)
    if passed == len(results):
        print("PASS：启动自检配置判别 %d 项全部符合预期" % passed)
        return 0
    print("FAIL：%d/%d 通过" % (passed, len(results)))
    for name, ok, detail in results:
        if not ok:
            print("   失败：" + name + ((" | " + detail) if detail else ""))
    return 1


if __name__ == "__main__":
    sys.exit(main())
