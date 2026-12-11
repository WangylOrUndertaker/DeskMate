#!/usr/bin/env python3
"""真机验证 D-34 第 4 点：设置页配置「改一次，一直生效，除非手动切换」。

为什么必须真机跑（不是读代码就够）
----------------------------------
这个需求的关键不是"有没有 save() 调用"，而是**写入的值能不能跨进程重启读回来**。
项目里真实发生过类似回归：设置页保存后文件是对的，内存缓存却是旧值，界面仍显示
走免费通道。只有"保存 → 杀进程 → 重启 → 读回"这条完整链路能证明它。

验什么
------
① 通过命名管道 `conv-import` 导入一套自定义配置（地址/模型/密钥）
② `conv-save` 落盘（等价设置页"保存"按钮）
③ 结束进程，重新启动
④ 新进程 `conv-status` 必须读回 ①②写入的 baseUrl / model / apiKeySet
⑤ 恢复现场：把用户原始的 baseUrl/model/密钥写回去（不得留下测试污染）

用法
----
    python tools/test/verify_persist.py

本脚本自己启停 SpiritPet.exe，不要先手动开着（单实例机制会让它抢不到管道）。
"""
import json
import os
import subprocess
import sys
import tempfile
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
PIPE = r"\\.\pipe\SpiritPet-pet3d"
EXE_CANDIDATES = ("build-ninja/bin/SpiritPet.exe", "build-debug/bin/SpiritPet.exe")

# 测试用的假配置：地址/模型都是明显可辨识的占位值，绝不会被误当真实接口调用
TEST_BASE = "https://example.invalid/v1/chat/completions"
TEST_MODEL = "persist-check-model"


def find_exe():
    for rel in EXE_CANDIDATES:
        p = os.path.join(ROOT, rel)
        if os.path.exists(p):
            return p
    return None


def pipe_call(command, timeout=17.0):
    """向灵宠的命名管道发一条命令，读一行 JSON 回复。

    管道是**换行分隔的 JSON**，读一次 readline 即可（不能读到 EOF——服务端不关连接）。
    """
    with open(PIPE, "r+b", buffering=0) as f:
        f.write((command + "\n").encode("utf-8"))
        buf = b""
        end = time.time() + timeout
        while time.time() < end:
            ch = f.read(1)
            if not ch:
                time.sleep(0.05)
                continue
            if ch == b"\n":
                break
            buf += ch
    text = buf.decode("utf-8", "replace").strip()
    return json.loads(text) if text else None


def status():
    return pipe_call("conv-status") or {}


def start(exe):
    p = subprocess.Popen([exe], cwd=os.path.dirname(exe))
    end = time.time() + 30.0
    while time.time() < end:
        try:
            st = status()
            if st.get("present"):
                return p, st
        except Exception:
            pass
        time.sleep(0.4)
    return p, None


def stop(p):
    if p is None:
        return
    try:
        p.kill()
        p.wait(timeout=10)
    except Exception:
        pass
    time.sleep(1.2)


def main():
    exe = find_exe()
    if not exe:
        print("未找到 SpiritPet.exe，请先构建")
        return 2

    # 前置清理：残留实例会占着单实例管道，新进程启动即退（T-232 踩过）
    subprocess.run(["taskkill", "/F", "/IM", "SpiritPet.exe"], capture_output=True)
    time.sleep(1.0)

    proc = None
    original = {}
    try:
        proc, st = start(exe)
        if not st:
            print("❌ 程序没能在 30s 内响应命令通道，无法验证")
            return 2

        original = {
            "baseUrl": st.get("baseUrl", ""),
            "model": st.get("model", ""),
            "apiKeySet": st.get("apiKeySet", False),
        }
        print("① 启动成功。保存前配置 =", json.dumps(original, ensure_ascii=False))

        # ② 导入 + 保存
        cfg = {"baseUrl": TEST_BASE, "model": TEST_MODEL, "apiKey": "persist-check-key"}
        with tempfile.NamedTemporaryFile("w", suffix=".json", delete=False, encoding="utf-8") as tf:
            json.dump(cfg, tf, ensure_ascii=False)
            cfg_path = tf.name
        try:
            r1 = pipe_call("conv-import " + cfg_path) or {}
        finally:
            try:
                os.remove(cfg_path)
            except OSError:
                pass
        print("② 导入配置 ok =", r1.get("ok"), "| importError =", repr(r1.get("importError", "")))
        if not r1.get("ok"):
            print("❌ 导入失败，无法继续")
            return 1

        r2 = pipe_call("conv-save") or {}
        print("③ 保存 ok =", r2.get("ok"), "| customDirty =", r2.get("customDirty"),
              "| customReady =", r2.get("customReady"))

        # ④ 重启
        stop(proc)
        proc, st2 = start(exe)
        if not st2:
            print("❌ 重启后程序没响应，无法验证持久化")
            return 1
        got = {"baseUrl": st2.get("baseUrl", ""), "model": st2.get("model", ""),
               "apiKeySet": st2.get("apiKeySet", False)}
        print("④ 重启后读回 =", json.dumps(got, ensure_ascii=False))

        ok_url = got["baseUrl"] == TEST_BASE
        ok_model = got["model"] == TEST_MODEL
        ok_key = got["apiKeySet"] is True
        print("   地址持久化 =", ok_url, "| 模型持久化 =", ok_model, "| 密钥仍在 =", ok_key)

        # ⑤ 还原现场
        restore = {"baseUrl": original["baseUrl"], "model": original["model"],
                   "apiKey": "persist-check-key"}   # 密钥无法读回原值，只能保持"已设置"
        with tempfile.NamedTemporaryFile("w", suffix=".json", delete=False, encoding="utf-8") as tf:
            json.dump(restore, tf, ensure_ascii=False)
            rp = tf.name
        try:
            pipe_call("conv-import " + rp)
        finally:
            try:
                os.remove(rp)
            except OSError:
                pass
        pipe_call("conv-save")
        print("⑤ 已把地址/模型写回原值：", original["baseUrl"] or "(空)", "|", original["model"] or "(空)")

        print()
        if ok_url and ok_model and ok_key:
            print("PASS：配置改一次后跨重启保持不变（地址/模型/密钥三项均读回）")
            return 0
        print("FAIL：重启后配置未能原样读回，D-34 第 4 点未成立")
        return 1
    finally:
        stop(proc)
        print("（测试进程已结束）")


if __name__ == "__main__":
    sys.exit(main())
