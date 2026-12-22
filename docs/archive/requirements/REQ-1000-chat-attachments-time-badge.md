# REQ-1000 对话附件拖放与粘贴、图片上限10张、时间角标与read_file分段

> 状态：已交付（T-1000 / D-119，E71 通过；拖放 + 粘贴一起做，用户 2026-12-22 拍板）
> 优先级：P1（P0~P1000，分级规则见 [ROADMAP](../ROADMAP.md)）
> 来源：D-119（用户指令）
> 对应任务：T-1000（见 [TASKS](../TASKS.md)）；文本抽取（加密文档/扫描件/超大表格）另立 T-1001 延迟任务

---

## 1. 背景与问题

用户 D-119 提出三件与对话页直接相关的诉求：

- 消息气泡下方的时间角标只显示 `HH:mm`，跨天消息看不出是哪天；而对话里的日期分隔行已有「今天/昨天/M月d日/跨年」的口径，两者要一致；
- 对话页贴图上限只有 4 张，用户希望放宽到 10 张；
- 文件/附件/文件夹可以拖进对话框直接显示出来、随消息发出；同时 `read_file` 现有「单次 ≤256KB、超限即拒」的思路对长文本不友好，用户希望换思路——文件拖进来既可以嵌内容，也可以只给模型路径让它自己分段读；docx/xlsx/pptx/pdf 模型读不了时工具要如实说明。

存在的具体问题：
- 时间角标与日期分隔两套口径，跨天历史里「昨天 09:12 和 今天 09:12」看起来一样；
- 4 张图片上限在多图场景不够用，待发预览只按一行高度写死（168/96），多了放不下；
- `read_file` 无 `offset/limit`，超过 256KB 的文本文件无法读全；docx/xlsx/pptx/pdf 被当作二进制拒绝，语义上没说清「这类格式读不了」；
- 对话页没有任何文件拖放/粘贴附件入口，非图片文件无法随消息发送。

## 2. 目标

对话页支持把本地文件/文件夹拖放或粘贴进待发区并随消息发送（图片 ≤10 张、附件 ≤20 个；文本/代码类嵌入上下文、图片走图片通路、文件夹与 docx/xlsx/pptx/pdf 只作路径引用显示在气泡上），消息时间角标与日期分隔行同规则（今日 `HH:mm`／昨天 `昨天 HH:mm`／同年更早 `M月d日 HH:mm`／跨年 `yyyy年M月d日 HH:mm`），`read_file` 支持 `offset/limit` 分段续读并对不支持格式如实拒绝。

## 3. 用户故事

- 作为用户，我希望消息时间角标当日只显示时间、跨天按「昨天 / M月d日 / yyyy年M月d日」显示，和对话里的日期分隔行一致，翻历史一眼能看出是哪天。
- 作为用户，我希望一条消息能带最多 10 张图片，待发预览随图片数量自适应高度、单个可移除。
- 作为用户，我希望把 txt/md/json/csv/代码等文件或文件夹直接拖进对话页（或粘贴图片），发送时文本内容自动随消息带给 AI；文件夹只给路径不自动递归。
- 作为用户，我希望 docx/xlsx/pptx/pdf 这类文件拖进来也能显示在消息气泡上，但模型想读时工具如实说「这类格式暂不支持直接读取」，不编造内容。
- 作为用户，我希望 `read_file` 能对长文本分段读（带偏移与剩余提示），不用一次读不完就放弃。
- 作为接手 AI，我希望附件分类、上下文拼接、时间角标、read_file 分段都有纯逻辑与诊断字段可被断言覆盖。

## 4. 验收标准（必须可自动化）

| # | 判定条件 | 验证方式 |
|---|---|---|
| 1 | 时间角标四档规则正确（今日 HH:mm / 昨天 昨天 HH:mm / 同年更早 M月d日 HH:mm / 跨年 yyyy年M月d日 HH:mm），`dateLabel/dateText` 不变 | 新断言（E71 ①） |
| 2 | 图片上限 10 张：第 11 张被拒并提示「一条消息最多 10 张图片」；输入区高度随待发区自适应 | 新断言（E71 ②）+ 诊断字段 |
| 3 | `read_file` 支持 `offset/limit` 分段并带偏移/剩余提示；docx/xlsx/pptx/pdf 返回「这类格式暂不支持直接读取」；二进制/不存在/相对路径语义不破 | 新断言（E71 ③） |
| 4 | 拖放/粘贴本地文件与文件夹进待发区：分类 missing/folder/image/doc/binary/text；超 20 个附件拒绝；图片 >10MB 拒绝；待发项可移除；切会话清空 | 新断言（E71 ④⑥） |
| 5 | 文本/代码类嵌入上下文且超 64KB 截断标已截断；文件夹与 docx 只给路径并提示 `list_dir` / 如实说读不了；图片不进 `files` | 新断言（E71 ⑤） |
| 6 | 消息落盘 `files` 字段、`ConversationMessageModel` 暴露 `msgFiles` role、气泡 `bubbleFiles_0` 渲染 chip；真实 QML 路径诊断字段齐全 | 新断言（E71 ⑥） |
| 7 | 既有能力不破坏：E1~E71 全 PASS、`translate.json` 185 条、门禁全绿 | `selftest.ps1 -Full` + 各 `check-*.py` |

## 5. 架构四问（新功能必答，WORKFLOW §六规则 3）

| 问 | 答 |
|---|---|
| 放哪一层？ | 能力：`features/localfiles/LocalFilesExtension.cpp`（`read_file` 分段）、`features/conversation/ConversationExtension.*`（时间角标/附件分类/上下文/发送）、`features/conversation/ConversationMessageModel.*`（`msgFiles` role）；表现：`ui/qml/pages/ChatPage.qml`（DropArea/待发区/气泡 chip）、`ui/assets/translate.json`；文案常量：`interfaces/TextCatalog.*`；诊断与钩子：`core/AppShell.*`；测试：`app/selftest.*`、`tools/dev/assertion_registry.py`。 |
| 依赖谁？ | 仅依赖既有下层：QtCore/QtGui/QtQuick、`interfaces/TextCatalog`、`ConversationMessageModel` 既有模型；不新增对 integration/platform 的反向依赖，不新增模块。 |
| 被谁依赖？ | QML 通过 `Conv` 上下文对象调用 `sendMessageWithAttachments/classifyPaths/maxImages/maxAttachFiles`；`AppShell` 诊断与测试钩子调用 `ConversationExtension`；组合根沿用 `features` 既有注册，无新接线。 |
| 如何整体删除？ | 撤回 `ChatPage.qml` 待发区/拖放块、`ConversationExtension` 附件相关接口与 `kMaxAttachFiles/kMaxAttachTextBytes`、`ConversationMessageModel` 的 `MsgFilesRole`、`LocalFilesExtension` 的 offset/limit 分支与 `TextCatalog` 新常量、`translate.json` 新增 key 与 E71 断言即可；无独立目录、无构建清单新增文件，删后全量编译不受影响。 |

## 6. 范围外

- **设置页优化**：本轮不做，等用户确定优化点。
- **用量透明（AI 花了多少钱）功能本体**：R-196 保持「待定」，只登记待办。
- **文本抽取（docx/xlsx/pptx/pdf 读内容）**：涉及加密文档、扫描件 OCR、超大表格，单独立 T-1001 排后；本轮只把这类格式作路径引用并让 `read_file` 如实拒绝。

## 7. 依赖

- 前序：D-116/T-999/E67（时间/日期分隔口径、`ConversationMessageModel`）、D-63/E33（`read_file` 既有错误语义）、D-92/T-975（本地文件能力注册与文本路由）、D-118/T-914/E70（多会话切换时清空待发区）。
- 外部：无新增外部系统；拖放依赖 Qt Quick `DropArea`（本地 `file:` URL）。

## 8. 风险

- 大文件拖入：图片 >10MB 拒绝、单文件文本读入上限 64KB 并截断，避免卡 UI；文件夹只给路径不递归，防止误扫大目录。
- 误解拒绝：带附件消息若走本地自然语言/意图否决分支会被吞，已在 `sendMessageWithAttachments` 两个分支加 `&& filePaths.isEmpty()` 兜底。
- 视觉树查找：气泡 chip 由 `Repeater` delegate 生成，只在视觉树（`childItems()`）上，`findChildren<QObject*>` 找不到——已用 `findVisualByObjectName` 从 `contentViewItem` 递归。
- 竞争/回退：附件文本不落盘、`buildContext()` 现读现拼，文件被移动后上下文如实提示缺失（`kAttachTextMissing`）。
- 用户拍板点：拖放 + 粘贴一起做（已确认）；文本抽取延后（已确认）。

## 9. 优先级与理由

P1：直接改善对话页的核心输入体验（附件、图片、时间角标、读长文本），用户已明确要求并拍板做法；不做则用户无法把文件拖进对话，长文本读不全，历史跨天分不清。

---

## 变更记录

| 日期 | 变更 | 说明 |
|---|---|---|
| 2026-12-22 | 创建并交付 | 用户 D-119 提出并拍板方案；T-1000 交付，E71 六组全 PASS |
