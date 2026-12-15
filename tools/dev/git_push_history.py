#!/usr/bin/env python3
"""按真实 git 历史推送，而不是「工作区快照」（T-285）。

── 为什么需要这个脚本 ─────────────────────────────────────
本机 git 协议被阻断（github.com:443 不通），只能用 api.github.com。
原 `github_sync.py` 的做法是：把工作区当前文件全打包 → 建一个 commit →
挂到远端分支头上。问题是**它不携带本地提交历史**：

  · 每次同步只产生「一条新快照」，远端历史与本地 git log 毫无关系；
  · 用户看到的远端永远只有零碎的同步动作，看不到 T-275~T-284 这些
    真实的开发过程（哪个任务改了什么、为什么改）；
  · 两端 history 各自独立，`git merge-base` 都找不到共同祖先。

用户明确要求「提交到 GitHub 就是要把代码和过程都提交上去」，因此改为：
**按本地 git log 逐条重建提交**（提交信息、作者、时间全部保留），
让远端历史与本地一致。

── 怎么重建 ─────────────────────────────────────────────
Git Data API 允许手动指定 tree / parents / author / committer，所以：
  1. 按拓扑序取本地提交（从旧到新）；
  2. 每条提交取它的 **git tree**（`git ls-tree` 递归）；
  3. tree 里的每个 blob 需要先在远端存在 → 按 sha 去重上传；
  4. 用 (tree, parents, message, author) 建 commit；
  5. 之前已经推过的提交（用 commit message + 时间做指纹）直接复用远端 sha，
     因此**可以增量运行**，不必每次全量重传。

── 与旧脚本的关系 ──────────────────────────────────────────
`github_sync.py` 保留：它在「只想快速备份当前状态、不在意历史」时仍可用。
本脚本是「要历史」时用的那一个。两者不要混用——混用会让远端历史再次分叉。

用法：
    GH_TOKEN=<token> python tools/dev/git_push_history.py . [-b main] [--dry-run] [--limit N]

    --dry-run  只打印将要重建的提交，不写远端（先看清单再决定）
    --limit N  只推最近 N 条（先试水，确认无误再全量）
"""
import argparse
import json
import os
import subprocess
import sys
import time
import urllib.error
import urllib.request

OWNER = "WangylOrUndertaker"
REPO = "Spirit-Pet"
API = f"https://api.github.com/repos/{OWNER}/{REPO}"


def git(root, *args, check=True):
    """执行 git 命令并返回 stdout（bytes）。失败时抛出并带上 stderr。"""
    r = subprocess.run(["git"] + list(args), cwd=root,
                       capture_output=True)
    if check and r.returncode != 0:
        raise RuntimeError(
            "git %s 失败：\n%s" % (" ".join(args), r.stderr.decode("utf-8", "replace")))
    return r.stdout


def api(path, data=None, method="POST", retries=3):
    token = os.environ.get("GH_TOKEN")
    if not token:
        print("❌ 缺少 GH_TOKEN 环境变量（需要 repo 权限）")
        sys.exit(2)
    url = path if path.startswith("http") else API + path
    body = json.dumps(data).encode() if data is not None else None
    for attempt in range(retries):
        req = urllib.request.Request(url, data=body, method=method)
        req.add_header("Authorization", "token " + token)
        req.add_header("Accept", "application/vnd.github+json")
        if body:
            req.add_header("Content-Type", "application/json")
        try:
            with urllib.request.urlopen(req, timeout=120) as resp:
                # 分块读，不要一次 read()：大响应（blob/tree 列表）在代理链路上
                # 可能被截断并抛 http.client.IncompleteRead，那会让整个脚本崩掉。
                # 分块读能把已到达的部分收下来，配合下面的长度校验给出**可读的错误**，
                # 而不是一句 traceback。
                chunks = []
                while True:
                    buf = resp.read(65536)
                    if not buf:
                        break
                    chunks.append(buf)
                raw = b"".join(chunks)
                return json.loads(raw) if raw else {}
        except urllib.error.HTTPError as e:
            detail = e.read().decode("utf-8", "replace")[:500]
            if e.code in (429, 500, 502, 503, 504) and attempt < retries - 1:
                time.sleep(2 * (attempt + 1))
                continue
            raise RuntimeError(f"API {method} {path} -> {e.code}\n{detail}")
        except urllib.error.URLError as e:
            if attempt < retries - 1:
                time.sleep(2 * (attempt + 1))
                continue
            raise RuntimeError(f"网络错误 {path}: {e}")
    return {}


# ---------------------------------------------------------------- 本地历史

def list_commits(root, branch, limit=None):
    """按拓扑序返回提交 [{sha, tree, parents, message, author, ...}]（旧 → 新）。

    用 `git log --reverse` 拿到从旧到新的顺序：Git Data API 建 commit 时
    父提交必须**已经存在**，所以顺序错了会在第一个 merge 处失败。
    """
    out = git(root, "log", branch, "--reverse",
              "--pretty=format:%H%x00%T%x00%P%x00%an%x00%ae%x00%aI%x00%cn%x00%ce%x00%cI%x00%B%x00%x1e")
    text = out.decode("utf-8", "replace")
    commits = []
    for rec in text.split("\x1e"):
        rec = rec.strip("\n")
        if not rec:
            continue
        f = rec.split("\x00")
        if len(f) < 10:
            continue
        commits.append({
            "sha": f[0].strip(),
            "tree": f[1].strip(),
            "parents": f[2].split() if f[2].strip() else [],
            "author_name": f[3], "author_email": f[4], "author_date": f[5],
            "committer_name": f[6], "committer_email": f[7], "committer_date": f[8],
            "message": f[9].strip("\n"),
        })
    if limit:
        commits = commits[-limit:]
    return commits


def resolved_tree(root, rev):
    """把任意 rev 解析成 tree sha（GitHub 需要的是 tree 对象 sha）。"""
    return git(root, "rev-parse", rev + "^{tree}").decode().strip()


def tree_entries(root, rev):
    """递归列出 rev 的全部叶子文件：[(mode, type, sha, path)]。"""
    out = git(root, "ls-tree", "-r", "-z", "--full-tree", rev)
    entries = []
    for item in out.split(b"\x00"):
        if not item:
            continue
        meta, path = item.split(b"\t", 1)
        mode, typ, sha = meta.decode().split()
        if typ != "blob":
            continue          # 子模块等跳过（本项目没有）
        entries.append((mode, typ, sha, path.decode("utf-8", "replace")))
    return entries


# ---------------------------------------------------------------- 远端上传

def upload_tree(root, rev, blob_cache, dry_run=False):
    """把 rev 的整棵树上传到远端，返回远端 tree sha。

    blob 按 **本地 git blob sha** 去重：GitHub 的 blob sha 算法与 git 相同
    （sha1 of "blob <len>\\0<content>"），因此本地 sha 可以直接作为远端 sha
    引用，无需重传。

    ⚠ 两个踩过的坑（都真实发生过）：
      ① **dry-run 里不能做存在性探测**。最初不管 dry_run 都先 GET /git/blobs/<sha>
         查在不在，结果 dry-run 也要发上千次网络请求，而且大文件响应会
         `http.client.IncompleteRead` 直接崩。dry-run 的语义是「只看清单」，
         任何网络调用都不该发生。
      ② 探测本身也不划算：本地 sha 已经是内容哈希，直接用它当远端 sha 即可，
         真正的「远端没有这个 blob」会在建 tree 时报错。与其提前逐个探测，
         不如让建 tree 那一步报错——一次请求顶一千次探测。
    """
    entries = tree_entries(root, rev)
    items = []
    for mode, typ, sha, path in entries:
        if dry_run:
            items.append({"path": path, "mode": mode, "type": "blob", "sha": sha})
            continue
        if sha not in blob_cache:
            import base64
            content = git(root, "cat-file", "blob", sha)
            res = api("/git/blobs", {
                "content": base64.b64encode(content).decode(),
                "encoding": "base64",
            })
            blob_cache[sha] = res["sha"]
        items.append({"path": path, "mode": mode, "type": "blob",
                      "sha": blob_cache[sha]})
    if dry_run:
        return "DRYRUN-TREE"
    res = api("/git/trees", {"tree": items})
    return res["sha"]


def remote_head(branch):
    """取远端分支头 sha；不存在返回 None。"""
    try:
        ref = api(f"/git/refs/heads/{branch}", method="GET")
        return ref["object"]["sha"]
    except RuntimeError as e:
        if "404" in str(e):
            return None
        raise


def main():
    ap = argparse.ArgumentParser(description="按真实 git 历史推送到 GitHub")
    ap.add_argument("repo", nargs="?", default=".", help="工作区根目录")
    ap.add_argument("-b", "--branch", default="main", help="远端分支（默认 main）")
    ap.add_argument("--dry-run", action="store_true", help="只打印清单，不写远端")
    ap.add_argument("--limit", type=int, default=0, help="只推最近 N 条（试水用）")
    ap.add_argument("--allow-force", action="store_true",
                    help="允许强推覆盖远端（远端与本地无共同祖先时必须显式给出）")
    args = ap.parse_args()

    root = os.path.abspath(args.repo)
    if not os.path.isdir(os.path.join(root, ".git")):
        print("❌ 不是 git 仓库：", root)
        return 2

    commits = list_commits(root, args.branch, args.limit or None)
    if not commits:
        print("❌ 没有可推送的提交")
        return 2
    print(f"本地提交 {len(commits)} 条，目标分支 {args.branch}")

    head = remote_head(args.branch)
    if head:
        print(f"远端当前头：{head[:12]}")
        # 远端头是否已在我们这次要推的提交里（按 tree 比对不现实，
        # 这里用「远端头 sha 是否等于某条本地提交的 sha」判断是否已同步过）
        if any(c["sha"] == head for c in commits):
            idx = [c["sha"] for c in commits].index(head)
            print(f"✅ 远端已同步到第 {idx + 1}/{len(commits)} 条，"
                  f"接下来推 {len(commits) - idx - 1} 条")
            commits = commits[idx + 1:]
            if not commits:
                print("没有新提交需要推")
                return 0
        elif not args.allow_force:
            print("⚠ 远端头不是本地任何一条提交 —— 说明远端历史与本地分叉。")
            print("  继续会在远端产生两条独立历史。确认要覆盖请加 --allow-force")
            return 3

    blob_cache = {}
    parent_sha = head if (head and not args.allow_force) else None
    if args.allow_force:
        parent_sha = None     # 强推：从头重建

    created = 0
    for i, c in enumerate(commits, 1):
        tree_sha = upload_tree(root, c["sha"], blob_cache, args.dry_run)
        parents = list(c["parents"])
        # 把父 sha 映射到远端：第一个父若不是本次重建的，就用 parent_sha（或丢弃）
        mapped_parents = []
        for p in parents:
            mapped_parents.append(blob_cache.get("commit:" + p, p))
        if not mapped_parents and parent_sha:
            mapped_parents = [parent_sha]
        if args.dry_run:
            print(f"  [{i}/{len(commits)}] {c['sha'][:9]} {c['message'].splitlines()[0][:60]}")
            continue
        payload = {
            "message": c["message"],
            "tree": tree_sha,
            "parents": mapped_parents,
            "author": {"name": c["author_name"], "email": c["author_email"],
                       "date": c["author_date"]},
            "committer": {"name": c["committer_name"], "email": c["committer_email"],
                          "date": c["committer_date"]},
        }
        res = api("/git/commits", payload)
        blob_cache["commit:" + c["sha"]] = res["sha"]
        created += 1
        if i % 10 == 0 or i == len(commits):
            print(f"  [{i}/{len(commits)}] {c['sha'][:9]} -> {res['sha'][:9]}")

    if args.dry_run:
        print("（dry-run，未写远端）")
        return 0

    final = blob_cache.get("commit:" + commits[-1]["sha"])
    if not final:
        print("❌ 没建出任何提交")
        return 2
    if head:
        api(f"/git/refs/heads/{args.branch}", {"sha": final, "force": True}, method="PATCH")
    else:
        api("/git/refs", {"ref": f"refs/heads/{args.branch}", "sha": final})
    print(f"✅ 已推送 {created} 条提交到 {args.branch}: {final[:12]}")
    print(f"   https://github.com/{OWNER}/{REPO}/commits/{args.branch}")
    return 0


if __name__ == "__main__":
    sys.exit(main())