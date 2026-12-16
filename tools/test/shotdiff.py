#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""截图比较工具（像素级，不是字节级）。

── 为什么必须有这个模块 ────────────────────────────────────────────
T-969/T-970 反复出现"同一动作有时 0.000 有时 0.99"的诡异结果，
排查很久才发现是**比较方法本身错了**：

  ❌ 旧方法：open(a,'rb').read() != open(b,'rb').read()
     PNG 是 DEFLATE 压缩流。**改动一个像素会改变后续全部压缩字节**，
     于是"有两张图不同"几乎恒成立，diff 稳定给出 0.9x。
     这个数字既不能说明"变化了多少"，也不能说明"变没变"——
     它只说明"文件不同"。用它做判据，等于没有判据。

  ✅ 新方法：解码成 RGB 像素矩阵，逐像素比，算**真正变化的像素占比**。
     静止时 = 0.000（哪怕 PNG 因时间戳不同而字节不同）
     滚动一屏时 = 0.3~0.8（内容确实换了）
     轻微抖动 = 0.001 量级

── 另一个必须排掉的无效样本 ────────────────────────────────────────
程序被强杀后，PrintWindow 仍会返回一张**纯黑**图（2.6KB / 单色）。
两张纯黑图逐像素完全相同 → 0.000 → 被误判成"页面没动"。
所以 valid() 必须能识别它，并让上层报"样本无效"而不是"失败"。
"""
import os


def _load(path):
    from PIL import Image
    return Image.open(path).convert("RGB")


def valid(path, min_bytes=10240):
    """截图是否有效。

    判据用**文件大小**而不是像素内容：实测正常截图 87KB~103KB，
    窗口销毁后的纯黑图只有 2.6KB。阈值 10KB 既有余量，又不需要解码，
    在循环里调用很快。
    """
    try:
        return os.path.getsize(path) > min_bytes
    except OSError:
        return False


def pixel_diff(a, b):
    """两张截图中**真正不同的像素**占比（0.0~1.0）。

    返回 None 表示样本无效（文件缺失/纯黑图），调用方必须把它
    与"0.0 = 完全相同"区分开，否则会把测试台故障记成产品回归。
    """
    if not (os.path.isfile(a) and os.path.isfile(b)):
        return None
    if not (valid(a) and valid(b)):
        return None

    ia, ib = _load(a), _load(b)
    if ia.size != ib.size:
        # 窗口尺寸变了（最大化了/被缩过）——这本身就不是"滚动"能解释的，
        # 报无效比硬算一个数更诚实。
        return None

    # 逐像素比。用 tobytes() 后按块比较，比逐点 getpixel 快两个数量级。
    da, db = ia.tobytes(), ib.tobytes()
    if da == db:
        return 0.0

    # 每像素 3 字节。以 30 为容差（≈12/255 亮度），把抗锯齿/字体微调
    # 造成的抖动过滤掉——它们会让"静止"读出 0.01，从而掩盖真实变化。
    total = len(da) // 3
    changed = 0
    for i in range(0, len(da), 3):
        if abs(da[i] - db[i]) > 30 or abs(da[i + 1] - db[i + 1]) > 30 \
                or abs(da[i + 2] - db[i + 2]) > 30:
            changed += 1
    return changed / total if total else None


def scrolled(a, b, threshold=0.02):
    """页面是否发生了"肉眼可见的滚动"。

    阈值 0.02（2% 像素）的依据：实测滚动一屏 ≈ 0.3~0.8，
    静止抖动 ≈ 0.000~0.005。2% 远离两端，不会被抖动触发，
    也不会漏掉"只滚了一点点"。返回 None = 样本无效。
    """
    d = pixel_diff(a, b)
    if d is None:
        return None
    return d >= threshold


def describe(d):
    if d is None:
        return "invalid"
    if d < 0.005:
        return f"{d:.4f}（静止）"
    if d < 0.15:
        return f"{d:.4f}（微动）"
    return f"{d:.4f}（明显变化）"


if __name__ == "__main__":
    # 自检：拿现有截图跑一遍，证明"静止 = 0.000"成立。
    # 这是 D-87「测试方法本身必须先被验证」要求的步骤。
    #
    # 为什么用 argparse 而不是裸读 sys.argv：位置参数型脚本最容易把
    # `--flag` 当成路径（T-266 实测过三次"调用方以为跑对了"）。
    # argparse 会直接拒掉未知参数，退出码 2。
    import argparse
    import glob

    ap = argparse.ArgumentParser(
        description="像素级截图差分（0.0~1.0）。"
                    "不带参数时扫描 build-ninja/shots 做自检。")
    ap.add_argument("before", nargs="?", help="变化前的截图")
    ap.add_argument("after", nargs="?", help="变化后的截图")
    args = ap.parse_args()

    if args.before and args.after:
        print(f"pixel_diff = {describe(pixel_diff(args.before, args.after))}")
    elif args.before or args.after:
        ap.error("要么同时给两张图，要么都不给（自检模式）")
    else:
        shots = sorted(glob.glob(os.path.join(
            os.path.dirname(__file__), "..", "..", "build-ninja", "shots", "*.png")))
        print(f"shots 目录共 {len(shots)} 张")
        # 找出"字节不同但像素相同"的对，正是旧方法的假象来源
        for i in range(0, min(len(shots), 40), 2):
            if i + 1 >= len(shots):
                break
            a, b = shots[i], shots[i + 1]
            if not (valid(a) and valid(b)):
                continue
            byte_same = open(a, "rb").read() == open(b, "rb").read()
            px = pixel_diff(a, b)
            if px is not None:
                print(f"  {os.path.basename(a)[:28]:30s} vs "
                      f"{os.path.basename(b)[:28]:30s} "
                      f"字节{'相同' if byte_same else '不同'} 像素 {describe(px)}")