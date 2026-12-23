#!/usr/bin/env python3
"""校验应用图标资源（ui/assets/deskmate.ico）的完整性。

## 这个脚本的历史：为什么从「生成」改成「校验」

原名 `gen-icon.py`，作用是用几何图形按品牌色画一只简笔猫头，产出
`ui/assets/deskmate.png`（512 源图）+ `deskmate.ico`（7 档）。
2026-12-15 品牌图标由外部重新设计（渐变紫蓝猫头 + 圆角深色底），
成品比脚本画的几何图精细得多，`deskmate.ico` 因此换成了设计稿。

**为什么不直接删掉脚本**：`ui/assets/app.rc` 的注释写着
「由 tools/dev/gen-icon.py 生成，不要手工替换」。换图标之后那句注释会误导人——
下一个人看到图标不对，很可能真去跑这个脚本，于是把设计稿覆盖成几何简笔图，
而且**不会有任何报错**（脚本本来「就该」产出图标）。删掉脚本则让注释里的
命令变成死链接，后续没人知道图标该从哪来。

所以保留文件名、改掉职责：现在跑它不写任何文件，只检查现有 ico 是否合规，
并打印图标从哪来。「误跑导致覆盖」这条路径由此彻底消失。

用法：python tools/dev/gen-icon.py
依赖：仅标准库（不再需要 Pillow）
"""
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "lib"))
from repokit import ROOT
ASSETS = os.path.join(ROOT, "ui", "assets")
ICO = os.path.join(ASSETS, "deskmate.ico")

# Windows 各场景实际会取的尺寸档。缺档不是致命错（系统会拿最近的一档缩放），
# 但托盘 16/20、任务栏 24/32、桌面 48、资源管理器大图 256 是每天都看得到的，
# 缺了必然糊，按 FAIL 处理。
REQUIRED = [16, 20, 24, 32, 48, 256]

# 各场景分别取哪一档，仅用于打印说明；改图标时能一眼看出哪些档最要紧。
SCENES = [
    (16, "系统托盘 100%"),
    (20, "系统托盘 125%"),
    (24, "系统托盘 150% / 任务栏 100%"),
    (32, "任务栏 133% / Alt+Tab"),
    (48, "桌面中图标 / 开始菜单"),
    (256, "资源管理器超大图标"),
]


def read_ico_entries(path):
    """解析 ICO 目录，返回 [(宽, 高, bpp, 字节数)]。宽高为 0 表示 256。"""
    with open(path, "rb") as f:
        data = f.read()
    if len(data) < 6:
        raise ValueError("文件太小，不是 ICO")
    reserved, kind, count = struct.unpack("<HHH", data[:6])
    if reserved != 0 or kind != 1:
        raise ValueError(f"不是 ICO 格式（reserved={reserved}, type={kind}）")
    entries = []
    for i in range(count):
        off = 6 + i * 16
        if off + 16 > len(data):
            raise ValueError(f"目录项 {i} 越界，文件可能被截断")
        w, h, _cc, _res, _planes, bpp, size, _offset = struct.unpack(
            "<BBBBHHII", data[off:off + 16]
        )
        entries.append((w or 256, h or 256, bpp, size))
    return entries


def main():
    if not os.path.isfile(ICO):
        print(f"❌ 找不到 {ICO}")
        print("   图标资源缺失 → exe 会退回系统默认白方块（托盘与任务栏都是）")
        return 1

    try:
        entries = read_ico_entries(ICO)
    except (OSError, ValueError) as exc:
        print(f"❌ 无法解析 {ICO}：{exc}")
        return 1

    have = sorted({w for w, _h, _bpp, _size in entries})
    print(f"图标：{os.path.relpath(ICO, ROOT)}")
    print(f"  共 {len(entries)} 个尺寸档：{have}")
    for w, h, bpp, size in sorted(entries):
        print(f"    {w:>3}x{h:<3} {bpp}bpp {size:>7}B")

    print("  各场景取档：")
    for size, scene in SCENES:
        pick = min(have, key=lambda s: abs(s - size)) if have else 0
        exact = "精确" if pick == size else f"取 {pick}px 缩放"
        print(f"    {size:>3}px {scene:<26} {exact}")

    bad = [s for s in REQUIRED if s not in have]
    if bad:
        print(f"❌ 缺少必需尺寸档：{bad}")
        print("   那些场景会拿相邻档缩放，边缘发糊。请补齐后重试。")
        return 1

    non_32bpp = [(w, bpp) for w, _h, bpp, _s in entries if bpp != 32]
    if non_32bpp:
        print(f"⚠ 非 32bpp 的档位（半透明会丢失）：{non_32bpp}")

    print()
    print("✅ 图标资源完整")
    print()
    print("图标来源：外部设计稿（渐变紫蓝猫头 + 圆角深色底），2026-12-15 起。")
    print("  原始分档 PNG 在仓库外（桌面 DeskMate-图标/App主图标/，含 16~256 共 12 档）。")
    print("  入库的只有合并好的 deskmate.ico；要换图标就替换这个文件，")
    print("  再用本脚本校验档位齐全——**本脚本不会再生成或覆盖任何文件**。")
    return 0


if __name__ == "__main__":
    sys.exit(main())