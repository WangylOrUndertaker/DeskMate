"""真机验证脚本（D-33）：驱动已运行的 SpiritPet 走一遍飞书授权链路。

用法（在普通桌面 PowerShell 里跑，不要在受限沙箱里跑）：
    python tools/test/verify_feishu.py --app-id cli_xxx --app-secret xxx
    python tools/test/verify_feishu.py --auth-url-only     # 只取授权链接

它会：
  1. 把 App 凭证写进凭据管理器（不写入任何文件）
  2. 发起授权，打印授权链接
  3. 你去浏览器点同意后，脚本轮询到"已连接"，再真查一次考勤
  4. 全程打印每一步的真实返回，失败就明确告诉你失败在哪一环
"""
import argparse
import json
import sys
import time

sys.path.insert(0, __file__.rsplit("\\", 1)[0])
from e2e_test import ipc  # noqa: E402


def show(label, resp):
    print("\n[%s]" % label)
    print(json.dumps(resp, ensure_ascii=False, indent=2)[:1500])
    return resp


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--app-id")
    ap.add_argument("--app-secret")
    ap.add_argument("--auth-url-only", action="store_true")
    ap.add_argument("--wait", type=int, default=180, help="等授权完成的最长秒数")
    args = ap.parse_args()

    st = show("1. 当前状态", ipc("status"))
    if not st.get("ok"):
        print("程序没在运行，先启动 build-ninja\\bin\\SpiritPet.exe")
        return 1

    if args.app_id and args.app_secret:
        r = show("2. 写入 App 凭证", ipc("feishu-set-app %s|%s" % (args.app_id, args.app_secret)))
        if not r.get("appCredentialsReady"):
            print("凭证没写进去，检查凭据管理器")
            return 1

    fs = show("2b. 飞书状态", ipc("feishu-status"))
    if not fs.get("appCredentialsReady"):
        print("\n⚠ 还没保存 App 凭证，先加 --app-id / --app-secret")
        return 1

    auth = show("3. 发起授权", ipc("feishu-auth-url"))
    url = auth.get("authUrl", "")
    if not url:
        print("\n❌ 没拿到授权链接：", auth.get("error"))
        return 1
    print("\n" + "=" * 70)
    print("请在浏览器里打开下面这个链接，用飞书账号同意授权：")
    print(url)
    print("=" * 70)

    if args.auth_url_only:
        return 0

    # 轮询等待授权完成（浏览器回调 → 换 token → 探测连接）
    deadline = time.time() + args.wait
    last = None
    while time.time() < deadline:
        s = ipc("feishu-status")
        cur = (s.get("stateText"), s.get("authorizedUser"), s.get("lastError"))
        if cur != last:
            print("  状态：%s  用户：%s  %s" % (cur[0], cur[1] or "-", cur[2] or ""))
            last = cur
        if s.get("state") == 2:  # Connected
            print("\n✅ 授权成功，已连接：%s" % (s.get("authorizedUser") or "(未取到用户名)"))
            break
        time.sleep(2)
    else:
        print("\n⏰ 等待超时。当前状态：", ipc("feishu-status").get("lastError"))
        return 1

    # 真的查一次考勤（最近 7 天）
    q = show("4. 真实查询最近 7 天考勤", ipc("feishu-query attendance|%s|%s" % (
        time.strftime("%Y-%m-%d", time.localtime(time.time() - 6 * 86400)),
        time.strftime("%Y-%m-%d"))))
    if not q.get("ok"):
        print("\n❌ 查询失败：", q.get("error"), q.get("hint") or "")
        return 1
    data = q.get("data") or ""
    print("\n✅ 查询成功，返回数据长度 = %d" % len(data))
    print(data[:1200])
    return 0


if __name__ == "__main__":
    sys.exit(main())
