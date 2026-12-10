#!/usr/bin/env python3
"""灵宠（Spirit Pet）E2E 黑盒自动化测试。

目标（铁律 11：测试自动化，零人工测试）：把 DELIVERY.md 中所有"人工确认"项
变成可重复执行的脚本断言。用户只负责体验，不承担测试劳动。

被测对象：build-ninja/bin/SpiritPet.exe（Release 构建）
驱动方式：本地命名管道命令通道（SingleInstanceGuard 命令协议）+ Win32 API（ctypes）

用法（在项目根目录）：
    python tools/test/e2e_test.py                  # 全部用例
    python tools/test/e2e_test.py --exe <path>     # 指定 exe
    python tools/test/e2e_test.py --only drag,clickthrough,fullscreen
    python tools/test/e2e_test.py --keep-running   # 测完不退出宠物（便于人工体验）

退出码：0 = 全部 PASS；1 = 有 FAIL；2 = 有 SKIP（被环境拦截，非产品缺陷）。
       每条用例的结果与证据都打印到 stdout，并写入 e2e-report.json。

覆盖的 DELIVERY.md 条目：
    B1 置顶         B2 任务栏隐藏     B3 拖动+位置持久化   C1 点击互动
    C2 右键菜单     C4 鼠标穿透       C5 全屏自动隐藏      G3 单实例
    H1 内存         H2 CPU            H3 冷启动时间        C3 退出码
    I4 凭据跨进程持久化（Python 写入 Credential Manager → 宠物进程读回）
    I5 待办跨进程持久化（Python 经管道添加 → 文件落盘 + todo-list 可查 → 删除生效）
"""
import argparse
import ctypes
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
from ctypes import wintypes

PIPE_NAME = r"\\.\pipe\SpiritPet-pet3d"
CRED_TYPE_GENERIC = 1
CRED_PERSIST_LOCAL_MACHINE = 2


class _CREDENTIALW(ctypes.Structure):
    """wincred.h CREDENTIALW（仅填本测试用得到的字段，其余置零）"""
    _fields_ = [
        ("Flags", ctypes.c_ulong),
        ("Type", ctypes.c_ulong),
        ("TargetName", wintypes.LPWSTR),
        ("Comment", wintypes.LPWSTR),
        ("LastWritten", wintypes.FILETIME),
        ("CredentialBlobSize", ctypes.c_ulong),
        ("CredentialBlob", ctypes.POINTER(ctypes.c_ubyte)),
        ("Persist", ctypes.c_ulong),
        ("AttributeCount", ctypes.c_ulong),
        ("Attributes", ctypes.c_void_p),
        ("TargetAlias", wintypes.LPWSTR),
        ("UserName", wintypes.LPWSTR),
    ]


advapi32 = ctypes.windll.advapi32
advapi32.CredWriteW.argtypes = [ctypes.POINTER(_CREDENTIALW), ctypes.c_ulong]
advapi32.CredWriteW.restype = wintypes.BOOL
advapi32.CredDeleteW.argtypes = [wintypes.LPCWSTR, ctypes.c_ulong, ctypes.c_ulong]
advapi32.CredDeleteW.restype = wintypes.BOOL
GWL_EXSTYLE = -20
WS_EX_TOPMOST = 0x00000008
WS_EX_TOOLWINDOW = 0x00000080
WS_EX_TRANSPARENT = 0x00000020
WS_EX_LAYERED = 0x00080000
SW_HIDE = 0
SW_SHOW = 5
INPUT_MOUSE = 0
MOUSEEVENTF_LEFTDOWN = 0x0002
MOUSEEVENTF_LEFTUP = 0x0004
MOUSEEVENTF_RIGHTDOWN = 0x0008
MOUSEEVENTF_RIGHTUP = 0x0010
MOUSEEVENTF_MOVE = 0x0001
SM_XVIRTUALSCREEN = 76
SM_YVIRTUALSCREEN = 77
SM_CXVIRTUALSCREEN = 78
SM_CYVIRTUALSCREEN = 79

user32 = ctypes.windll.user32
kernel32 = ctypes.windll.kernel32
psapi = ctypes.windll.psapi

# 让 64 位句柄正确传递（ctypes 默认 c_int 会截断 HWND）
user32.GetWindowLongPtrW.restype = ctypes.c_ssize_t
user32.GetWindowLongPtrW.argtypes = [wintypes.HWND, ctypes.c_int]
user32.SetWindowLongPtrW.restype = ctypes.c_ssize_t
user32.SetWindowLongPtrW.argtypes = [wintypes.HWND, ctypes.c_int, ctypes.c_ssize_t]
user32.GetForegroundWindow.restype = wintypes.HWND
user32.IsWindowVisible.argtypes = [wintypes.HWND]
user32.GetWindowRect.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.RECT)]
user32.SetForegroundWindow.argtypes = [wintypes.HWND]
user32.ShowWindow.argtypes = [wintypes.HWND, ctypes.c_int]
user32.GetSystemMetrics.restype = ctypes.c_int
user32.EnumWindows.argtypes = [ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM), wintypes.LPARAM]
user32.GetWindowThreadProcessId.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]
user32.GetClassNameW.argtypes = [wintypes.HWND, wintypes.LPWSTR, ctypes.c_int]


class LONG(ctypes.Structure):
    _fields_ = [("X", ctypes.c_long), ("Y", ctypes.c_long)]


class MOUSEINPUT(ctypes.Structure):
    _fields_ = [("dx", ctypes.c_long), ("dy", ctypes.c_long), ("mouseData", wintypes.DWORD),
                ("dwFlags", wintypes.DWORD), ("time", wintypes.DWORD), ("dwExtraInfo", ctypes.POINTER(wintypes.ULONG))]


class INPUT(ctypes.Structure):
    class _U(ctypes.Union):
        _fields_ = [("mi", MOUSEINPUT)]
    _anonymous_ = ("u",)
    _fields_ = [("type", wintypes.DWORD), ("u", _U)]


def send_mouse(flags, dx=0, dy=0):
    inp = INPUT()
    inp.type = INPUT_MOUSE
    inp.mi = MOUSEINPUT(dx, dy, 0, flags, 0, None)
    n = user32.SendInput(1, ctypes.byref(inp), ctypes.sizeof(INPUT))
    return n == 1


def click_at(x, y, right=False):
    """真实鼠标点击（SendInput）。返回 SendInput 是否被系统接受。"""
    user32.SetCursorPos(x, y)
    time.sleep(0.05)
    down, up = (MOUSEEVENTF_RIGHTDOWN, MOUSEEVENTF_RIGHTUP) if right else (MOUSEEVENTF_LEFTDOWN, MOUSEEVENTF_LEFTUP)
    ok1 = send_mouse(down)
    time.sleep(0.05)
    ok2 = send_mouse(up)
    return ok1 and ok2


def drag(x1, y1, x2, y2, steps=12):
    """真实鼠标按住拖动。返回 SendInput 是否被系统接受。"""
    user32.SetCursorPos(x1, y1)
    time.sleep(0.05)
    if not send_mouse(MOUSEEVENTF_LEFTDOWN):
        return False
    time.sleep(0.1)
    for i in range(1, steps + 1):
        nx = x1 + (x2 - x1) * i // steps
        ny = y1 + (y2 - y1) * i // steps
        user32.SetCursorPos(nx, ny)
        send_mouse(MOUSEEVENTF_MOVE)
        time.sleep(0.02)
    time.sleep(0.1)
    send_mouse(MOUSEEVENTF_LEFTUP)
    return True


def window_exstyle(hwnd):
    return user32.GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & 0xFFFFFFFF


def find_hwnd_by_pid(pid):
    """枚举顶层窗口，返回属于 pid 且可见的第一个窗口。"""
    found = []

    @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    def cb(hwnd, _):
        wpid = wintypes.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(wpid))
        if wpid.value == pid and user32.IsWindowVisible(hwnd):
            found.append(hwnd)
        return True

    user32.EnumWindows(cb, 0)
    return found[0] if found else None


def count_popup_windows(pid):
    """统计属于 pid 的 #32768（系统弹出菜单）顶层窗口数量。"""
    n = [0]

    @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    def cb(hwnd, _):
        wpid = wintypes.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(wpid))
        if wpid.value == pid:
            buf = ctypes.create_unicode_buffer(64)
            user32.GetClassNameW(hwnd, buf, 64)
            if buf.value == "#32768":
                n[0] += 1
        return True

    user32.EnumWindows(cb, 0)
    return n[0]


def ipc(cmd, timeout=3.0):
    """向运行中的宠物发送一行命令，读取一行 JSON 响应。"""
    # 优先用 ctypes（零第三方依赖）；pywin32 仅作兜底。
    # 旧版优先走 pywin32 且调用不存在的 win32file.CreateFileR（正确名是 CreateFile），
    # 装了 pywin32 的机器上所有依赖命令通道的用例会全部 FAIL（H3 冷启动等）。
    try:
        return _ipc_ctypes(cmd, timeout)
    except RuntimeError:
        if _has_pywin32():
            try:
                return _ipc_pywin32(cmd, timeout)
            except Exception:  # noqa: BLE001 - 兜底也失败时抛回 ctypes 的原始错误
                pass
        raise


def _has_pywin32():
    try:
        import win32file  # type: ignore
        import win32pipe  # noqa: F401 - 仅探测是否安装
        return True
    except ImportError:
        return False


def _ipc_pywin32(cmd, timeout):
    import win32file  # type: ignore

    handle = win32file.CreateFile(
        PIPE_NAME, win32file.GENERIC_READ | win32file.GENERIC_WRITE,
        0, None, win32file.OPEN_EXISTING, 0, None)
    try:
        win32file.WriteFile(handle, (cmd + "\n").encode("utf-8"))
        data = b""
        deadline = time.time() + timeout
        while time.time() < deadline and b"\n" not in data:
            _, chunk = win32file.ReadFile(handle, 4096)
            data += chunk
    finally:
        handle.close()
    return json.loads(data.decode("utf-8").strip().splitlines()[0])


def _ipc_ctypes(cmd, timeout):
    GENERIC_READ, GENERIC_WRITE, OPEN_EXISTING = 0x80000000, 0x40000000, 3
    handle = kernel32.CreateFileW(PIPE_NAME, GENERIC_READ | GENERIC_WRITE, 0, None, OPEN_EXISTING, 0, None)
    if handle == wintypes.HANDLE(-1).value:
        raise RuntimeError("open pipe failed: %d" % kernel32.GetLastError())
    try:
        written = wintypes.DWORD(0)
        payload = (cmd + "\n").encode("utf-8")
        kernel32.WriteFile(handle, payload, len(payload), ctypes.byref(written), None)
        data = b""
        deadline = time.time() + timeout
        while time.time() < deadline and b"\n" not in data:
            buf = ctypes.create_string_buffer(4096)
            got = wintypes.DWORD(0)
            if not kernel32.ReadFile(handle, buf, 4096, ctypes.byref(got), None):
                break
            data += buf.raw[: got.value]
    finally:
        kernel32.CloseHandle(handle)
    if not data.strip():
        raise RuntimeError("empty response from pipe")
    return json.loads(data.decode("utf-8").strip().splitlines()[0])


def wait_status(timeout=10.0):
    """等待命令通道就绪并返回 status 响应。"""
    deadline = time.time() + timeout
    last = None
    while time.time() < deadline:
        try:
            r = ipc("status")
            if r.get("ok"):
                return r
        except Exception as e:  # noqa: BLE001
            last = e
        time.sleep(0.15)
    raise RuntimeError("status not ready: %s" % last)


def process_metrics(pid):
    """返回 (working_set_bytes, cpu_seconds)。"""
    PROCESS_QUERY_INFORMATION, PROCESS_VM_READ = 0x0400, 0x0010
    h = kernel32.OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, False, pid)
    if not h:
        return None, None
    try:
        class PMC(ctypes.Structure):
            _fields_ = [("cb", wintypes.DWORD), ("PageFaultCount", wintypes.DWORD),
                        ("PeakWorkingSetSize", ctypes.c_size_t), ("WorkingSetSize", ctypes.c_size_t),
                        ("QuotaPeakPagedPoolUsage", ctypes.c_size_t), ("QuotaPagedPoolUsage", ctypes.c_size_t),
                        ("QuotaPeakNonPagedPoolUsage", ctypes.c_size_t), ("QuotaNonPagedPoolUsage", ctypes.c_size_t),
                        ("PagefileUsage", ctypes.c_size_t), ("PeakPagefileUsage", ctypes.c_size_t)]
        pmc = PMC()
        pmc.cb = ctypes.sizeof(PMC)
        psapi.GetProcessMemoryInfo.argtypes = [wintypes.HANDLE, ctypes.POINTER(PMC), wintypes.DWORD]
        mem = pmc.WorkingSetSize if psapi.GetProcessMemoryInfo(h, ctypes.byref(pmc), pmc.cb) else None
        c, e, kt, ut = wintypes.FILETIME(), wintypes.FILETIME(), wintypes.FILETIME(), wintypes.FILETIME()
        cpu = None
        if kernel32.GetProcessTimes(h, ctypes.byref(c), ctypes.byref(e), ctypes.byref(kt), ctypes.byref(ut)):
            cpu = ((kt.dwHighDateTime << 32 | kt.dwLowDateTime) + (ut.dwHighDateTime << 32 | ut.dwLowDateTime)) / 1e7
        return mem, cpu
    finally:
        kernel32.CloseHandle(h)


class Report:
    def __init__(self):
        self.rows = []
        self.skipped = False

    def add(self, tid, title, ok, evidence, skipped=False):
        status = "SKIP" if skipped else ("PASS" if ok else "FAIL")
        if skipped:
            self.skipped = True
        self.rows.append({"id": tid, "title": title, "status": status, "evidence": evidence})
        print(f"[{status:4}] {tid:5} {title:32} {evidence}")

    def failed(self):
        return any(r["status"] == "FAIL" for r in self.rows)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", default=os.path.join("build-ninja", "bin", "SpiritPet.exe"))
    ap.add_argument("--only", default="", help="逗号分隔的用例 id 子集")
    ap.add_argument("--keep-running", action="store_true")
    ap.add_argument("--report", default="e2e-report.json")
    ap.add_argument("--state", default=os.path.join(os.path.expanduser("~"), ".workbuddy", "pet3d-state.json"))
    args = ap.parse_args()

    exe = os.path.abspath(args.exe)
    if not os.path.exists(exe):
        print("exe not found:", exe)
        return 1
    only = {s.strip() for s in args.only.split(",") if s.strip()}
    rep = Report()
    tmp = tempfile.mkdtemp(prefix="sp-e2e-")

    def want(tid):
        return not only or tid in only

    # 先确保没有残留实例
    try:
        ipc("quit")
        time.sleep(1.0)
    except Exception:  # noqa: BLE001
        pass

    # 备份用户设置，测试结束后恢复（铁律 6：保护用户数据）
    backup = None
    if os.path.exists(args.state):
        with open(args.state, "rb") as f:
            backup = f.read()

    # ---- H3 冷启动时间 ----
    t0 = time.time()
    proc = subprocess.Popen([exe], cwd=os.path.dirname(exe))
    try:
        st = wait_status(15.0)
        startup = time.time() - t0
    except Exception as e:  # noqa: BLE001
        rep.add("H3", "冷启动", False, f"命令通道未就绪: {e}")
        proc.kill()
        return 1
    rep.add("H3", "冷启动时间", startup <= 3.0, f"{startup:.2f}s（标准 ≤3s）")

    # ---- I4 凭据跨进程持久化（T-103）----
    # 本脚本（进程 A）用 Credential Manager 写入；宠物进程（B）通过 cred-probe 读回。
    # 证明凭据落在操作系统而非进程内存，且不以明文出现在任何文件中。
    if want("I4"):
        key = "e2e/cross-process"
        secret = "e2e-token-" + str(int(time.time()))
        target = "SpiritPet/" + key
        blob = secret.encode("utf-8")
        cred = _CREDENTIALW()
        cred.Type = CRED_TYPE_GENERIC
        cred.TargetName = target
        cred.CredentialBlobSize = len(blob)
        cred.CredentialBlob = ctypes.cast(ctypes.create_string_buffer(blob, len(blob)), ctypes.POINTER(ctypes.c_ubyte))
        cred.Persist = CRED_PERSIST_LOCAL_MACHINE
        cred.UserName = "e2e_test.py"
        advapi32.CredDeleteW(target, CRED_TYPE_GENERIC, 0)  # 清掉上次残留
        wrote = bool(advapi32.CredWriteW(ctypes.byref(cred), 0))
        try:
            r = ipc("cred-probe " + key)
            ok = wrote and r.get("exists") is True and r.get("length") == len(secret)
            detail = f"写入={wrote} 宠物读到存在={r.get('exists')} 长度={r.get('length')}/{len(secret)}"
            rep.add("I4", "凭据跨进程持久化", ok, detail)
            # 验收标准 3：凭据不出现在用户状态文件中
            state_txt = ""
            if os.path.exists(args.state):
                with open(args.state, "r", encoding="utf-8", errors="ignore") as f:
                    state_txt = f.read()
            rep.add("I4", "凭据不落明文文件", secret not in state_txt, "state.json 不含 token 明文" if secret not in state_txt else "state.json 泄露 token")
        finally:
            advapi32.CredDeleteW(target, CRED_TYPE_GENERIC, 0)

    # ---- I5 待办跨进程持久化（T-204 / REQ-204 验收标准 3）----
    # 本脚本（进程 A）经命令管道向宠物进程添加一条 1 小时后到期的待办；
    # 验证：① 持久化文件落盘且含该条目；② todo-list 可查回；③ 清理后文件不再含该条目。
    if want("I5"):
        todo_file = os.path.join(os.path.expanduser("~"), ".workbuddy", "pet-todos.json")
        title = "E2E 跨进程待办-" + str(int(time.time()))
        r = ipc("todo-add " + title + " | +3600000")
        tid = r.get("id", "")
        listed = ipc("todo-list")
        listed_titles = [t.get("title") for t in listed.get("todos", [])]
        on_disk = False
        if os.path.exists(todo_file):
            with open(todo_file, "r", encoding="utf-8", errors="ignore") as f:
                on_disk = title in f.read()
        ok = bool(tid) and title in listed_titles and on_disk
        detail = f"id={tid or '无'} 列表含={title in listed_titles} 文件含={on_disk}"
        rep.add("I5", "待办跨进程持久化", ok, detail)
        # 清理并验证删除生效
        rm = ipc("todo-remove " + tid) if tid else {}
        still_there = False
        if os.path.exists(todo_file):
            with open(todo_file, "r", encoding="utf-8", errors="ignore") as f:
                still_there = title in f.read()
        rep.add("I5", "待办删除后不再持久化", bool(rm.get("removed")) and not still_there,
                f"removed={rm.get('removed')} 文件仍含={still_there}")

    pid = proc.pid
    status = st["status"]
    hwnd = status["window"].get("hwnd")
    hwnd = wintypes.HWND(hwnd) if hwnd else find_hwnd_by_pid(pid)

    # ---- G3 单实例 ----
    if want("G3"):
        second = subprocess.run([exe], cwd=os.path.dirname(exe), capture_output=True, timeout=10)
        time.sleep(0.5)
        alive = proc.poll() is None
        rep.add("G3", "单实例（二次启动激活旧实例）", alive and second.returncode == 0,
                f"主实例存活={alive} 二次启动退出码={second.returncode}")

    # ---- B1 置顶 / B2 任务栏隐藏 ----
    if hwnd:
        ex = window_exstyle(hwnd)
        if want("B1"):
            rep.add("B1", "桌面悬浮置顶", bool(ex & WS_EX_TOPMOST), f"WS_EX_TOPMOST={'是' if ex & WS_EX_TOPMOST else '否'}")
        if want("B2"):
            rep.add("B2", "任务栏隐藏", bool(ex & WS_EX_TOOLWINDOW), f"WS_EX_TOOLWINDOW={'是' if ex & WS_EX_TOOLWINDOW else '否'}")
    else:
        rep.add("B1", "桌面悬浮置顶", False, "未找到宠物窗口句柄")
        rep.add("B2", "任务栏隐藏", False, "未找到宠物窗口句柄")

    # ---- B3 拖动 + 位置持久化 ----
    if want("B3"):
        g = status["window"]["geometry"]
        cx, cy = g["x"] + g["width"] // 2, g["y"] + g["height"] // 2
        tx, ty = cx + 120, cy + 80
        injected = drag(cx, cy, tx, ty)
        time.sleep(0.6)
        s2 = ipc("status")["status"]["window"]["geometry"]
        moved = abs(s2["x"] - g["x"]) > 40 or abs(s2["y"] - g["y"]) > 40
        if not injected:
            rep.add("B3", "拖动+位置持久化", False, "SendInput 被拒绝", skipped=True)
        elif not moved:
            rep.add("B3", "拖动+位置持久化", False, f"位置未变化: {g} -> {s2}")
        else:
            saved = json.load(open(args.state, encoding="utf-8")) if os.path.exists(args.state) else {}
            pos = saved.get("petPosition", {})
            persisted = "x" in pos and (abs(pos["x"] - s2["x"]) <= 5 and abs(pos["y"] - s2["y"]) <= 5)
            rep.add("B3", "拖动+位置持久化", persisted, f"位置 {g['x']},{g['y']} -> {s2['x']},{s2['y']}；已写盘={persisted}")

    # ---- C1 点击互动 ----
    if want("C1"):
        s = ipc("status")["status"]
        g = s["window"]["geometry"]
        before = s["state"]["overlayMood"]
        cx, cy = g["x"] + g["width"] // 2, g["y"] + g["height"] // 2
        injected = click_at(cx, cy)
        time.sleep(0.4)
        after = ipc("status")["status"]["state"]["overlayMood"]
        if not injected:
            rep.add("C1", "点击互动", False, "SendInput 被拒绝", skipped=True)
        else:
            rep.add("C1", "点击互动", after == "happy", f"overlayMood: {before or 'none'} -> {after or 'none'}（期望 happy）")

    # ---- C2 右键菜单 ----
    if want("C2"):
        s = ipc("status")["status"]
        g = s["window"]["geometry"]
        cx, cy = g["x"] + g["width"] // 2, g["y"] + g["height"] // 2
        injected = click_at(cx, cy, right=True)
        time.sleep(0.7)
        n = count_popup_windows(pid)
        if not injected:
            rep.add("C2", "右键菜单", False, "SendInput 被拒绝", skipped=True)
        else:
            rep.add("C2", "右键菜单弹出", n >= 1, f"EnumWindows 发现 #32768 弹出菜单窗口 {n} 个")
        send_mouse(0x0004)  # 左键抬起，关闭菜单（若打开）
        user32.keybd_event(0x1B, 0, 0, 0); user32.keybd_event(0x1B, 0, 2, 0)  # ESC

    # ---- C4 鼠标穿透样式（勿扰模式已从 UI 移除，T-910；本用例验证底层窗口样式切换仍可用）----
    if want("C4"):
        r = ipc("set-clickthrough 1")
        time.sleep(0.3)
        ex = window_exstyle(hwnd) if hwnd else 0
        on_ok = bool(r.get("clickThrough")) and bool(ex & WS_EX_TRANSPARENT) and bool(ex & WS_EX_LAYERED)
        r0 = ipc("set-clickthrough 0")
        time.sleep(0.3)
        ex0 = window_exstyle(hwnd) if hwnd else 0
        off_ok = (not r0.get("clickThrough")) and not (ex0 & WS_EX_TRANSPARENT)
        rep.add("C4", "鼠标穿透样式切换（仅测试通道）", on_ok and off_ok,
                f"开: clickThrough={r.get('clickThrough')} WS_EX_TRANSPARENT={bool(ex & WS_EX_TRANSPARENT)}；关: WS_EX_TRANSPARENT={bool(ex0 & WS_EX_TRANSPARENT)}")

    # ---- C5 全屏自动隐藏 ----
    if want("C5"):
        import tkinter as tk
        root = tk.Tk()
        root.attributes("-topmost", True)
        root.geometry(f"{user32.GetSystemMetrics(SM_CXVIRTUALSCREEN)}x{user32.GetSystemMetrics(SM_CYVIRTUALSCREEN)}+0+0")
        root.overrideredirect(True)
        root.configure(bg="black")
        root.after(6000, root.destroy)
        root.update()
        user32.SetForegroundWindow(wintypes.HWND(root.winfo_id()))
        hidden = False
        detected = False
        for _ in range(14):  # FullscreenDetector 轮询 2s，最多等 ~5.6s
            time.sleep(0.4)
            s = ipc("status")["status"]
            hidden = not s["window"]["visible"]
            detected = s.get("fullscreenDetected", False)
            if hidden:
                break
        root.destroy()
        time.sleep(2.8)  # 等待检测器再次轮询
        s = ipc("status")["status"]
        restored = s["window"]["visible"] and not s.get("fullscreenDetected", False)
        rep.add("C5", "全屏自动隐藏/退出恢复", hidden and restored,
                f"全屏时 visible={not hidden}（期望 False）detected={detected}；退出后 visible={s['window']['visible']}（期望 True）")

    # ---- H1 内存 / H2 CPU ----
    if want("H1") or want("H2"):
        m0, c0 = process_metrics(pid)
        time.sleep(5.0)
        m1, c1 = process_metrics(pid)
        if want("H1"):
            mb = (m1 or 0) / 1024 / 1024
            rep.add("H1", "空闲内存占用", mb <= 300, f"{mb:.1f} MB（标准 ≤300 MB）")
        if want("H2"):
            pct = ((c1 or 0) - (c0 or 0)) / 5.0 * 100.0
            rep.add("H2", "空闲 CPU 占用", pct <= 5.0, f"{pct:.1f}%（标准 ≤5%，单核口径）")

    # ---- C3 退出 ----
    if want("C3"):
        r = ipc("quit")
        try:
            code = proc.wait(timeout=8)
        except subprocess.TimeoutExpired:
            code = "timeout"
            proc.kill()
        rep.add("C3", "退出（命令通道 quit）", code == 0, f"退出码={code}（期望 0）")
    elif not args.keep_running:
        try:
            ipc("quit")
            proc.wait(timeout=5)
        except Exception:  # noqa: BLE001
            proc.kill()

    # 恢复用户设置
    if backup is not None:
        with open(args.state, "wb") as f:
            f.write(backup)
    shutil.rmtree(tmp, ignore_errors=True)

    with open(args.report, "w", encoding="utf-8") as f:
        json.dump({"rows": rep.rows, "summary": {
            "pass": sum(r["status"] == "PASS" for r in rep.rows),
            "fail": sum(r["status"] == "FAIL" for r in rep.rows),
            "skip": sum(r["status"] == "SKIP" for r in rep.rows)}}, f, ensure_ascii=False, indent=2)
    p = sum(r["status"] == "PASS" for r in rep.rows)
    fl = sum(r["status"] == "FAIL" for r in rep.rows)
    sk = sum(r["status"] == "SKIP" for r in rep.rows)
    print(f"\n=== E2E 结果：PASS {p} / FAIL {fl} / SKIP {sk}  报告：{args.report} ===")
    return 1 if fl else (2 if sk else 0)


if __name__ == "__main__":
    sys.exit(main())
