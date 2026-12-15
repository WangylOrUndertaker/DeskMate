"""核对远端 main 与本地工作区/本地 main 的差异。

两种模式，回答两个不同的问题：

    ① 内容模式（默认）：**远端 main 的每一个文件，与本地工作区是否一字不差？**
       判据是 blob sha 相等（`git hash-object` 本地 / Git Trees API 远端）。
       这是唯一能回答"我所有改动真的都上去了吗"的判据——因为本项目推送
       不走 `git push`，而是 Git Data API **全量覆盖**，远端提交历史与本地
       完全不同（历史根都不一样），所以 `git log` / `git status` 全都答不了。

    ② 标记模式（`--markers`）：过去那 11 条硬编码检查（petSize=110、
       已删 sizeRepeater 等）。**保留它**是因为那些是"实现特征"而非文件内容，
       文件整体比对通过也不代表某个具体改法没被改回去。

为什么两种都要（D-49 的延伸）：
    "本地脚本打印 ✅ 已同步" 是**被验对象自己说的话**（D-35）。
    远端到底有没有，只有从远端读回来才算数。

用法：
    python tools/test/check_remote.py             # 全量内容比对
    python tools/test/check_remote.py --markers   # 11 条实现特征
    python tools/test/check_remote.py --json
退出码：0 一致；1 有差异；2 无法获取远端。
"""
import base64
import json
import os
import subprocess
import sys
import urllib.parse
import urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

# 参数守卫在 tools/dev/ 下（同一份逻辑，四处复用）。这里显式加路径而不是
# 复制一份过去——复制就是第二处要同步的地方，而"四处口径不一致"正是 T-266 的成因。
sys.path.insert(0, os.path.join(ROOT, "tools", "dev"))
import _cliargs  # noqa: E402
REPO = "WangylOrUndertaker/DeskMate"
BRANCH = "main"

# 不上传到远端的路径（与 github_sync.py 的收集规则一致）
EXCLUDE_PREFIX = ("build-ninja/", "dist/", ".git/", "__pycache__/")
EXCLUDE_NAME = (".DS_Store",)


def git(*args):
    p = subprocess.run(["git"] + list(args), cwd=ROOT, capture_output=True,
                       text=True, encoding="utf-8", errors="replace")
    return p.returncode, (p.stdout or "").strip()


def token():
    # 令牌文件候选：新名优先，回退旧名（T-287 改名迁移）。
    # 与 tools/dev/sync-github.ps1 保持一致——那边是双查，这边原来只读旧名，
    # 于是"按 AI_WORK_GUIDE 新建了 deskmate-gh-token"的用户在这里会读到空串，
    # 表现为"未认证调用"，而不是报错，很难看出来（T-292 修）。
    home = os.path.join(os.environ.get("USERPROFILE", ""), ".workbuddy")
    for name in ("deskmate-gh-token", "spiritpet-gh-token"):
        path = os.path.join(home, name)
        if os.path.isfile(path):
            with open(path, "r", encoding="utf-8") as f:
                return f.read().strip()
    return ""


def api(url):
    headers = {"User-Agent": "deskmate-check", "Accept": "application/vnd.github+json"}
    tok = token()
    if tok:
        headers["Authorization"] = "Bearer %s" % tok
    req = urllib.request.Request(url, headers=headers)
    with urllib.request.urlopen(req, timeout=60) as r:
        return json.load(r)


def fetch(path):
    """取单个文件的文本内容（标记模式用）。"""
    url = ("https://api.github.com/repos/" + REPO + "/contents/"
           + urllib.parse.quote(path) + "?ref=" + BRANCH)
    req = urllib.request.Request(url, headers={"User-Agent": "deskmate-check"})
    with urllib.request.urlopen(req, timeout=30) as r:
        return base64.b64decode(json.load(r)["content"]).decode("utf-8", "replace")


def local_blobs():
    """{相对路径: blob sha}，取工作区实际内容（含未跟踪文件）。

    两个必须显式指定的开关，各自修一个真实的假差异（2026-12-13 实测）：

    ① `-c core.quotepath=false`
       本仓库 `core.quotepath` 未设（默认 true），`git ls-files` 会把中文路径
       输出成 `"docs/todo/\\345\\276\\205...md"` 这种**带引号的八进制转义形式**。
       它与远端返回的 UTF-8 路径永远匹配不上 → 报 7 个"只在远端有"，
       而实际那 7 个文件两边都在、内容也一致。**这是路径编码问题，不是内容问题。**

    ② `hash-object --no-filters`
       本机 `core.autocrlf=true` → 不带 `--no-filters` 时 `git hash-object` 会先
       把 CRLF 归一化成 LF 再算哈希（即"入库后的样子"）。
       但 `github_sync.py` 上传的是 `open(full, "rb")` 读到的**磁盘原始字节**，
       这里含 CRLF → 远端 blob 记录的是原始字节的哈希。
       两者口径不同 → 报 83 个"内容不同"，而实际一个字都没差。
       **判据必须与被比对的那一方用同一把尺子**：远端存原始字节，
       本地就得算原始字节。

    修之前我先怀疑过网络与仓库损坏，实际是这个函数自己写错了。
    与 T-258 同源：**名字对、语义错** —— 函数叫 `local_blobs()`，取值却是
    "按 git 入库口径算出来的 blob"，与远端"按上传口径算出来的 blob"不是一回事。
    """
    code, out = git("-c", "core.quotepath=false", "ls-files",
                    "--cached", "--others", "--exclude-standard")
    if code != 0:
        return {}
    result = {}
    for rel in out.splitlines():
        rel = rel.strip()
        if not rel:
            continue
        if rel.startswith(EXCLUDE_PREFIX) or os.path.basename(rel) in EXCLUDE_NAME:
            continue
        if not os.path.isfile(os.path.join(ROOT, rel)):
            continue
        c, sha = git("hash-object", "--no-filters", "--", rel)
        if c == 0 and sha:
            result[rel.replace("\\", "/")] = sha
    return result


def remote_blobs():
    tree = api("https://api.github.com/repos/%s/git/trees/%s?recursive=1" % (REPO, BRANCH))
    if "tree" not in tree:
        raise RuntimeError("返回里没有 tree：%s" % json.dumps(tree)[:200])
    if tree.get("truncated"):
        raise RuntimeError("tree 被截断（文件过多），本脚本需改为分批比对")
    result = {}
    for item in tree["tree"]:
        if item.get("type") != "blob":
            continue
        rel = item["path"]
        if rel.startswith(EXCLUDE_PREFIX):
            continue
        result[rel] = item["sha"]
    return result


def run_content_check(as_json):
    try:
        remote = remote_blobs()
    except Exception as exc:
        print("❌ 无法获取远端 tree：%s" % exc)
        return 2
    local = local_blobs()

    only_local = sorted(set(local) - set(remote))
    only_remote = sorted(set(remote) - set(local))
    differs = sorted(k for k in (set(local) & set(remote)) if local[k] != remote[k])

    if as_json:
        print(json.dumps({"only_local": only_local, "only_remote": only_remote,
                          "content_differs": differs}, ensure_ascii=False, indent=2))
        return 0 if not (only_local or only_remote or differs) else 1

    print("[远端内容核对] %s@%s —— 按 blob sha 比，与提交历史无关" % (REPO, BRANCH))
    print("  本地 %d 个文件 / 远端 %d 个文件" % (len(local), len(remote)))
    print()
    if not (only_local or only_remote or differs):
        print("✅ 内容完全一致：远端每个文件都与本地工作区一字不差")
        return 0

    for title, items, mark in (("只在本地有（远端缺）", only_local, "+"),
                               ("只在远端有（本地缺）", only_remote, "-"),
                               ("两边都有但内容不同", differs, "~")):
        if not items:
            continue
        print("⚠️  %s：%d 个" % (title, len(items)))
        for p in items[:40]:
            print("   %s %s" % (mark, p))
        if len(items) > 40:
            print("   ... 另有 %d 个" % (len(items) - 40))
        print()

    print("处理：.\\tools\\dev\\sync-github.ps1 会把**当前工作区**全量覆盖到远端。")
    return 1


def run_marker_check():
    """实现特征清单（原有能力，保留）。

    判据是"远端源码里有没有这段实现"。**只看代码行，不看注释**——否则我自己
    写的"某函数已删除"的说明性注释会让断言永远 PASS（2026-12-14 踩过）。
    """
    checks = []

    m = fetch("ui/qml/Main.qml")
    line = [l for l in m.splitlines() if "petSize:" in l]
    checks.append(("Main.qml petSize 固定为 110", bool(line) and "110" in line[0]))

    c = fetch("ui/qml/ChatPanel.qml")
    checks.append(("ChatPanel 有 id: chatPendingImages", "id: chatPendingImages" in c))
    # 2026-12-14：发图入口收敛为输入框 Ctrl+V 一个，原生选图对话框整条链路删除。
    # 原来是断言"走 C++ pickImageFile"，那个断言看着像功能检查，其实只查源码字符串，
    # 而 pickImage() 在 QML 里早已 0 调用点——它替一个死函数打了很久的 PASS。
    #
    # 注意必须剥离注释再判断：删除后我在 ChatPanel.qml 里写了注释说明"pickImage 已删"，
    # 直接 `"pickImage(" in c` 会被自己的注释绊倒，断言永远 PASS（就是上面那个坑的翻版）。
    code_only = "\n".join(l.split("//")[0] for l in c.splitlines())
    checks.append(("ChatPanel 已无 pickImage 调用（发图只走粘贴）", "pickImage" not in code_only))
    checks.append(("ChatPanel 有 saveClipboardImage 粘贴入口", "saveClipboardImage" in c))
    checks.append(("ChatPanel 未 import Qt.labs.platform",
                   not any(l.strip().startswith("import Qt.labs.platform")
                           for l in c.splitlines())))
    checks.append(("ChatPanel 图片丢失占位", "图片已不在本地" in c))

    s = fetch("ui/qml/SettingsPanel.qml")
    checks.append(("SettingsPanel 已无 sizeRepeater", "sizeRepeater" not in s))
    checks.append(("SettingsPanel 已无 llmDropArea", "llmDropArea" not in s))

    w = fetch("platform/WindowDragHelper.cpp")
    checks.append(("WindowDragHelper 已无 kMinVisiblePx", "kMinVisiblePx" not in w))

    e = fetch("features/conversation/ConversationExtension.cpp")
    checks.append(("ConversationExtension 有 sendMessageWithImages",
                   "sendMessageWithImages" in e))
    # 同上：只看代码行，不看注释（本次删除后在原处留了说明性注释）
    e_code = "\n".join(l.split("//")[0] for l in e.splitlines())
    checks.append(("ConversationExtension 已无 pickImageFile", "pickImageFile" not in e_code))
    checks.append(("ConversationExtension 已不再依赖 Win32 对话框头",
                   "commdlg.h" not in e_code))

    p = fetch("core/PetEngine.cpp")
    checks.append(("PetEngine 有 resetPositionToCenter", "resetPositionToCenter" in p))
    checks.append(("PetEngine 已无 kSizeCycle", "kSizeCycle" not in p))

    ok = 0
    for name, passed in checks:
        print(("  PASS  " if passed else "  FAIL  ") + name)
        ok += 1 if passed else 0
    print()
    print("%d/%d 项远端实现特征符合预期" % (ok, len(checks)))
    return 0 if ok == len(checks) else 1


def main():
    bad = _cliargs.reject_unknown(sys.argv, allow_flags=("--markers", "--json"),
                                 script_name="check_remote.py", max_positional=0)
    if bad:
        return bad
    if "--markers" in sys.argv:
        return run_marker_check()
    return run_content_check("--json" in sys.argv)


if __name__ == "__main__":
    sys.exit(main())