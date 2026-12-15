#!/usr/bin/env python3
"""通过 GitHub Git Data API 全量同步工作区到仓库。

背景：本机网络策略曾阻断 git 协议（github.com:443 不通），仅 api.github.com
经本地代理可达，因此当时不能用 git push，改用 Git Data API 四步上传。
（T-291 注：2026-12-15 实测 git push 已恢复、秒级完成，默认推送已改回 git push。
 本脚本**只推快照、不携带 git 历史**，日常不要再用它——它会制造历史断层。
 要带历史地走 API，用 git_push_history.py。）
经本地代理可达，因此不能用 git push，改用 Git Data API 四步上传：
收集文件 -> 创建 blobs -> 创建 tree -> 创建 commit -> 更新分支引用。

用法（在项目根目录执行）：
    GH_TOKEN=<token> python tools/dev/github_sync.py . [-b 分支] [-m "提交信息"]

注意事项：
- token 需要 repo 权限；只从环境变量读取，禁止写死入库
- 遵守项目 .gitignore 的排除规则（构建目录/编译产物/临时文件）
- 全量同步：每次上传所有文件。项目变大后建议改造为基于 tree sha 的增量对比
- -b 指定远端分支（默认 main）；分支不存在时自动创建
"""
import argparse
import base64
import fnmatch
import json
import os
import sys
import time
import urllib.error
import urllib.request

OWNER = "WangylOrUndertaker"
REPO = "DeskMate"
API = f"https://api.github.com/repos/{OWNER}/{REPO}"


def load_gitignore(root):
    """读取 .gitignore，返回模式列表（简化版，覆盖本项目规则即可）"""
    patterns = []
    path = os.path.join(root, ".gitignore")
    if not os.path.exists(path):
        return patterns
    with open(path, encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if line and not line.startswith("#"):
                patterns.append(line)
    return patterns


def is_ignored(rel, patterns):
    """判断相对路径是否匹配任一 ignore 模式（目录模式匹配其下所有文件）"""
    parts = rel.split("/")
    for pat in patterns:
        if pat.endswith("/"):
            # 目录模式：任一层级目录名匹配即忽略
            if any(fnmatch.fnmatch(p, pat[:-1]) for p in parts[:-1]):
                return True
        else:
            if fnmatch.fnmatch(rel, pat) or fnmatch.fnmatch(parts[-1], pat):
                return True
    return False


def api(path, data=None, method="POST", retries=3):
    token = os.environ.get("GH_TOKEN")
    if not token:
        sys.exit("错误：未设置 GH_TOKEN 环境变量")
    last_err = None
    for attempt in range(1, retries + 1):
        req = urllib.request.Request(
            API + path,
            data=json.dumps(data).encode() if data else None,
            headers={
                "Authorization": f"token {token}",
                "Accept": "application/vnd.github+json",
                "Content-Type": "application/json",
            },
            method=method,
        )
        try:
            with urllib.request.urlopen(req, timeout=120) as resp:
                return json.loads(resp.read())
        except urllib.error.HTTPError as e:
            # 5xx（含代理 502）可重试；4xx 是请求本身的问题，直接抛出
            if e.code < 500:
                raise
            last_err = e
        except urllib.error.URLError as e:
            last_err = e
        if attempt < retries:
            print(f"  网络抖动（{last_err}），{5 * attempt}s 后重试 {attempt}/{retries}...")
            time.sleep(5 * attempt)
    raise last_err


def collect_files(root):
    patterns = load_gitignore(root)
    files = []
    for dirpath, dirnames, filenames in os.walk(root):
        # 原地裁剪目录列表，跳过 .git
        dirnames[:] = [d for d in dirnames if d != ".git"]
        for fn in filenames:
            # Windows 保留设备名（nul 等）无法正常读取，直接跳过
            if fn.lower() in ("nul", "con", "prn", "aux"):
                continue
            full = os.path.join(dirpath, fn)
            rel = os.path.relpath(full, root).replace("\\", "/")
            if is_ignored(rel, patterns):
                continue
            files.append((rel, full))
    files.sort()
    return files


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("root", nargs="?", default=".")
    parser.add_argument("-b", "--branch", default="main", help="远端分支名（默认 main，不存在时自动创建）")
    parser.add_argument("-m", "--message", default="chore: 同步工作区最新状态")
    args = parser.parse_args()

    branch = args.branch
    root = os.path.abspath(args.root)
    files = collect_files(root)
    print(f"收集到 {len(files)} 个文件，目标分支：{branch}")

    tree_items = []
    for i, (rel, full) in enumerate(files):
        with open(full, "rb") as f:
            content = f.read()
        blob = api("/git/blobs", {
            "content": base64.b64encode(content).decode(),
            "encoding": "base64",
        })
        tree_items.append({"path": rel, "mode": "100644", "type": "blob", "sha": blob["sha"]})
        if (i + 1) % 10 == 0:
            print(f"  已上传 {i + 1}/{len(files)}")
    print(f"  已上传 {len(files)}/{len(files)}")

    tree = api("/git/trees", {"tree": tree_items})
    print("tree:", tree["sha"])

    # 取目标分支头作为父提交（分支不存在时无父提交，自动创建分支）
    try:
        ref = api(f"/git/refs/heads/{branch}", method="GET")
        parents = [ref["object"]["sha"]]
    except urllib.error.HTTPError as e:
        if e.code != 404:
            raise
        parents = []

    commit = api("/git/commits", {
        "message": args.message,
        "tree": tree["sha"],
        "parents": parents,
    })
    print("commit:", commit["sha"])

    if parents:
        api(f"/git/refs/heads/{branch}", {"sha": commit["sha"], "force": True}, method="PATCH")
    else:
        api("/git/refs", {"ref": f"refs/heads/{branch}", "sha": commit["sha"]})
    print(f"✅ 已同步到 {branch}: https://github.com/{OWNER}/{REPO}/tree/{branch}")


if __name__ == "__main__":
    main()
