"""核对远端 main 的关键改动是否真的上传成功。

为什么需要：本环境 `git push` 走不通，同步走 Git Data API 全量上传。
只看脚本打印"已同步"不够——要读回真实文件内容确认关键标记存在/不存在。
"""
import base64
import json
import urllib.parse
import urllib.request

REPO = "WangylOrUndertaker/Spirit-Pet"


def fetch(path):
    url = ("https://api.github.com/repos/" + REPO + "/contents/"
           + urllib.parse.quote(path) + "?ref=main")
    req = urllib.request.Request(url, headers={"User-Agent": "spiritpet-check"})
    with urllib.request.urlopen(req, timeout=30) as r:
        return base64.b64decode(json.load(r)["content"]).decode("utf-8", "replace")


def main():
    checks = []

    m = fetch("ui/qml/Main.qml")
    line = [l for l in m.splitlines() if "petSize:" in l]
    checks.append(("Main.qml petSize 固定为 110",
                   bool(line) and "110" in line[0]))

    c = fetch("ui/qml/ChatPanel.qml")
    checks.append(("ChatPanel 有 id: chatPendingImages", "id: chatPendingImages" in c))
    checks.append(("ChatPanel 走 C++ pickImageFile", "pickImageFile" in c))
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

    p = fetch("core/PetEngine.cpp")
    checks.append(("PetEngine 有 resetPositionToCenter", "resetPositionToCenter" in p))
    checks.append(("PetEngine 已无 kSizeCycle", "kSizeCycle" not in p))

    ok = 0
    for name, passed in checks:
        print(("  PASS  " if passed else "  FAIL  ") + name)
        ok += 1 if passed else 0
    print()
    print("%d/%d 项远端内容符合预期" % (ok, len(checks)))
    return 0 if ok == len(checks) else 1


if __name__ == "__main__":
    raise SystemExit(main())
