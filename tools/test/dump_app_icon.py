#!/usr/bin/env python3
"""把 exe 内嵌的应用图标（RT_GROUP_ICON "IDI_APPICON"）导成 PNG，供肉眼核对图案。

为什么需要它：**断言只能证明"资源在"，证明不了"图案对不对"。**

`--selftest` 的 E4 只判断 `LoadImageW` 是否非 0，E24 只判断取到的尺寸是否等于
`SM_CXSMICON`。两条全绿的 exe，图标照样可能是一年前的旧图——这一轮就发生了：
用户连报三次"图标还是旧的"，而自测 24/24 全绿、静态门禁 11 项全过。

唯一能定位的方法是：把**这个 exe 里实际的**图标取出来存成 PNG，用眼睛看。
所以不要用 PE 解析去手工读资源目录（这一轮那样做反复出错、还制造过假阴性），
直接让系统 API 回答——它认什么，程序运行时就能拿到什么。

用法：
    python tools/test/dump_app_icon.py                      # 默认 build-ninja，导 16/32/48
    python tools/test/dump_app_icon.py -b build-debug
    python tools/test/dump_app_icon.py -s 16 32 48 256      # 指定尺寸
    python tools/test/dump_app_icon.py -o out/              # 指定输出目录

退出码：0 = 所有尺寸都成功导出；1 = 有尺寸加载失败（图标资源有问题）。
"""
import argparse
import ctypes
import os
import struct
import sys
import zlib
from ctypes import wintypes

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))

IMAGE_ICON = 1
LR_SHARED = 0x8000
LOAD_LIBRARY_AS_DATAFILE = 0x0002
LOAD_LIBRARY_AS_IMAGE_RESOURCE = 0x0020
DI_NORMAL = 0x0003


class BITMAPINFOHEADER(ctypes.Structure):
    _fields_ = [
        ("biSize", wintypes.DWORD),
        ("biWidth", ctypes.c_long),
        ("biHeight", ctypes.c_long),
        ("biPlanes", wintypes.WORD),
        ("biBitCount", wintypes.WORD),
        ("biCompression", wintypes.DWORD),
        ("biSizeImage", wintypes.DWORD),
        ("biXPelsPerMeter", ctypes.c_long),
        ("biYPelsPerMeter", ctypes.c_long),
        ("biClrUsed", wintypes.DWORD),
        ("biClrImportant", wintypes.DWORD),
    ]


def _bind():
    k32 = ctypes.WinDLL("kernel32", use_last_error=True)
    u32 = ctypes.WinDLL("user32", use_last_error=True)
    g32 = ctypes.WinDLL("gdi32", use_last_error=True)

    k32.LoadLibraryExW.argtypes = [wintypes.LPCWSTR, wintypes.HANDLE, wintypes.DWORD]
    k32.LoadLibraryExW.restype = wintypes.HMODULE
    k32.FreeLibrary.argtypes = [wintypes.HMODULE]
    k32.FreeLibrary.restype = wintypes.BOOL

    u32.LoadImageW.argtypes = [
        wintypes.HINSTANCE, wintypes.LPCWSTR, wintypes.UINT,
        ctypes.c_int, ctypes.c_int, wintypes.UINT,
    ]
    u32.LoadImageW.restype = wintypes.HANDLE
    u32.DrawIconEx.argtypes = [
        wintypes.HDC, ctypes.c_int, ctypes.c_int, wintypes.HANDLE,
        ctypes.c_int, ctypes.c_int, wintypes.UINT, wintypes.HANDLE, wintypes.UINT,
    ]
    u32.DrawIconEx.restype = wintypes.BOOL
    u32.DestroyIcon.argtypes = [wintypes.HANDLE]
    u32.DestroyIcon.restype = wintypes.BOOL

    g32.CreateCompatibleDC.argtypes = [wintypes.HDC]
    g32.CreateCompatibleDC.restype = wintypes.HDC
    g32.CreateDIBSection.argtypes = [
        wintypes.HDC, ctypes.c_void_p, wintypes.UINT,
        ctypes.POINTER(ctypes.c_void_p), wintypes.HANDLE, wintypes.DWORD,
    ]
    g32.CreateDIBSection.restype = wintypes.HANDLE
    g32.SelectObject.argtypes = [wintypes.HDC, wintypes.HANDLE]
    g32.SelectObject.restype = wintypes.HANDLE
    g32.DeleteObject.argtypes = [wintypes.HANDLE]
    g32.DeleteObject.restype = wintypes.BOOL
    g32.DeleteDC.argtypes = [wintypes.HDC]
    g32.DeleteDC.restype = wintypes.BOOL
    return k32, u32, g32


def write_png(path, n, bgra):
    """把 BGRA 缓冲区写成 PNG。

    ⚠ 必须做 BGR→RGB 换序。GDI 的 32bpp 位图是 **BGRA**，PNG 要 **RGBA**；
    直接原样写出会得到红蓝互换的图（这一轮就因此把青紫猫头看成黄红，差点误判成图标错了）。
    """
    out = bytearray(n * n * 4)
    for i in range(n * n):
        b, g, r, _a = bgra[i * 4:i * 4 + 4]
        out[i * 4:i * 4 + 4] = bytes((r, g, b, 255))

    raw = b"".join(b"\x00" + bytes(out[y * n * 4:(y + 1) * n * 4]) for y in range(n))

    def chunk(tag, data):
        body = tag + data
        return (struct.pack(">I", len(data)) + body
                + struct.pack(">I", zlib.crc32(body) & 0xFFFFFFFF))

    png = (b"\x89PNG\r\n\x1a\n"
           + chunk(b"IHDR", struct.pack(">IIBBBBB", n, n, 8, 6, 0, 0, 0))
           + chunk(b"IDAT", zlib.compress(raw, 9))
           + chunk(b"IEND", b""))
    with open(path, "wb") as f:
        f.write(png)


def draw_to_png(u32, g32, hicon, path, n):
    screen = g32.CreateCompatibleDC(None)
    if not screen:
        raise OSError("CreateCompatibleDC 失败")
    mem = g32.CreateCompatibleDC(screen)
    bmi = BITMAPINFOHEADER()
    bmi.biSize = ctypes.sizeof(BITMAPINFOHEADER)
    bmi.biWidth = n
    bmi.biHeight = -n          # 负值 = 自上而下，省掉翻转
    bmi.biPlanes = 1
    bmi.biBitCount = 32
    bmi.biCompression = 0      # BI_RGB
    bits = ctypes.c_void_p()
    hbmp = g32.CreateDIBSection(mem, ctypes.byref(bmi), 0,
                                ctypes.byref(bits), None, 0)
    if not hbmp:
        raise OSError("CreateDIBSection 失败")
    old = g32.SelectObject(mem, hbmp)
    try:
        if not u32.DrawIconEx(mem, 0, 0, hicon, n, n, 0, None, DI_NORMAL):
            raise OSError("DrawIconEx 失败")
        write_png(path, n, bytearray(ctypes.string_at(bits, n * n * 4)))
    finally:
        g32.SelectObject(mem, old)
        g32.DeleteObject(hbmp)
        g32.DeleteDC(mem)
        g32.DeleteDC(screen)


def main():
    ap = argparse.ArgumentParser(description="导出 exe 内嵌应用图标为 PNG，供肉眼核对")
    ap.add_argument("-b", "--build-dir", default="build-ninja",
                    help="构建目录（默认 build-ninja）")
    ap.add_argument("-e", "--exe", default=None, help="直接指定 exe 路径，覆盖 -b")
    ap.add_argument("-s", "--sizes", nargs="+", type=int, default=[16, 32, 48],
                    help="要导出的尺寸（默认 16 32 48）")
    ap.add_argument("-o", "--out", default=".icon-dump", help="输出目录")
    ap.add_argument("-n", "--name", default="IDI_APPICON", help="RT_GROUP_ICON 名称")
    args = ap.parse_args()

    exe = args.exe or os.path.join(ROOT, args.build_dir, "bin", "DeskMate.exe")
    if not os.path.isfile(exe):
        print("❌ exe 不存在：%s" % exe, file=sys.stderr)
        return 2

    outdir = args.out if os.path.isabs(args.out) else os.path.join(ROOT, args.out)
    os.makedirs(outdir, exist_ok=True)

    k32, u32, g32 = _bind()

    # ⚠ 必须 LOAD_LIBRARY_AS_DATAFILE：要的是"读它的资源"，不是"运行它"。
    #   直接 LoadLibrary 会执行 DllMain（exe 也会），在这里是多余且危险的行为。
    hmod = k32.LoadLibraryExW(
        exe, None, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE)
    if not hmod:
        print("❌ 加载 exe 资源失败，err=%d" % ctypes.get_last_error(), file=sys.stderr)
        return 2

    print("exe : %s" % exe)
    print("out : %s" % outdir)
    print("name: %s" % args.name)
    print("-" * 56)

    failed = []
    try:
        for n in args.sizes:
            hicon = u32.LoadImageW(hmod, args.name, IMAGE_ICON, n, n, LR_SHARED)
            if not hicon:
                # 名称找不到时，第二参数按字符串处理必然失败；这里给出可执行的提示，
                # 而不是只说"失败"——历史上这个 err 是 1812（ERROR_RESOURCE_NAME_NOT_FOUND）。
                err = ctypes.get_last_error()
                print("❌ %3dpx  加载失败 err=%d" % (n, err))
                print("     若 err=1812：RT_GROUP_ICON 里没有名为 %r 的条目。"
                      % args.name)
                print("     检查 ui/assets/app.rc 是否写了 `%s ICON \"deskmate.ico\"`，"
                      % args.name)
                print("     以及是否漏了重编 rc（见 docs/dev/ICONS.md §四点五 的三个坑）。")
                failed.append(n)
                continue
            dst = os.path.join(outdir, "appicon_%d.png" % n)
            try:
                draw_to_png(u32, g32, hicon, dst, n)
                print("✅ %3dpx  %s" % (n, dst))
            except OSError as e:
                print("❌ %3dpx  导出失败：%s" % (n, e))
                failed.append(n)
            finally:
                u32.DestroyIcon(hicon)
    finally:
        k32.FreeLibrary(hmod)

    print("-" * 56)
    if failed:
        print("❌ %d 个尺寸未导出：%s" % (len(failed), failed))
        return 1
    print("✅ 全部导出。**请打开 PNG 用眼睛确认图案**——本脚本不判断图案对错。")
    print("   若图案是旧的：先确认 ninja 规则里 app.rc.res 依赖 deskmate.ico，")
    print("   再清 Explorer 图标缓存（iconcache_*.db + 重启 explorer）。")
    return 0


if __name__ == "__main__":
    sys.exit(main())