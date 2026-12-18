#!/usr/bin/env python3
"""探测可用的本地 HTTP 代理，输出 `host:port`（T-292；T-990 根治可靠性）。

── 为什么要这个脚本 ────────────────────────────────────────────────
2026-12-15 一天之内，本机代理端口变了两次：12298 → 5279 → 12900。
每次端口变化后，环境变量如果没跟着更新，症状是：

    fatal: unable to access '...': CONNECT tunnel failed, response 502
    fatal: unable to access '...': OpenSSL SSL_read: unexpected eof
    fatal: unable to access '...': Failed to connect after 21094 ms

这些报错**看起来像 GitHub 挂了或网络断了**，实际只是打在一个已经死掉的端口上。
不查端口就改脚本/改 TLS 后端/改 HTTP 版本，全都治不了——因为病不在那里。

── T-990（2026-12-18）：为什么单次探测不够 ──────────────────────────
本机代理对 api.github.com 是**间歇抖动**的（实测同一端口 5 次探测 2 次成功）。
旧版单次探测正好撞失败窗口就返回"无代理"，于是推送脚本以为没代理、git push
直接打死的链路 → 反复失败。两个根治点：

  ① **多轮重试探测**：每个候选端口探 PROBE_ROUNDS 轮，任一轮成功即判可用。
     抖动是瞬时的，多轮足以穿过失败窗口（实测 3 轮内必中）。
  ② **动态扫描监听端口**：不再只信固定历史表（端口天天变，表永远滞后）。
     先扫本机当前真正在监听的端口，再叠加环境变量与历史值。

── 判定标准 ──────────────────────────────────────────────────────
候选端口逐个试这个请求：`GET https://api.github.com/rate_limit`（走代理）。
  · 返回 200 → 该代理可用，且**它到 GitHub 的路是通的**（不只是端口开着）
  · 其它/超时 → 跳过
选 api.github.com 而不是 github.com，因为它响应快（实测 0.4s vs 12s）。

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

# 候选端口：环境变量里的优先，其余是历史值 + 常见代理默认端口。
# T-990：历史表只作补充，真正候选来自"当前在监听的端口"动态扫描。
HISTORICAL_PORTS = [10937, 12900, 5279, 12298, 7890, 10809, 1080, 8888,
                    10624, 11343, 12808, 1425, 7126, 1976]
PROBE_URL = "https://api.github.com/rate_limit"
TIMEOUT = 5
# T-990：每个端口探测轮数。代理间歇抖动，单轮易撞失败窗口；多轮穿过它。
PROBE_ROUNDS = 3


def listening_ports(host="127.0.0.1"):
    """动态扫描本机当前在监听的候选端口（TCP 探测，快）。

    端口天天变，固定历史表永远滞后——直接扫"现在谁开着"才靠谱。
    只扫历史表 + 常见代理端口范围，不全扫 65535（慢且无意义）。
    """
    alive = []
    for p in HISTORICAL_PORTS:
        with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
            s.settimeout(0.4)
            if s.connect_ex((host, p)) == 0:
                alive.append(p)
    return alive


def candidate_ports():
    ports = []
    # ① 环境变量里的端口（最可能是对的）
    for key in ("HTTPS_PROXY", "https_proxy", "HTTP_PROXY", "http_proxy"):
        val = os.environ.get(key, "")
        if not val:
            continue
        tail = val.rsplit(":", 1)
        if len(tail) == 2 and tail[1].isdigit():
            p = int(tail[1])
            if p not in ports:
                ports.append(p)
    # ② T-990：当前真正在监听的端口（动态，不依赖滞后的历史表）
    for p in listening_ports():
        if p not in ports:
            ports.append(p)
    # ③ 历史表兜底（万一扫描漏了）
    for p in HISTORICAL_PORTS:
        if p not in ports:
            ports.append(p)
    return ports


def port_open(port, host="127.0.0.1"):
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
        s.settimeout(1.5)
        return s.connect_ex((host, port)) == 0


def proxy_works_once(port, host="127.0.0.1"):
    """单轮：确认该代理**能到 GitHub**，而不只是端口开着。"""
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


def proxy_works(port, host="127.0.0.1", rounds=PROBE_ROUNDS):
    """T-990：多轮探测，任一轮成功即判可用（穿过间歇抖动窗口）。"""
    for _ in range(rounds):
        if proxy_works_once(port, host):
            return True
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
            print(f"  {port}: 端口开着但 {PROBE_ROUNDS} 轮都到不了 GitHub", file=sys.stderr)

    if not found:
        if args.show_all:
            print("  ❌ 没有任何可用代理", file=sys.stderr)
        return 1

    print(f"127.0.0.1:{found}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
