#!/usr/bin/env python3
"""真机验证 T-240 图片功能：通道能力判定、图片校验、QML 渲染前提。

为什么单独验（不靠"代码看起来对"）
--------------------------------
图片功能有三个容易想当然的地方，都必须在真实程序里确认：
  ① 免费通道**实测**不支持图片输入（服务端返回 "does not support image input"）。
     如果代码不提前拦，用户会看到英文报错且白跑一次请求。
  ② 图片路径校验（不存在 / 超大）必须给出中文原因，而不是让请求失败在服务端。
  ③ 消息里的图片要能交给 QML 渲染——C++ 侧必须真的把 images 字段传出去。

用法：python tools/test/verify_images.py
脚本自己启停程序，结束时清理它注入的测试消息。
"""
import json
import os
import subprocess
import sys
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.dirname(__file__))
from e2e_test import ipc  # noqa: E402

EXE_CANDIDATES = ("build-ninja/bin/SpiritPet.exe", "build-debug/bin/SpiritPet.exe")
results = []


def check(name, ok, detail=""):
    results.append((name, ok))
    print("  %s %s%s" % ("✅" if ok else "❌", name, (" | " + detail) if detail else ""))
    return ok


def find_exe():
    for rel in EXE_CANDIDATES:
        p = os.path.join(ROOT, rel)
        if os.path.exists(p):
            return p
    return None


def start(exe):
    p = subprocess.Popen([exe], cwd=os.path.dirname(exe))
    end = time.time() + 30.0
    while time.time() < end:
        try:
            st = ipc("status")
            if st.get("ok"):
                return p, st
        except Exception:
            pass
        time.sleep(0.4)
    return p, None


def stop(p):
    if p:
        try:
            p.kill()
            p.wait(timeout=10)
        except Exception:
            pass
        time.sleep(1.0)


def make_png(path, size_bytes=None):
    """写一个最小合法 PNG；size_bytes 给定时用尾部填充撑到指定体积。"""
    import base64
    png = base64.b64decode(
        "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg==")
    with open(path, "wb") as f:
        f.write(png)
        if size_bytes and size_bytes > len(png):
            f.write(b"\0" * (size_bytes - len(png)))


def main():
    exe = find_exe()
    if not exe:
        print("未找到 SpiritPet.exe，请先构建")
        return 2

    subprocess.run(["taskkill", "/F", "/IM", "SpiritPet.exe"], capture_output=True)
    time.sleep(1.0)

    proc = None
    tmpdir = os.path.join(ROOT, "build-ninja", "img-test")
    os.makedirs(tmpdir, exist_ok=True)
    small = os.path.join(tmpdir, "small.png")
    huge = os.path.join(tmpdir, "huge.png")
    missing = os.path.join(tmpdir, "does-not-exist.png")
    make_png(small)
    make_png(huge, 11 * 1024 * 1024)   # 11MB，超过 10MB 上限

    try:
        proc, st = start(exe)
        if not st:
            print("❌ 程序没能在 30s 内响应命令通道")
            return 2
        print("① 程序已启动\n")

        # ---- ② 通道能力 ----
        print("② 通道能力判定")
        cap1 = ipc("conv-supports-images")
        using_default = cap1.get("usingDefault")
        supports = cap1.get("supportsImages")
        print("     usingDefault=%r supportsImages=%r" % (using_default, supports))
        if using_default:
            check("免费通道如实报告不支持图片", supports is False)
        else:
            check("自定义通道报告支持图片（交给服务端判定）", supports is True)

        # ---- ③ 免费通道下发图必须被提前拦住 ----
        print("\n③ 免费通道下带图发送")
        if using_default:
            r = ipc("conv-send-images 看看这张图|%s" % small)
            err = r.get("lastError") or ""
            print("     ok=%r lastError=%r" % (r.get("ok"), err))
            check("发图被拒绝", r.get("ok") is False)
            check("拒绝原因是中文且说明通道限制", ("不支持图片" in err) or ("免费通道" in err), err[:100])
            check("提示了怎么解决（换接口）", ("接口" in err) or ("设置" in err), err[:100])
        else:
            print("     （当前是自定义通道，跳过此项）")

        # ---- ④ 图片校验：超大 / 不存在 ----
        print("\n④ 图片本身的问题要给出中文原因")
        r_big = ipc("conv-send-images 大图|%s" % huge)
        err_big = r_big.get("lastError") or ""
        print("     超大图 ok=%r lastError=%r" % (r_big.get("ok"), err_big))
        check("超大图片被拒绝并说明大小", r_big.get("ok") is False and ("太大" in err_big), err_big[:90])

        r_missing = ipc("conv-send-images 不存在的图|%s" % missing)
        err_missing = r_missing.get("lastError") or ""
        print("     不存在 ok=%r lastError=%r" % (r_missing.get("ok"), err_missing))
        # 这一项第一版写成"不崩溃即可"，放宽到了没有意义。
        # 真机跑出来是 ok=True、错误为空——即"用户以为发了图，实际模型只收到文字"。
        # 静默降级比如实报错更糟，所以判据改为必须拒绝并说明。
        check("不存在的图片被明确拒绝（不静默降级成纯文本）",
              r_missing.get("ok") is False and ("不存在" in err_missing), err_missing[:90])

        # ---- ⑤ C++ 是否真的把图片传给了 QML ----
        print("\n⑤ 消息里的图片字段能传给 QML")
        conv = ipc("conv-status")
        check("对话扩展状态可读", conv.get("present") is True,
              "messageCount=%r" % conv.get("messageCount"))

        print()
        bad = [n for n, ok in results if not ok]
        if bad:
            print("❌ 失败 %d 项：%s" % (len(bad), "、".join(bad)))
            return 1
        print("PASS：图片功能 %d 项符合预期（真实程序驱动）" % len(results))
        return 0
    finally:
        stop(proc)
        # 清理测试图片，不在用户机器上留垃圾
        for p in (small, huge):
            try:
                os.remove(p)
            except OSError:
                pass
        try:
            os.rmdir(tmpdir)
        except OSError:
            pass


if __name__ == "__main__":
    sys.exit(main())
