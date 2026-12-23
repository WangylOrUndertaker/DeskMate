#!/usr/bin/env python3
"""DeskMate E2E 黑盒自动化测试（跨进程 / 跨重启那一部分）。

目标（铁律 11：测试自动化，零人工测试）：把 DELIVERY.md 中所有"人工确认"项
变成可重复执行的脚本断言。用户只负责体验，不承担测试劳动。

**本脚本只负责"必须跳出进程才能证明"的用例**：凭据是否真的落在操作系统里、
待办是否真的落了盘、单实例是否真的互斥、资源占用与冷启动、退出码。
界面与窗口相关的断言不在这里——它们由 `--selftest` 在进程内完成（更稳，
不需要 Win32 句柄，也不受 DPI/多屏/光标位置影响）。

被测对象：build-ninja/bin/DeskMate.exe（Release 构建）
驱动方式：本地命名管道命令通道（SingleInstanceGuard 命令协议）+ advapi32/kernel32（ctypes）

用法（在项目根目录）：
    python tools/test/e2e_test.py                  # 全部用例
    python tools/test/e2e_test.py --exe <path>     # 指定 exe
    python tools/test/e2e_test.py --only I4,I5     # 只跑某几条
    python tools/test/e2e_test.py --keep-running   # 测完不退出程序（便于人工体验）

退出码：0 = 全部 PASS；1 = 有 FAIL；2 = 有 SKIP（被环境拦截，非产品缺陷）。
       每条用例的结果与证据都打印到 stdout，并写入 e2e-report.json。

覆盖的 DELIVERY.md 条目：
    G3 单实例        C3 退出码         H1 内存         H2 CPU      H3 冷启动时间
    I4 凭据跨进程持久化（Python 写入 Credential Manager → 程序进程读回）
    I5 待办跨进程持久化（Python 经管道添加 → 文件落盘 + todo-list 可查 → 删除生效）

曾经覆盖、现已随功能删除的条目（T-279 / T-288，正文各段留有说明）：
    B1 置顶  B2 任务栏隐藏  B3 拖动+位置持久化  C1 点击互动  C2 右键菜单
    C4 鼠标穿透  C5 全屏自动隐藏
    这些的对象都是宠物窗；改成常驻主窗后判据与被测对象一起变了，
    **保留一个测已删功能的用例只会永远失败**，且会让编号与 DELIVERY.md 撞车。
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

# 管道名必须与 SingleInstanceGuard.cpp 的 kServerName 一致。
# T-287 改名时这一处漏了：服务端改成 "DeskMate-app"，脚本还留着
# "...-pet3d"（当时只做了 SpiritPet→DeskMate 的前缀替换，
# 后缀 pet3d 没跟着改）→ 所有依赖命令通道的用例都拿到空响应。
# 表现是 "empty response from pipe"，不是 "连不上"——因为 Windows 会
# 为不存在的管道名返回 ERROR_PIPE_BUSY 之外的空句柄，读出来就是空。
PIPE_NAME = r"\\.\pipe\DeskMate-app"
CRED_TYPE_GENERIC = 1
CRED_PERSIST_LOCAL_MACHINE = 2


# ---- D-111：运行时文件一律进用户配置的保存根（DataPaths 同源口径）----
# 测试脚本读运行时文件（对话/待办/连接状态/日志/崩溃）必须经此取路径，
# 不再硬编码 ~/.workbuddy/pet-*（旧目录已收口，门禁 B14）。
def save_root():
    """保存根：读引导文件 %LOCALAPPDATA%/DeskMate/data-root.json 的 saveRoot；
    未配/空 → 默认 %LOCALAPPDATA%/DeskMate。与 platform/DataPaths.cpp 同口径。"""
    base = os.environ.get("LOCALAPPDATA") or os.path.join(os.path.expanduser("~"), "AppData", "Local")
    bootstrap = os.path.join(base, "DeskMate")
    cfg = os.path.join(bootstrap, "data-root.json")
    try:
        with open(cfg, encoding="utf-8") as f:
            root = (json.load(f).get("saveRoot") or "").strip()
        if root:
            return root.replace("\\", "/")
    except Exception:
        pass
    return bootstrap.replace("\\", "/")


def data_file(name):
    """保存根下的运行时文件路径（name 用新名：settings/conversation/todos/
    intent-learn/conn-state/feishu-session，或 logs/crash/images 子目录）。"""
    return os.path.join(save_root(), name)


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

kernel32 = ctypes.windll.kernel32
psapi = ctypes.windll.psapi

# ---- user32 及其全部窗口操作声明：已删除（T-288）----
# 这里原有 GetWindowLongPtrW / SetWindowLongPtrW / GetForegroundWindow /
# IsWindowVisible / GetWindowRect / SetForegroundWindow / ShowWindow /
# GetSystemMetrics / EnumWindows / GetWindowThreadProcessId / GetClassNameW
# 共 11 组 argtypes/restype 声明，外加 GWL_EXSTYLE、WS_EX_* 五个常量、
# SM_*VIRTUALSCREEN 四个屏幕尺寸常量、SW_HIDE/SW_SHOW、以及 MOUSEINPUT/INPUT
# 两个结构体——它们全部服务于"读宠物窗样式 / 模拟点它拖它"。
#
# 宠物形态删除后这些函数连一个调用点都没有了，于是整个 user32 绑定一起移除。
# 这不是洁癖：ctypes 的 argtypes/restype 写错**不会抛异常**，只会返回截断或
# 错位的值（HWND 在 64 位下被当成 c_int 截断就是这么来的）。没有调用者的绑定
# 留着，等于给未来埋一个"看起来能用"的坑。
#
# 现在本脚本只用 advapi32（Credential Manager，I4）与 kernel32/psapi（进程指标，H1/H2）。
# 需要窗口断言时请改用 `--selftest`（进程内断言，不需要 Win32 句柄）。


# ---- click_at / drag / send_mouse / window_exstyle / find_hwnd_by_pid /
# ---- count_popup_windows：已删除（T-288）----
#
# 这批函数的存在意义全部是"操纵宠物窗"：模拟鼠标点它、按住拖它、读它的
# 扩展窗口样式（置顶/工具窗/穿透）、按 pid 找它的句柄、数它弹出的 `#32768` 菜单。
# 对应的用例 B3/C1/C2/C4/B1/B2 在上下面各段已逐条说明删除理由，于是这批函数
# **一个调用者都不剩了**——包括整条鼠标模拟链路（INPUT/MOUSEINPUT/SendInput/
# SetCursorPos 与 MOUSEEVENTF_* 常量），因为点宠物和拖宠物正是它唯一的两处用途。
#
# 为什么连结构体定义和常量一起删、而不是"留着以后可能用得上"：
#   · 它们连带要维护 user32 的 argtypes/restype 声明（如 GetWindowLongPtrW、
#     SendInput）——这类声明**写错不会报错，只会静默返回垃圾值**，是典型的
#     沉默故障源；没有调用者就不该继续承担这份风险；
#   · 一个没有调用者的辅助函数，读代码的人无法判断它是否还有效，只能一个个
#     去追——这比没有它更费时间。
#   · 真需要时从 git 历史取回即可（`git log -S"def drag"`），成本远低于留在原地。
#
# 注意这里删掉的是"模拟真实鼠标"的能力，**不是**放弃交互测试：
# 页面切换、托盘往返这些现在走命令通道与进程内断言（`--selftest` E5/E6/E8、
# `probe_shell_cmd.py` 21 项），比靠光标坐标点屏幕更稳。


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


def ipc_authed(cmd, timeout=3.0):
    """T-1011 后写命令须握手：同一连接内先 auth <saveRoot/.cmd-token> 再发 cmd。

    ipc() 每次新开连接，握手态不跨连接——写命令（conv-send/todo-add 等）必须
    用本函数在同一条管道里完成 auth+cmd，否则被「写命令需先握手」拒绝。
    """
    token_path = os.path.join(save_root(), ".cmd-token")
    GENERIC_READ, GENERIC_WRITE, OPEN_EXISTING = 0x80000000, 0x40000000, 3
    handle = kernel32.CreateFileW(PIPE_NAME, GENERIC_READ | GENERIC_WRITE, 0, None, OPEN_EXISTING, 0, None)
    if handle == wintypes.HANDLE(-1).value:
        raise RuntimeError("open pipe failed: %d" % kernel32.GetLastError())

    def roundtrip(line):
        written = wintypes.DWORD(0)
        payload = (line + "\n").encode("utf-8")
        kernel32.WriteFile(handle, payload, len(payload), ctypes.byref(written), None)
        data = b""
        deadline = time.time() + timeout
        while time.time() < deadline and b"\n" not in data:
            buf = ctypes.create_string_buffer(4096)
            got = wintypes.DWORD(0)
            if not kernel32.ReadFile(handle, buf, 4096, ctypes.byref(got), None):
                break
            data += buf.raw[: got.value]
        if not data.strip():
            raise RuntimeError("empty response from pipe")
        return json.loads(data.decode("utf-8").strip().splitlines()[0])

    try:
        # token 懒生成：首次 auth 时服务端才写 .cmd-token。文件不在就先发一次
        # 任意 auth 触发生成，再读文件拿真 token 在同连接握手。
        if not os.path.exists(token_path):
            roundtrip("auth bootstrap")
        with open(token_path, encoding="utf-8") as f:
            token = f.read().strip()
        a = roundtrip("auth " + token)
        if not a.get("ok"):
            raise RuntimeError("auth failed: %s" % a)
        return roundtrip(cmd)
    finally:
        kernel32.CloseHandle(handle)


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
    ap.add_argument("--exe", default=os.path.join("build-ninja", "bin", "DeskMate.exe"))
    ap.add_argument("--only", default="", help="逗号分隔的用例 id 子集")
    ap.add_argument("--keep-running", action="store_true")
    ap.add_argument("--report", default="e2e-report.json")
    ap.add_argument("--state", default=data_file("settings.json"))   # D-111：保存根下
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
        target = "DeskMate/" + key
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
        todo_file = data_file("todos.json")   # D-111：保存根下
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

    # ---- G3 单实例 ----
    if want("G3"):
        second = subprocess.run([exe], cwd=os.path.dirname(exe), capture_output=True, timeout=10)
        time.sleep(0.5)
        alive = proc.poll() is None
        rep.add("G3", "单实例（二次启动激活旧实例）", alive and second.returncode == 0,
                f"主实例存活={alive} 二次启动退出码={second.returncode}")

    # ---- B1 置顶 / B2 任务栏隐藏：已删除（T-288）----
    #
    # 这两条断言的是 `WS_EX_TOPMOST` / `WS_EX_TOOLWINDOW`，也就是"无边框悬浮贴桌面"
    # 的窗口样式。宠物时代它成立；改成常驻主窗后**代码主动把它关掉了**：
    #
    #     core/AppShell.cpp:65-66
    #     m_window->setFlag(Qt::Tool, false);
    #     m_window->setFlag(Qt::WindowStaysOnTopHint, false);
    #
    # 主窗是标准应用窗口（980×680、有标题栏、可以最小化），不进任务栏才是错的。
    # 所以这两条不是"暂时失败"，是**判据与被测对象一起变了**，留着必然永远 FAIL。
    #
    # 更值得记的是**编号撞车**：DELIVERY.md 重写后，B1/B2 现在指
    # 「托盘图标存在」「托盘提示文字」——和这里的「置顶」「任务栏隐藏」是两回事。
    # 一份写着 `B1 FAIL` 的报告，读者去查 DELIVERY 的 B1 却看到「✅ 通过（E2）」，
    # 比单纯的失败更浪费时间。**删掉才是让编号继续可信的唯一办法。**
    #
    # 替代覆盖：托盘（新 B1~B4 的真实内容）由 `--selftest` E2/E3/E4/E5 承担，
    # 主窗可见性与尺寸由 E1 承担。

    # ---- B3 拖动 / C1 点击 / C2 右键菜单：已删除（T-288）----
    #
    # 这三条的对象都是**宠物窗**：拖它、点它触发 Happy 叠加动画、右键弹独立菜单。
    # 宠物形态整体删除后：
    #   · B3 依赖 `state.petPosition` 与"整窗跟着光标走"——主窗是标准窗口，
    #     由系统标题栏拖动，没有"位置持久化"这回事；
    #   · C1 依赖 `state.overlayMood=="happy"`——叠加情绪状态机整文件删除；
    #   · C2 依赖 `#32768` 弹出菜单——`PetMenu.qml` 与 `open-menu` 命令都没了。
    #
    # **保留一个测已删功能的用例只会永远失败**（同下方 C5 的处置）。
    # 替代覆盖：托盘往返由 selftest E5、页面切换由 E6/E8、命令通道由
    # `probe_shell_cmd.py` 的 21 项（含 4 条负向）承担。
    # ---- C4 鼠标穿透：已删除（T-288）----
    # 依赖 `set-clickthrough` 命令与宠物窗的 `WS_EX_TRANSPARENT`。
    # 命令随宠物一起删除（`AppCore.cpp` 里只认 activate），窗口也没有穿透需求——
    # 主窗是标准应用窗口，穿透会让用户点不到它。
    # 负向验证：`probe_shell_cmd.py` 显式断言 `set-clickthrough` **不得**回 ok=true。

    # ---- C5「全屏自动隐藏」已删除（T-279）----
    # 用户 2026-12-14：「行为上面，只需要支持开机自启和任务完成系统通知」。
    # 功能整条移除（设置项 + PetEngine 响应 + 平台层全屏检测器），
    # 因此这里不再有对应用例——保留一个测已删功能的用例，只会永远失败。
    # 对应的验收项 C5 在 TESTING.md / DELIVERY.md 中也一并标注为已移除。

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

    # T-950 / R13：报告带生成时间 + 代码 HEAD 指纹——让「跑过」能与「当前代码」挂钩。
    # 原来报告无时间戳，DELIVERY 回写 ✅ 后无法判断是哪版代码跑的（验证假象风险）。
    import datetime
    head = ""
    try:
        head = subprocess.run(["git", "rev-parse", "--short", "HEAD"],
                              capture_output=True, text=True,
                              cwd=os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
                              ).stdout.strip()
    except Exception:
        pass
    with open(args.report, "w", encoding="utf-8") as f:
        json.dump({"generatedAt": datetime.datetime.now().isoformat(timespec="seconds"),
                   "head": head,
                   "rows": rep.rows, "summary": {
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
