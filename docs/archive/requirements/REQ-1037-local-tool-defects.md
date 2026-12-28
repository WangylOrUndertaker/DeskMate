# REQ-1037 本地命令与文件读取五处缺陷修复（待办提参 id / 写入文件裸文件名 / 空文件读取 / 大文档续读 / 工具压制不残留）

> 状态：已交付（T-1037 / D-142）
> 优先级：P1（P0~P1000，分级规则见 [ROADMAP](../ROADMAP.md)）
> 来源：D-142（用户指令，见 [DIRECTIVES](../../DIRECTIVES.md)）
> 对应任务：T-1037（见 [TASKS](../TASKS.md)）

---

## 1. 背景与问题

用户转来「其他 AI 检查出的」5 条缺陷，要求「你可以判断一下，不一定是问题，如果是问题你就按照它的描述去修复吧」。逐条核实，**5 条全部真实存在**：

1. **`/完成待办`、`/删待办` 本地命令必失败**：`core/AppCore.cpp` 注册 `complete_todo`/`remove_todo` 时，本地提参参数名写成字面量 `"nl"`（`ctParam.insert("name","nl")`），而 handler 读的是 `args["id"]`。本地 `/完成待办 3` 经 `CapabilityBus::extractArgs` 得到 `args["nl"]="3"`，handler 永远拿不到 id，只回「要完成哪一条？请先用 /查待办 看 id。」；AI 走 `paramsJson`（声明的是 `id`）所以不受影响。
2. **`/写入文件 结果.txt 内容` 调不通**：`CapabilityBus::extractArgs` 的 `path` 正则只认盘符路径、UNC、引号包裹；`write_file` 明明支持纯文件名落用户文件目录，却提取不到裸文件名/相对路径 → `/写入文件 报告.txt 你好` 的 `path` 为空，回「请给出文件名（保存到默认目录）或绝对路径，如 /写入文件 结果.txt」；`write_file` 的参数 `kind` 也写成了只认绝对路径的 `path`，与写文件能力不匹配。
3. **空文件读取报错**：`LocalFilesExtension::read_file` 文本分支在 `total = fi.size()` 后直接 `if (offset >= total)` 返回 `kOffsetBeyond`；0 字节文件 `0 >= 0` 成立 → 读一个空 txt 得到「offset 超出文件大小（文件共 0 字节，收到 offset=0）」，而不是返回空内容。
4. **文档（docx/xlsx/pptx/pdf）分段续读实际最多只能读 256KB**：文档分支每次调 `extractDocumentText(path, suffix, kMaxReadBytes)`，抽取本身截到 256KB，返回的 `totalChars` 是截断后的长度；正文超过 256KB 时用 `offset` 往后读会在 `offset >= totalChars` 处报「offset 超出文档正文长度」——「按字符分段续读」对大文档不成立。
5. **对话 `m_suppressTools` 跨消息残留**：`ConversationExtension::sendMessageWithAttachments` 只在「纯文本、无图无附件、已配 AI」分支刷新 `m_suppressTools = isNegationOrQuery(trimmed)`；如果上一条是询问句（如「这个是什么意思」，suppress=true），下一条带图片或附件的消息不会重新计算，于是这一轮给模型的 tools 为空，工具全部不可用。

## 2. 目标

做成后：

1. `/完成待办 <id>`、`/删待办 <id>` 本地命令真实完成/删除待办，AI 走 function calling 不受影响。
2. `/写入文件 报告.txt 你好`、`/写入文件 子目录/notes.txt 内容` 这类纯文件名/相对路径可写入用户文件目录；带绝对路径/引号包裹路径照旧；小数等非文件名不误判。
3. 读 0 字节文本文件返回空内容（`ok=true`）；`offset>0` 仍如实报越界。
4. 超过 256KB 的 docx/xlsx/pptx/pdf 可按字符 `offset/limit` 真正分段续读到末尾，`totalChars` 为完整字符数；默认首段与单次上限不变（262144 字符、1M 封顶）。
5. 每一轮消息（含带图片/附件/纯附件）都按本轮文本重算工具压制状态，不再沿用上一条的 `m_suppressTools`。

## 3. 用户故事

- 作为常用 `/` 命令的用户，我希望 `/完成待办 3`、`/删待办 3` 直接生效，而不是永远提示「要哪一条」。
- 作为常用 `/写入文件` 的用户，我希望直接写文件名（落到默认用户文件目录）就能保存，不用每次贴绝对路径。
- 作为查看空文件的用户，我希望空 txt 显示为空内容，而不是一条越界错误。
- 作为阅读长文档的用户，我希望大文档能按 `offset` 一段段续读到结尾，而不是读到 256KB 就说到头了。
- 作为在询问句之后发图片/附件的用户，我希望这一轮工具仍然可用，而不是模型突然不能调用工具。

## 4. 验收标准（必须可自动化）

| # | 判定条件 | 验证方式 |
|---|---|---|
| 1 | `complete_todo`/`remove_todo` 的本地提参 `params[0].name == "id"`；`extractArgs(spec, "3")` 得 `id="3"` 且无 `nl` 键；`/完成待办 <id>` 消息含「待办 <id> 已标记完成。」且待办被移除；`/删待办 <id>` 消息含「待办 <id> 已删除。」且待办被移除 | 单测 `extractArgsTodoIdKind` + selftest **E87** ① |
| 2 | `write_file` 的 `params[0]` 为 `name="path"/kind="file"`、`localToolList()` 参数提示含「文件名」；`extractArgs(write_file, "报告.txt 你好")` → path=`报告.txt`/content=`你好`；`proj/notes.txt 内容` → path=`proj/notes.txt`；`把这段总结 报告.txt` → path=`报告.txt`/content=`把这段总结`；`把这段总结 1.2 倍` → path 空；`read_file`（`kind="path"`）对 `"报告.txt"` 仍 path 为空；`/写入文件 e87_probe.txt 你好` → 消息含「已写入」，且 `用户文件/文档/e87_probe.txt` 内容为 `你好` | 单测 `extractArgsFileKind` + selftest **E87** ② |
| 3 | 0 字节文本文件 `read_file` `offset=0` → `ok=true` 且 `result==""`；`offset=1` → `!ok` 且 `error == kOffsetBeyond.arg(0).arg(1)` | selftest **E87** ③ |
| 4 | 300014 字符 docx：默认读 → 262144 字符 + `kDocReadMoreNote`（共 300014 字符、下一 `offset=262144`）；`offset=262144` → `kDocReadOffsetNote` + 尾段含 `E87_TAIL_MARKER` 且不再带「继续读」提示；`offset == 总长` → `error == kDocOffsetBeyond`；`extractDocumentBytes(..., maxBytes=0)` 不截断（`!truncated`、全长含尾部标记） | selftest **E87** ④ + 单测 `docExtractTruncateAndHeaders` 追加段 |
| 5 | 隔离实例：询问句「这个是什么意思」→ 发给模型的 tools 为空；随后带附件「帮我看看这个文件」/纯附件（空文本）/普通文本「列一下目录」→ tools 均含 `list_dir` | selftest **E87** ⑤ |
| 6 | 全量门禁：`selftest.ps1 -Full` E1~E87 全 PASS 退出码 0；`unit-tests` 100 项全过；各 `check-*.py` 全绿 | 收尾验证记录 |

## 5. 架构四问（新功能必答，WORKFLOW §六规则 3）

| 问 | 答 |
|---|---|
| 放哪一层？ | 全在既有层内改：`core/AppCore.cpp`（待办工具提参名）、`core/CapabilityBus.*`（`extractArgs` 新 `kind="file"` + 参数提示）、`features/localfiles/LocalFilesExtension.cpp`（空文件读取、文档抽取上限）、`features/conversation/ConversationExtension.*`（工具压制重算时机）、`tools/test/unit_tests.cpp`、`app/selftest.cpp`。不新增模块。 |
| 依赖谁？ | 仅依赖既有 `QRegularExpression`/JSON 与 `integration/DocumentText`、`DataPaths`；无新增第三方依赖。 |
| 被谁依赖？ | `LocalSkillRouter` 与 `IntentResolver` 都经 `CapabilityBus::extractArgs` 提参，改为按 `kind` 分支，签名不变；`write_file`/`read_file` 消费方不变；`ConversationExtension` 对外属性不变。 |
| 如何整体删除？ | 回退本次提交即可：恢复 `ctParam.name="nl"`、删 `kind="file"` 分支与 `localToolList` 提示分支、恢复 `offset >= total` 与 `maxBytes=kMaxReadBytes`、把 `m_suppressTools` 赋值放回原分支；无跨模块残留。 |

## 6. 范围外

- 不改 `write_file`/`read_file`/`list_dir` handler 本身（写路径路由、按字符分段逻辑保持）；不给 `read_file`/`list_dir` 加 `kind="file"`（仍只认绝对路径）。
- 文档抽取仍整体读入后切片，不做流式/增量抽取；不改 `integration/DocumentText.*` 内部上限（读盘 64MB、ZIP 解压上限等）。
- 不删 `Text::Local::kDocTruncatedNote` 常量（保留但成死代码）。
- 不调整 `isNegationOrQuery` 的判定词表；不改 `m_suppressTools` 影响面（`buildToolsJson` / `ConversationLoopGuard` 伪调用判定）。
- 不修其他 AI 未提到的工具参数问题（如其他 `kind="nl"` 工具的语义调整）。

## 7. 依赖

- T-1035/D-140（文档抽取与按字符分段续读的前序实现，本轮修其 256KB 上限缺陷）；D-92/D-93（`CapabilityBus` 工具注册表与 `params kind` 提参约定，本轮新增 `kind="file"` 并写入 `ToolSpec` 注释）；D-119（附件/`read_file` 分段）；T-1036/D-141（同批交付的登记口径）。

## 8. 风险

- **`kind="file"` 误吞**：按空白 token 扫描，要求「含路径分隔符」或「主名.扩展名（扩展名首字符字母、≤12 位）」，`1.2` 这类小数、普通句子不会被当文件名；但文件名内含空格必须用引号包裹（走 `pathRe` 优先），否则只取到空格前一段。已单测覆盖。
- **大文档内存**：`maxBytes=0` 后整份正文进内存；受 `DocumentText` 内部读盘上限（64MB）与 ZIP 解压上限（32MB/条目、64MB 总）约束，数百 MB 的文档仍不做流式抽取。
- **空文件判定边界**：`total==0 && offset==0` 才返回空；`offset>0` 与「非空文件 `offset==total`」仍按原越界报错（E71 既有断言不变）。
- **工具压制重算范围**：重算提前到公共路径后，slash 命令、无 AI 自然语言本地回退、限流直回等提前 return 分支不受影响；空文本（纯图片/附件）固定为 `suppress=false`，不会误压制。
- **历史行为**：`kDocTruncatedNote` 因不截断不再触发，界面不会出现「只抽取了前 256KB」提示（此前的截断提示从此不会再误报）。

## 9. 优先级与理由

P1：5 条均为本地命令/文件读取/对话工具的**真实可用性缺陷**——`/完成待办`、`/删待办`、`/写入文件` 三个用户可见的本地命令完全不可用，空文件读取直接报错，长文档续读功能名不副实，工具压制残留会让下一轮对话「工具全灭」。修复面集中在 4 个源文件 + 3 个测试段，无新模块、不改接口，回归风险低；E87 五组断言把 5 条全部用真链路（`runSlashCommand` + 真实落盘/读取）固化。

---

## 变更记录

| 日期 | 变更 | 说明 |
|---|---|---|
| 2026-12-28 | 创建并交付 | D-142 / T-1037：5 条缺陷全部核实并修复；断言 E87；单测 100 |
