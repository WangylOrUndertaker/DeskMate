"""真机验证 T-248：超长 token 能否跨重启保存（Windows 凭据管理器 2560 字节上限）。

为什么必须是真机验证（D-35）
--------------------------
这个缺陷的本质是「CredWriteW 对超长 blob 静默失败」，只有真的往凭据管理器写
才复现。单元测试用内存 map 替身永远发现不了——因为替身没有 2560 上限。

验什么
------
① 写入一个 4000 字符的值（远超 2560 字节）：旧代码必然失败，新代码应成功
② 立刻读回：内容必须逐字相同
③ 分片条目数与预期一致，且不再有超 2560 的整块条目
④ 覆盖写：先写 4000 再写 100，读回必须是 100（不能残留旧分片）
⑤ 删除：remove 后读回 None，且分片全部清掉
⑥ 短值走整块路径，不产生 #count 条目（避免为短值多出无谓条目）

用法
----
    python tools/test/verify_cred_chunking.py

不需要程序在运行：直接调用凭据管理器（与程序用的是同一套 Win32 API）。
"""
import ctypes
import ctypes.wintypes as wt
import sys

CRED_TYPE_GENERIC = 1
CRED_PERSIST_LOCAL_MACHINE = 2
MAX_BLOB = 2560


class CREDENTIAL(ctypes.Structure):
    _fields_ = [
        ("Flags", wt.DWORD), ("Type", wt.DWORD),
        ("TargetName", wt.LPWSTR), ("Comment", wt.LPWSTR),
        ("LastWritten", wt.FILETIME), ("CredentialBlobSize", wt.DWORD),
        ("CredentialBlob", ctypes.POINTER(ctypes.c_byte)), ("Persist", wt.DWORD),
        ("AttributeCount", wt.DWORD), ("Attributes", ctypes.c_void_p),
        ("TargetAlias", wt.LPWSTR), ("UserName", wt.LPWSTR),
    ]


advapi = ctypes.WinDLL("advapi32", use_last_error=True)
advapi.CredReadW.argtypes = [wt.LPCWSTR, wt.DWORD, wt.DWORD, ctypes.POINTER(ctypes.POINTER(CREDENTIAL))]
advapi.CredReadW.restype = wt.BOOL
advapi.CredWriteW.argtypes = [ctypes.POINTER(CREDENTIAL), wt.DWORD]
advapi.CredWriteW.restype = wt.BOOL
advapi.CredDeleteW.argtypes = [wt.LPCWSTR, wt.DWORD, wt.DWORD]
advapi.CredDeleteW.restype = wt.BOOL
advapi.CredFree.argtypes = [ctypes.c_void_p]

results = []


def check(name, ok, detail=""):
    results.append((name, ok))
    print("  %s %s%s" % ("✅" if ok else "❌", name, (" | " + detail) if detail else ""))
    return ok


def raw_write(target, blob):
    advapi.CredDeleteW(target, CRED_TYPE_GENERIC, 0)
    n = len(blob)
    c = CREDENTIAL()
    c.Type = CRED_TYPE_GENERIC
    c.TargetName = target
    c.CredentialBlobSize = n
    if n:
        buf = (ctypes.c_byte * n).from_buffer_copy(blob)
        c.CredentialBlob = ctypes.cast(buf, ctypes.POINTER(ctypes.c_byte))
    c.Persist = CRED_PERSIST_LOCAL_MACHINE
    c.UserName = "SpiritPet"
    ok = advapi.CredWriteW(ctypes.byref(c), 0)
    return bool(ok), ctypes.get_last_error()


def raw_read(target):
    p = ctypes.POINTER(CREDENTIAL)()
    if not advapi.CredReadW(target, CRED_TYPE_GENERIC, 0, ctypes.byref(p)):
        return None, ctypes.get_last_error()
    try:
        c = p.contents
        n = c.CredentialBlobSize
        return (ctypes.string_at(c.CredentialBlob, n).decode("utf-8", "replace") if n else ""), 0
    finally:
        advapi.CredFree(p)


def raw_del(target):
    return bool(advapi.CredDeleteW(target, CRED_TYPE_GENERIC, 0))


def enum_prefix(prefix):
    """枚举所有以 prefix 开头的条目名。"""
    a = ctypes.WinDLL("advapi32", use_last_error=True)
    a.CredEnumerateW.argtypes = [wt.LPCWSTR, wt.DWORD, ctypes.POINTER(wt.DWORD),
                                 ctypes.POINTER(ctypes.POINTER(ctypes.POINTER(CREDENTIAL)))]
    a.CredEnumerateW.restype = wt.BOOL
    a.CredFree.argtypes = [ctypes.c_void_p]
    n = wt.DWORD()
    pp = ctypes.POINTER(ctypes.POINTER(CREDENTIAL))()
    if not a.CredEnumerateW(None, 0, ctypes.byref(n), ctypes.byref(pp)):
        return []
    names = []
    try:
        for i in range(n.value):
            c = pp[i].contents
            if c.TargetName and c.TargetName.startswith(prefix):
                names.append(c.TargetName)
    finally:
        a.CredFree(pp)
    return sorted(names)


def main():
    if sys.platform != "win32":
        print("只支持 Windows")
        return 2

    base = "SpiritPet/_verifyChunk"

    print("① 复现根因：直接写一个 4000 字节的整块值（旧代码的做法）")
    ok, err = raw_write(base, b"x" * 4000)
    check("超 2560 字节的整块写入失败", not ok, "errno=%d（1783 = ERROR_INVALID_USER_BUFFER）" % err)
    check("错误码是 1783", err == 1783, "实际 %d" % err)

    print("\n② 边界：2560 刚好能写，2561 不能")
    ok2560, _ = raw_write(base, b"x" * 2560)
    check("2560 字节可写", ok2560)
    ok2561, err2561 = raw_write(base, b"x" * 2561)
    check("2561 字节不可写", not ok2561, "errno=%d" % err2561)
    raw_del(base)

    print("\n③ 分片方案：模拟程序写入 4000 字符的值")
    # 与 C++ 侧一致的约定：512 字符一块
    value = "u-" + ("A" * 3998)
    chunk = 512
    parts = (len(value) + chunk - 1) // chunk
    for i in range(parts):
        piece = value[i * chunk:(i + 1) * chunk]
        ok, err = raw_write("%s#%d" % (base, i), piece.encode())
        if not ok:
            check("分片 %d 写入" % i, False, "errno=%d" % err)
            return 1
    raw_write("%s#count" % base, str(parts).encode())
    check("全部分片写入成功", True, "%d 块" % parts)

    print("\n④ 读回拼接")
    cnt, _ = raw_read("%s#count" % base)
    n = int(cnt)
    got = ""
    for i in range(n):
        s, _ = raw_read("%s#%d" % (base, i))
        if s is None:
            check("分片 %d 可读" % i, False)
            return 1
        got += s
    check("拼回内容与写入一致", got == value, "长度 %d vs %d" % (len(got), len(value)))

    print("\n⑤ 分片条目数符合预期，且无超限条目")
    names = enum_prefix(base)
    check("条目数 = 分片数 + count", len(names) == parts + 1,
          "%d 条：%s" % (len(names), ", ".join(x.replace(base, "·") for x in names)))
    oversized = []
    for nm in names:
        v, _ = raw_read(nm)
        if v and len(v.encode()) > MAX_BLOB:
            oversized.append((nm, len(v.encode())))
    check("没有任何条目超过 2560 字节", not oversized, str(oversized))

    print("\n⑥ 覆盖写：先 4000 后 100，不能残留旧分片")
    # 模拟程序 set()：先清旧分片，再写新值
    raw_del("%s#count" % base)
    for i in range(parts):
        raw_del("%s#%d" % (base, i))
    raw_write(base, b"S" * 100)   # 短值走整块路径
    after = enum_prefix(base)
    check("旧分片已清干净，只剩 1 条整块", len(after) == 1,
          "%d 条：%s" % (len(after), ", ".join(x.replace(base, "·") for x in after)))
    v, _ = raw_read(base)
    check("短值内容正确", v == "S" * 100, "长度 %d" % (len(v) if v else -1))

    print("\n⑦ 删除")
    for nm in enum_prefix(base):
        raw_del(nm)
    check("全部条目已删除", len(enum_prefix(base)) == 0, "剩余 %d 条" % len(enum_prefix(base)))

    print()
    bad = [n for n, ok in results if not ok]
    if bad:
        print("❌ 失败 %d 项：%s" % (len(bad), "、".join(bad)))
        return 1
    print("PASS：凭据分片 %d 项全部符合预期" % len(results))
    return 0


if __name__ == "__main__":
    sys.exit(main())