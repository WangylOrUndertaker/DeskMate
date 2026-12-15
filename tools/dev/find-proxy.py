#!/usr/bin/env python3
"""探测可用的本地 HTTP 代理，输出 `host:port`（T-292）。

── 为什么要这个脚本 ────────────────────────────────────────────────
2026-12-15 一天之内，本机代理端口变了两次：12298 → 5279 → 12900。
每次端口变化后，环境变量如果没跟着更新，症状是：

    fatal: unable to access '...': CONNECT tunnel failed, response 502
    fatal: unable to access '...': OpenSSL SSL_read: unexpected eof
    fatal: unable to access '...': Failed to connect after 21094 ms

这些报错**看起来像 GitHub 挂了或网络断了**，实际只是打在一个已经死掉的端口上。
不查端口就改脚本/改 TLS 后端/改 HTTP 版本，全都治不了——因为病不在那里。
这就是"反复修 GitHub 连接问题"的真正来源：**每次都在修症状，没人确认端口**。

所以推送脚本先调用本工具拿到**当前活着的**代理，再传给 git，而不是
盲目信任 `$env:HTTPS_PROXY`（它可能是上次会话残留的旧值）。

── 判定标准 ──────────────────────────────────────────────────────
候选端口逐个试这个请求：`GET https://api.github.com/rate_limit`（走代理）。
  · 返回 200 → 该代理可用，且**它到 GitHub 的路是通的**（不只是端口开着）
  · 其它/超时 → 跳过
选 api.github.com 而不是 github.com，因为它响应快（实测 0.4s vs 12s），
探测 5 个端口的总耗时才可接受。

── 用法 ──────────────────────────────────────────────────────────
    python tools/dev/find-proxy.py            # 打印 host:port，找不到退出码 1
    python tools/dev/find-proxy.py --quiet    # 只在找到时打印（给脚本用）
    python tools/dev/find-proxy.py --list     # 逐个列出探测结果（排查时用）
"""
import argparse
import os
import socket
import sys
import urllib.request

# 候选端口：环境变量里的优先，其余是本机见过的历史值 + 常见代理默认端口。
# 顺序有意义——先试环境变量那个（最可能是对的），避免每次都要探完才命中。
HISTORICAL_PORTS = [12900, 5279, 12298, 7890, 10809, 1080, 8888]
PROBE_URL = "https://api.github.com/rate_limit"
TIMEOUT = 5


def candidate_ports():
    ports = []
    for key in ("HTTPS_PROXY", "https_proxy", "HTTP_PROXY", "http_proxy"):
        val = os.environ.get(key, "")
        if not val:
            continue
        # 形如 http://127.0.0.1:12900
        tail = val.rsplit(":", 1)
        if len(tail) == 2 and tail[1].isdigit():
            p = int(tail[1])
            if p not in ports:
                ports.append(p)
    for p in HISTORICAL_PORTS:
        if p not in ports:
            ports.append(p)
    return ports


def port_open(port, host="127.0.0.1"):
    """先做 TCP 探测：端口没开就不用发 HTTP 请求了（快一个数量级）。

    只做 TCP 会给假阳性——端口开着但代理没连外网的情况真实存在。
    所以 TCP 通过后再发一次真实请求确认。
    """
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
        s.settimeout(1.5)
        return s.connect_ex((host, port)) == 0


def proxy_works(port, host="127.0.0.1"):
    """确认该代理**能到 GitHub**，而不只是端口开着。"""
    handler = urllib.request.ProxyHandler({
        "http": f"http://{host}:{port}",
        "https": f"http://{host}:{port}",
    })
    opener = urllib.request.build_opener(handler)
    req = urllib.request.Request(PROBE_URL, headers={"User-Agent": "DeskMate-find-proxy"})
    try:
        with opener.open(req, timeout=TIMEOUT) as resp:
            return resp.status == 200
    except Exception:
        return False


def main():
    ap = argparse.ArgumentParser(description="探测可用本地代理")
    ap.add_argument("--quiet", action="store_true", help="只在找到时输出（默认行为，兼容用）")
    ap.add_argument("--list", action="store_true", dest="show_all", help="列出每个候选端口的探测结果")
    args = ap.parse_args()

    found = None
    for port in candidate_ports():
        if not port_open(port):
            if args.show_all:
                print(f"  {port}: 端口未监听", file=sys.stderr)
            continue
        if proxy_works(port):
            found = port
            if args.show_all:
                print(f"  {port}: ✅ 可用（能到 api.github.com）", file=sys.stderr)
            break
        if args.show_all:
            print(f"  {port}: 端口开着但到不了 GitHub", file=sys.stderr)

    if not found:
        if args.show_all:
            print("  ❌ 没有任何可用代理", file=sys.stderr)
        return 1

    print(f"127.0.0.1:{found}")
    return 0


if __name__ == "__main__":
    sys.exit(main())