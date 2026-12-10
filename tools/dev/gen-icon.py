#!/usr/bin/env python3
"""生成应用图标：从矢量绘制 -> ui/assets/spiritpet.png（512 源图）+ spiritpet.ico（多尺寸）。

为什么不用截图：宠物预览图只有 160x160 且白底，放大做图标会模糊；这里用几何图形
按品牌色（design-tokens.json 的 brandOrange）绘制一只简笔猫头，任何尺寸都清晰。

用法：python tools/dev/gen-icon.py
依赖：Pillow（pip install pillow）
"""
import json
import os
import sys

from PIL import Image, ImageDraw

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
ASSETS = os.path.join(ROOT, "ui", "assets")


def brand_color(key, fallback):
    try:
        with open(os.path.join(ASSETS, "design-tokens.json"), encoding="utf-8") as f:
            return json.load(f)["colors"][key]
    except (OSError, KeyError, ValueError):
        return fallback


def draw_icon(size):
    """在 size x size 透明画布上画猫头图标。所有坐标按 1024 基准缩放。"""
    k = size / 1024.0
    im = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)

    orange = brand_color("brandOrange", "#E8833A")
    white = "#FFFFFF"
    dark = "#3B3F45"
    pink = "#F2A0A0"

    def P(pts):
        return [(x * k, y * k) for x, y in pts]

    # 圆形底衬（白色）：小尺寸下让橙色主体在深浅背景上都有轮廓
    d.ellipse(P([(40, 40), (984, 984)]), fill=white)
    # 外圈橙色描边
    d.ellipse(P([(40, 40), (984, 984)]), outline=orange, width=int(36 * k) or 1)
    # 耳朵（三角形，在头的后面）
    d.polygon(P([(210, 470), (235, 160), (470, 350)]), fill=orange)
    d.polygon(P([(814, 470), (789, 160), (554, 350)]), fill=orange)
    # 耳内侧
    d.polygon(P([(268, 400), (282, 235), (410, 352)]), fill=pink)
    d.polygon(P([(756, 400), (742, 235), (614, 352)]), fill=pink)
    # 头（橙色圆）
    d.ellipse(P([(150, 300), (874, 900)]), fill=orange)
    # 脸颊白色斑（下半脸）
    d.ellipse(P([(330, 560), (694, 880)]), fill=white)
    # 眼睛
    d.ellipse(P([(300, 500), (400, 610)]), fill=dark)
    d.ellipse(P([(624, 500), (724, 610)]), fill=dark)
    # 眼睛高光
    d.ellipse(P([(365, 515), (395, 545)]), fill=white)
    d.ellipse(P([(689, 515), (719, 545)]), fill=white)
    # 鼻子
    d.polygon(P([(472, 640), (552, 640), (512, 700)]), fill=pink)
    # 嘴（两条弧线）
    d.arc(P([(412, 660), (512, 760)]), start=0, end=90, fill=dark, width=int(18 * k) or 1)
    d.arc(P([(512, 660), (612, 760)]), start=90, end=180, fill=dark, width=int(18 * k) or 1)
    # 胡须
    w = max(int(14 * k), 1)
    d.line(P([(60, 590), (300, 620)]), fill=dark, width=w)
    d.line(P([(70, 700), (300, 680)]), fill=dark, width=w)
    d.line(P([(964, 590), (724, 620)]), fill=dark, width=w)
    d.line(P([(954, 700), (724, 680)]), fill=dark, width=w)
    return im


def main():
    sizes = [16, 24, 32, 48, 64, 128, 256]
    base = draw_icon(1024)
    os.makedirs(ASSETS, exist_ok=True)

    png_path = os.path.join(ASSETS, "spiritpet.png")
    base.resize((512, 512), Image.LANCZOS).save(png_path, optimize=True)
    print("写入", png_path)

    ico_path = os.path.join(ASSETS, "spiritpet.ico")
    # Pillow 的 ICO 保存只保留 <= 传入图像尺寸的条目，所以必须用 1024 源图作为主图
    base.save(ico_path, format="ICO", sizes=[(s, s) for s in sizes])
    print("写入", ico_path, "尺寸", sizes)


if __name__ == "__main__":
    sys.exit(main())
