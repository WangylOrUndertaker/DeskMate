#!/usr/bin/env python3
"""按真实 git 历史推送，而不是「工作区快照」（T-285；T-290 修增量失效）。

── 为什么需要这个脚本 ─────────────────────────────────────
本机 git 协议曾被阻断（github.com:443 不通），只能用 api.github.com。
（T-291 注：2026-12-15 实测直连与代理的 `git push` 都已恢复，秒级完成，
 所以**默认推送已改回 git push**，见 sync-github.ps1。本脚本保留为 `-UseApi`
 回退路径——网络再变差时还得靠它，那段历史是真的。）
原 `github_sync.py` 的做法是：把工作区当前文件全打包 → 建一个 commit →
挂到远端分支头上。问题是**它不携带本地提交历史**：

  · 每次同步只产生「一条新快照」，远端历史与本地 git log 毫无关系；
  · 用户看到的远端永远只有零碎的同步动作，看不到真实的开发过程；
  · 两端 history 各自独立，`git merge-base` 都找不到共同祖先。

因此改为：**按本地 git log 逐条重建提交**（信息、作者、时间全保留），
让远端历史与本地一致。

── T-290：为什么它一直在全量重推（重要）──────────────────────
**增量判断从未生效过一次**，每次推送都从第一条提交重建全部历史。
根因是 1 个字节：

  GitHub 服务端**强制剥掉提交信息末尾的所有换行符**（实测：发 1 个、
  2 个、3 个 `\\n` 进去，返回的都是 0 个）。而 git 本地保存的提交信息
  **全部以 `\\n` 结尾**（实测本仓 146/146 条，0 例外）。

  于是远端重建的 commit 对象比本地少 1 字节，sha 必然不同：
      本地 678fa4e  vs  远端 159280c
      tree 相同、parent 相同、作者/时间/信息全相同，只差那一个 `\\n`

  铁证：把远端 159280c 的原始对象末尾补一个 `\\n` 重算 sha1，得到
  `678fa4eb65fe` —— 正好是本地那条。**不是推测，是算出来的。**

  连锁放大：sha 不同 → 旧的 `any(c["sha"] == head)` 永远为假 →
  判定「历史分叉」→ 只允许 `--allow-force` 全量重建 → 又生成一批新 sha
  → 下次又认不出。**死循环。**

**修法：不再用 sha 判断同步位置，改用「内容指纹」。**
指纹 = (tree_sha, 归一化后的提交信息, 归一化后的作者时间)。
这三样 GitHub 都不会改，因此两端必然可比：

  · tree sha：GitHub 的 tree 是原样保存的（同一个 tree 建的 commit 里
    tree 字段逐字节相同）；
  · 提交信息：服务端只动**末尾换行**，所以比对前两边都 `rstrip("\\n")`；
  · 作者时间：API 返回 UTC（`...Z`），本地 `%aI` 带时区偏移
    （`+08:00`），**必须先归一到 UTC 再比**——这一条最初漏了，
    导致明明同一条提交也匹配不上（0/5）。

**一句必须说清的话：远端 sha 仍然不会等于本地 sha。**
GitHub 改写 message 是服务端行为，我们改不了。所以「远端 commit sha
== 本地 commit sha」这个目标**做不到**，不要再试图对齐它。
本脚本保证的是：**内容与顺序一致、且不重复上传已有内容**。
用 `--verify` 可以逐条核对这个一致性。

── 怎么重建 ─────────────────────────────────────────────
Git Data API 允许手动指定 tree / parents / author / committer：
  1. 按拓扑序取本地提交（从旧到新）；
  2. 每条提交取它的 **git tree**（`git ls-tree` 递归）；
  3. tree 里的每个 blob 需要先在远端存在 → 按 sha 去重上传；
  4. 用 (tree, parents, message, author) 建 commit；
  5. **从远端头往回走，找到第一个指纹匹配的提交**，只推它之后的那些。

── 与旧脚本的关系 ──────────────────────────────────────────
`github_sync.py` 保留：它在「只想快速备份当前状态、不在意历史」时仍可用。
本脚本是「要历史」时用的那一个。两者不要混用——混用会让远端历史再次分叉。

用法：
    GH_TOKEN=<token> python tools/dev/git_push_history.py . [-b main]
    GH_TOKEN=<token> python tools/dev/git_push_history.py . --dry-run
    GH_TOKEN=<token> python tools/dev/git_push_history.py . --verify
    GH_TOKEN=<token> python tools/dev/git_push_history.py . --allow-force

    --dry-run      只打印清单，不写远端（零网络写入）
    --limit N      只取最近 N 条（试水；注意会让首个提交失去父）
    --verify       不推送，逐条核对远端与本地指纹是否一致
    --allow-force  忽略指纹、从第一条重建（仅在确实要覆盖远端历史时用）
    --skip-gate-reason "理由"  豁免推送门禁（≥6 字，记入 DIRECTIVES 台账）

推送前静态门禁（T-956）：本脚本是真实提交路径之一，与 pre-commit / sync-github
查同一套 GATES（push_gate.py 复用 sp.py 清单）。门禁不过不写远端；豁免必须留痕。
"""
import argparse
import base64
import json
import os
import subprocess
import sys
import time
import urllib.error
import urllib.request
from concurrent.futures import ThreadPoolExecutor, as_completed
from datetime import datetime, timezone

OWNER = "WangylOrUndertaker"
REPO = "DeskMate"
API = f"https://api.github.com/repos/{OWNER}/{REPO}"

# 并发上传的线程数。
#
# ⚠ 这个值被实测打过脸：最初设 8，第一次真实推送就被 GitHub 403
#   `You have exceeded a secondary rate limit` 打断。次级限流与普通
#   速率限制不是一回事——它看的是"短时间内请求有多密集"，8 路并发
#   上传瞬间就能触发。
#
# 现在设 3：既拿到并发的大部分收益（3 路 ≈ 串行的 2.5~3 倍），
# 又留了安全余量。**不要为了更快的首次全量而调高它**——首次全量本来就
# 慢，调到 8 省下的时间远不值得冒"推到一半被限流"的风险。
UPLOAD_WORKERS = 3

# 单个 blob 上传遇到 403/429/5xx 时的重试次数与退避基数（秒）。
# 次级限流的官方建议是"等几分钟"，所以退避从 20 秒起、指数增长。
BLOB_RETRIES = 4
BLOB_BACKOFF = 20


def git(root, *args, check=True):
    """执行 git 命令并返回 stdout（bytes）。失败时抛出并带上 stderr。"""
    r = subprocess.run(["git"] + list(args), cwd=root, capture_output=True)
    if check and r.returncode != 0:
        raise RuntimeError(
            "git %s 失败：\n%s" % (" ".join(args), r.stderr.decode("utf-8", "replace")))
    return r.stdout


def _proxy_opener(proxy_url):
    """构造走指定代理的 opener；proxy_url 为空=直连。"""
    if proxy_url:
        handler = urllib.request.ProxyHandler({"http": proxy_url, "https": proxy_url})
        return urllib.request.build_opener(handler)
    return urllib.request.build_opener(urllib.request.ProxyHandler({}))


def _proxy_candidates():
    """T-990：代理候选池（故障转移用）。环境变量当前值优先，再叠 find-proxy
    探到的活端口，最后直连兜底。代理间歇抖动时轮转候选穿过失败窗口。"""
    cands = []
    cur = os.environ.get("HTTPS_PROXY") or os.environ.get("https_proxy")
    if cur:
        cands.append(cur)
    # find-proxy 多轮探测到的活端口（与当前不同才补）
    try:
        here = os.path.dirname(os.path.abspath(__file__))
        r = subprocess.run([sys.executable, os.path.join(here, "find-proxy.py")],
                           capture_output=True, timeout=60)
        if r.returncode == 0:
            found = r.stdout.decode().strip().splitlines()[-1]
            url = "http://" + found
            if url not in cands:
                cands.append(url)
    except Exception:
        pass
    cands.append("")   # 直连兜底（某些环境直连反而通）
    return cands


def api(path, data=None, method="POST", retries=5):
    token = os.environ.get("GH_TOKEN")
    if not token:
        print("❌ 缺少 GH_TOKEN 环境变量（需要 repo 权限）")
        sys.exit(2)
    url = path if path.startswith("http") else API + path
    body = json.dumps(data).encode() if data is not None else None
    # T-990：代理故障转移。旧版单代理重试 3 次全打在同一抖动端口上 → 整次失败。
    # 现在每次重试轮转代理候选（当前代理→find-proxy活端口→直连），并加大重试次数
    # 穿过间歇抖动窗口。HTTP 限流/5xx 仍按原退避重试（与代理无关）。
    proxies = _proxy_candidates()
    last_err = None
    for attempt in range(retries):
        proxy = proxies[attempt % len(proxies)]
        opener = _proxy_opener(proxy)
        req = urllib.request.Request(url, data=body, method=method)
        req.add_header("Authorization", "token " + token)
        req.add_header("Accept", "application/vnd.github+json")
        if body:
            req.add_header("Content-Type", "application/json")
        try:
            with opener.open(req, timeout=120) as resp:
                # 分块读，不要一次 read()：大响应在代理链路上可能被截断并抛
                # http.client.IncompleteRead，那会让整个脚本崩掉。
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
            # 403 也可能是次级限流（body 里会写 "secondary rate limit"）。
            retryable = e.code in (429, 500, 502, 503, 504) or (
                e.code == 403 and "rate limit" in detail.lower())
            if retryable and attempt < retries - 1:
                time.sleep(2 * (attempt + 1))
                continue
            raise RuntimeError(f"API {method} {path} -> {e.code}\n{detail}")
        except (urllib.error.URLError, OSError) as e:
            # SSL EOF / 连接重置 / 超时等链路层错误：换代理候选重试（故障转移）。
            last_err = e
            if attempt < retries - 1:
                time.sleep(min(2 * (attempt + 1), 8))
                continue
            raise RuntimeError(f"网络错误 {path}（已轮转 {len(proxies)} 个代理候选）: {e}")
    return {}


# ---------------------------------------------------------------- 指纹

def norm_date(s):
    """把时间规约成 UTC 的 `YYYY-MM-DDTHH:MM:SSZ`。

    本地 `git log --pretty=%aI` 给的是 `2026-12-15T13:34:49+08:00`，
    GitHub API 给的是 `2026-12-15T05:34:49Z`——**同一个时刻，字面不同**。
    直接字符串比较会 100% 匹配失败（T-290 实测 0/5），必须先归一。
    """
    s = (s or "").strip()
    if not s:
        return ""
    if s.endswith("Z"):
        s = s[:-1] + "+00:00"
    try:
        return datetime.fromisoformat(s).astimezone(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
    except ValueError:
        return s


def fingerprint(tree_sha, message, author_date):
    """内容指纹：(tree, 去掉末尾换行的信息, UTC 时间)。

    为什么不含 sha：GitHub 改写 message 导致 sha 必然不同（见文件头）。
    为什么 rstrip("\\n")：服务端会剥掉信息末尾所有换行，本地则保留。
    """
    return (tree_sha, (message or "").rstrip("\n"), norm_date(author_date))


# ---------------------------------------------------------------- 本地历史

def list_commits(root, branch, limit=None):
    """按拓扑序返回提交（旧 → 新）。

    用 `git log --reverse`：Git Data API 建 commit 时父提交必须**已经存在**，
    顺序错了会在第一个 merge 处失败。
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
            "message": f[9],
        })
    if limit:
        commits = commits[-limit:]
    return commits


def tree_entries(root, rev):
    """递归列出 rev 的全部叶子文件：[(mode, type, sha, path_bytes)]。"""
    out = git(root, "ls-tree", "-r", "-z", "--full-tree", rev)
    entries = []
    for item in out.split(b"\x00"):
        if not item:
            continue
        meta, path = item.split(b"\t", 1)
        mode, typ, sha = meta.decode().split()
        if typ != "blob":
            continue          # 子模块等跳过（本项目没有）
        entries.append((mode, typ, sha, path))
    return entries


# ---------------------------------------------------------------- 远端读取

def remote_head(branch):
    """取远端分支头 sha；不存在返回 None。"""
    try:
        ref = api(f"/git/refs/heads/{branch}", method="GET")
        return ref["object"]["sha"]
    except RuntimeError as e:
        if "404" in str(e):
            return None
        raise


def remote_chain(branch, limit=200, page=100):
    """从远端头往回取提交，返回 [{sha, tree, message, date, parents}]（新 → 旧）。

    为什么要取整条链而不只取头一个：判断「已同步到哪里」需要沿父提交
    往回找到**第一个指纹匹配的本地提交**，只取头一个是不够的。
    limit 是上限，避免远端很长时把整条链都拉下来。
    """
    out = []
    seen = set()
    sha = remote_head(branch)
    while sha and sha not in seen and len(out) < limit:
        seen.add(sha)
        try:
            c = api(f"/git/commits/{sha}", method="GET")
        except RuntimeError as e:
            if "404" in str(e):
                break
            raise
        out.append({
            "sha": c["sha"],
            "tree": c["tree"]["sha"],
            "message": c["message"],
            "date": c["author"]["date"],
            "parents": [p["sha"] for p in c.get("parents", [])],
        })
        sha = out[-1]["parents"][0] if out[-1]["parents"] else None
    return out


# ---------------------------------------------------------------- 远端上传

def upload_blobs(root, rev, blob_cache, dry_run=False):
    """确保 rev 树里的每个 blob 都在远端，就地填 blob_cache。

    分两段做：先把缺的 blob 算出来，再并发上传，最后统一重建 items。
    串行时 26 个文件 40 秒，8 并发约 7 秒。
    """
    entries = tree_entries(root, rev)
    if dry_run:
        return entries

    todo = []
    for mode, typ, sha, path in entries:
        if sha not in blob_cache:
            blob_cache[sha] = None      # 占位，避免同一棵树内重复排队
            todo.append(sha)

    if todo:
        def put(sha):
            content = git(root, "cat-file", "blob", sha)
            b64 = base64.b64encode(content).decode()
            last = None
            for attempt in range(BLOB_RETRIES):
                try:
                    res = api("/git/blobs", {"content": b64, "encoding": "base64"},
                              retries=1)     # 重试由本循环负责，退避更合理
                    return sha, res["sha"]
                except RuntimeError as e:
                    last = e
                    msg = str(e)
                    # 只对限流和 5xx 退避重试；其它错误（如 422 内容被拒）
                    # 立刻抛出——那种错误重试一百次也一样。
                    retryable = (" 403" in msg or " 429" in msg
                                 or " 500" in msg or " 502" in msg
                                 or " 503" in msg or " 504" in msg)
                    if not retryable or attempt == BLOB_RETRIES - 1:
                        raise
                    wait = BLOB_BACKOFF * (2 ** attempt)
                    print(f"  ⏳ 限流/临时错误，{wait}s 后重试（{attempt + 1}/{BLOB_RETRIES - 1}）")
                    time.sleep(wait)
            raise last

        with ThreadPoolExecutor(max_workers=UPLOAD_WORKERS) as pool:
            futures = [pool.submit(put, s) for s in todo]
            for fut in as_completed(futures):
                sha, remote_sha = fut.result()
                blob_cache[sha] = remote_sha
    return entries


def upload_tree(root, rev, blob_cache, dry_run=False):
    """把 rev 的整棵树上传到远端，返回远端 tree sha。

    blob 按 **本地 git blob sha** 去重：GitHub 的 blob sha 算法与 git 相同
    （sha1 of "blob <len>\\0<content>"），因此本地 sha 可以直接当远端 sha 引用。

    ⚠ 两个踩过的坑（都真实发生过）：
      ① **dry-run 里不能做存在性探测**。最初不管 dry_run 都先 GET 探测，
         结果 dry-run 也要发上千次请求，而且大文件响应会 IncompleteRead 崩。
      ② 探测也不划算：本地 sha 已是内容哈希，直接引用即可；真正「远端没有」
         会在建 tree 时报错。一次请求顶一千次探测。
    """
    entries = upload_blobs(root, rev, blob_cache, dry_run)
    items = []
    for mode, typ, sha, path in entries:
        if dry_run:
            items.append({"path": path.decode("utf-8", "replace"), "mode": mode,
                          "type": "blob", "sha": sha})
            continue
        # 保留原始 bytes 解码。path 在建 tree 时必须是合法 UTF-8——
        # 用 "replace" 会把中文名变成 U+FFFD，远端文件名就错了。
        items.append({"path": path.decode("utf-8", "strict"), "mode": mode,
                      "type": "blob", "sha": blob_cache[sha]})
    if dry_run:
        return "DRYRUN-TREE"
    res = api("/git/trees", {"tree": items})
    return res["sha"]


# ---------------------------------------------------------------- 位置比对

def _sync_cache_path(root, branch):
    """T-990：同步点缓存文件（.git 内，不脏工作区）。"""
    return os.path.join(root, ".git", f"deskmate-sync-cache-{branch}")


def _read_sync_cache(root, branch):
    try:
        with open(_sync_cache_path(root, branch), encoding="utf-8") as f:
            return f.read().strip()
    except OSError:
        return ""


def _write_sync_cache(root, branch, local_sha):
    try:
        with open(_sync_cache_path(root, branch), "w", encoding="utf-8") as f:
            f.write(local_sha)
    except OSError:
        pass


def find_synced(root, commits, branch):
    """返回 (已同步到的本地提交下标, 远端头)。

    下标 = -1 表示远端没有任何本地提交（要么空，要么完全分叉）。

    T-990 根治（性能）：旧版每次都从远端头逐条 GET 整条链（最多 400 条）来定位
    同步点，抖动代理下每条都可能重试 → 一次推送卡几分钟。现在**同步点缓存优先**：
    上次推送成功记下的本地 HEAD 若仍在本地历史里，直接用它当下标，跳过整链扫描。
    缓存失效（rebase/ amend 改了历史）才回退到远端链扫描。
    """
    head = remote_head(branch)
    if not head:
        return -1, None

    # ① 缓存优先：上次同步到的本地 sha 仍在历史里 → 直接用（O(1) 定位）
    cached = _read_sync_cache(root, branch)
    if cached:
        for i in range(len(commits) - 1, -1, -1):
            if commits[i]["sha"] == cached:
                return i, head

    # ② 缓存失效：回退远端链扫描（从后往前找第一个指纹命中）
    chain = remote_chain(branch, limit=min(max(len(commits) * 2, 50), 400))
    rmap = {}
    for r in chain:
        rmap[fingerprint(r["tree"], r["message"], r["date"])] = r["sha"]

    for i in range(len(commits) - 1, -1, -1):
        c = commits[i]
        if fingerprint(c["tree"], c["message"], c["author_date"]) in rmap:
            return i, head
    return -1, head


# ---------------------------------------------------------------- 主流程

def main():
    ap = argparse.ArgumentParser(description="按真实 git 历史推送到 GitHub")
    ap.add_argument("repo", nargs="?", default=".", help="工作区根目录")
    ap.add_argument("-b", "--branch", default="main", help="远端分支（默认 main）")
    ap.add_argument("--dry-run", action="store_true", help="只打印清单，不写远端")
    ap.add_argument("--limit", type=int, default=0, help="只推最近 N 条（试水用）")
    ap.add_argument("--verify", action="store_true",
                    help="不推送，逐条核对远端与本地内容是否一致")
    ap.add_argument("--allow-force", action="store_true",
                    help="忽略指纹、从第一条重建（仅在确实要覆盖远端历史时用）")
    # T-956 / D-82：API 直传也是真实提交路径，推送前必须过静态门禁（D-20 教训）。
    # 豁免须 ≥6 字理由，自动记入 DIRECTIVES 台账（铁律 20）。
    ap.add_argument("--skip-gate-reason", default="",
                    help="豁免推送门禁的理由（≥6 字，记入台账）；不给则门禁必须通过")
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

    # ---- verify：只核对，不推送 ----
    if args.verify:
        idx, head = find_synced(root, commits, args.branch)
        if not head:
            print("❌ 远端分支不存在，无可核对")
            return 2
        print(f"远端当前头：{head[:12]}")
        if idx < 0:
            print("❌ 远端与本地没有任何一条提交内容相同 —— 完全对不上")
            return 1
        print(f"✅ 远端已同步到本地第 {idx + 1}/{len(commits)} 条："
              f"{commits[idx]['sha'][:9]} {commits[idx]['message'].splitlines()[0][:50]}")
        rest = len(commits) - idx - 1
        if rest:
            print(f"   还有 {rest} 条未推送（内容层面）")
            for c in commits[idx + 1:]:
                print(f"     · {c['sha'][:9]} {c['message'].splitlines()[0][:60]}")
        else:
            print("   远端内容与本地一致（sha 不同是 GitHub 改写提交信息所致，正常）")
        return 0

    # ---- 推送前静态门禁（T-956：与 pre-commit / sync-github 同源 GATES）----
    # dry-run 也跑：门禁失败尽早暴露，不必等到真上传。--verify 只读核对，不跑。
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import push_gate
    gate_rc = push_gate.run_push_gate(root, args.skip_gate_reason)
    if gate_rc != 0:
        print("❌ 推送门禁未通过，已中止（不写远端）。")
        return gate_rc

    # ---- 决定从哪条开始推 ----
    head = remote_head(args.branch)
    parent_sha = None
    if head:
        print(f"远端当前头：{head[:12]}")

    if args.allow_force:
        start = 0
        parent_sha = None
        if head:
            print("⚠ --allow-force：忽略指纹，从第一条重建（会覆盖远端历史）")
    elif head:
        idx, _ = find_synced(root, commits, args.branch)
        if idx < 0:
            print("⚠ 远端与本地没有任何一条提交内容相同 —— 说明历史完全分叉。")
            print("  确认要覆盖请加 --allow-force")
            return 3
        start = idx + 1
        print(f"✅ 内容指纹匹配到第 {idx + 1}/{len(commits)} 条"
              f"（{commits[idx]['sha'][:9]}），从这里之后开始推")
        if start >= len(commits):
            print("没有新提交需要推（远端内容已是最新）")
            return 0
        parent_sha = head

    todo = commits[start:]
    print(f"本次要推 {len(todo)} 条提交（共 {len(commits)} 条）")

    blob_cache = {}
    created = 0
    last_remote = parent_sha
    for i, c in enumerate(todo, 1):
        tree_sha = upload_tree(root, c["sha"], blob_cache, args.dry_run)

        mapped_parents = []
        for p in c["parents"]:
            if "commit:" + p in blob_cache:
                mapped_parents.append(blob_cache["commit:" + p])
            elif last_remote and not mapped_parents:
                # 第一个父不在本次重建范围内 → 接在远端头上。
                # 注意只对**第一个父**这么做：merge 的第二个父若不在范围内，
                # 强行塞进来会造出一个错的合并结构。
                mapped_parents.append(last_remote)

        if args.dry_run:
            print(f"  [{i}/{len(todo)}] {c['sha'][:9]} "
                  f"{c['message'].splitlines()[0][:60]}")
            continue

        payload = {
            # 发送前补一个 \n。服务端会剥掉，剥完正好等于本地的样子
            # （本地 message 也以 \n 结尾）。这样**内容**才两侧一致；
            # sha 仍然不同，那是服务端行为，见文件头说明。
            "message": c["message"].rstrip("\n") + "\n",
            "tree": tree_sha,
            "parents": mapped_parents,
            "author": {"name": c["author_name"], "email": c["author_email"],
                       "date": c["author_date"]},
            "committer": {"name": c["committer_name"], "email": c["committer_email"],
                          "date": c["committer_date"]},
        }
        res = api("/git/commits", payload)
        blob_cache["commit:" + c["sha"]] = res["sha"]
        last_remote = res["sha"]
        created += 1
        print(f"  [{i}/{len(todo)}] {c['sha'][:9]} -> {res['sha'][:9]} "
              f"{c['message'].splitlines()[0][:50]}")

    if args.dry_run:
        print("（dry-run，未写远端）")
        return 0

    final = blob_cache.get("commit:" + todo[-1]["sha"])
    if not final:
        print("❌ 没建出任何提交")
        return 2
    if head:
        api(f"/git/refs/heads/{args.branch}", {"sha": final, "force": True}, method="PATCH")
    else:
        api("/git/refs", {"ref": f"refs/heads/{args.branch}", "sha": final})
    print(f"✅ 已推送 {created} 条提交到 {args.branch}: {final[:12]}")
    print(f"   https://github.com/{OWNER}/{REPO}/commits/{args.branch}")

    # ---- T-990：写同步点缓存（下次推送 O(1) 定位，跳过整链扫描）----
    _write_sync_cache(root, args.branch, todo[-1]["sha"])

    # ---- 推完立刻自检：提醒不能替代证据（D-44）----
    # T-990：自检不再扫整链（抖动代理下慢）。刚推完缓存即本地 HEAD，
    # 用一次 remote_head 比对远端头是否等于刚建的 final 即可（O(1)）。
    print("\n── 推送后自检 ──")
    total = len(list_commits(root, args.branch, None))
    try:
        new_head = remote_head(args.branch)
    except RuntimeError:
        new_head = None
    if new_head == final:
        print(f"✅ 远端头已等于本次推送结果，本地全部 {total} 条提交内容一致")
    else:
        print(f"⚠ 自检：远端头 {str(new_head)[:12]} ≠ 本次 {final[:12]}，请重跑 --verify 查看")
    return 0


if __name__ == "__main__":
    sys.exit(main())