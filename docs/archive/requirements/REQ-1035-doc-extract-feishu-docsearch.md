# REQ-1035 文档正文抽取（docx/xlsx/pptx/pdf）+ 飞书云文档/知识库正文搜索

> 状态：已交付（T-1035 / D-140）
> 优先级：P1（P0~P1000，分级规则见 [ROADMAP](../ROADMAP.md)）
> 来源：D-140（用户指令，见 [DIRECTIVES](../../DIRECTIVES.md)）
> 对应任务：T-1035（见 [TASKS](../TASKS.md)）；承接原 T-1001 文本抽取延迟任务

---

## 1. 背景与问题

两处「读不到正文」的缺口，用户要求一起做：

1. **办公文档只能当路径引用**：`read_file` 把 docx / xlsx / pptx / pdf 一律按「不支持格式」拒绝，对话里拖入这类附件也只给路径。用户没法让助手真正读一份 Word 报告、Excel 表格、PPT 或 PDF，只能自己复制粘贴。原 T-1001 把「文本抽取（加密文档/扫描件/超大表格）」单独排后，一直没做。
2. **飞书云文档/知识库缺搜索能力**：飞书能力表目前只有考勤/待办/日历，用户说「在云文档里找某份文档」时程序无法检索。用户明确要求：**如果飞书有接口，看下是否能够直接匹配正文，用正文搜索**（不只按标题匹配）。

## 2. 目标

做成后用户能：

1. 对 docx / xlsx / pptx / pdf 文件用 `read_file` 直接读到真实正文（表格按行列制表、幻灯片按页、PDF 文本层按内容流），并按字符分段续读；旧版 `.doc/.xls/.ppt`、加密文档、扫描件 PDF、损坏文件**如实说明原因**，不编造内容。
2. 在对话里说「搜一下飞书云文档 季度总结」「在知识库找报销制度」等，程序调飞书搜索接口**按正文全文检索**（`only_title:false`），返回标题/类型/链接/摘要，再交 AI 加工；缺关键词时反问，缺权限时给出开通指引。

## 3. 用户故事

- 作为办公用户，我希望把一份 docx/xlsx/pptx/pdf 丢给助手后它**真能读到里面的字**，以便直接总结、提取或比对，而不是我只拿到一个路径。
- 作为飞书用户，我希望按**正文内容**搜云文档/知识库（例如只记得一句话、不记得标题），以便把散落在文档里的信息找回来。
- 作为谨慎的用户，我希望遇到加密、扫描件、损坏、旧格式时程序**直接说清为什么读不了**，以便我换一种方式处理，而不是得到一段编造的「内容」。

## 4. 验收标准（必须可自动化）

| # | 判定条件 | 验证方式 |
|---|---|---|
| 1 | docx 抽取正文：段落换行、`w:tab` 转制表、实体解码（如 `&amp;` → `&`）；xlsx 按工作表输出（共享字符串/内联/布尔/数字四型 + 行换行列制表，每表带工作表名）；pptx 按页码数字序输出并带页码；PDF（未压缩与 FlateDecode 流 / ToUnicode CMap）抽出文本 | selftest **E84** ①②③④⑤ + 单测 `docExtractDocx/Xlsx/Pptx/Pdf/PdfToUnicode` |
| 2 | `read_file` 对文档按**字符**分段：`offset/limit` 精确切片、前后提示（已省略前文 / 继续读下一 offset）、`offset` 越界报错；超上限截断带提示 | selftest **E84** ⑤ + 单测 `docExtractTruncateAndHeaders` |
| 3 | 旧版 `.doc/.xls/.ppt` 如实提示另存新格式；非 ZIP 的 docx/xlsx/pptx 报「不是有效 Office 文档」；非 `%PDF` 报损坏；OLE 头（加密）报加密；无文字层 PDF 报「扫描件/无文字层，不支持 OCR」 | selftest **E84** ⑥⑦ + **E71**（四类损坏样本按实际错误断言）+ 单测 `docExtractErrors` |
| 4 | 飞书能力表新增 `docsearch`：scope `search:docs:read`、只读、无需日期区间；关键词「云文档/知识库/飞书文档」可触发，普通句「这个文档怎么写」不误触发 | selftest **E85** ① + 单测 `feishuKeywordDocSearch` |
| 5 | 真实请求为 `POST https://open.feishu.cn/open-apis/search/v2/doc_wiki/search`，请求体 `query` 为去触发词后的关键词、`doc_filter.only_title=false`、`wiki_filter.only_title=false`、`page_size≤20`；携带 `Authorization: Bearer <token>` 与 JSON 类型 | selftest **E85** ② + 单测 `feishuDocSearchQuery/Body` |
| 6 | 响应解析：剥 `<h>/<hb>` 高亮与 HTML 实体、块级标签换空格；输出编号文本（标题/类型/链接/摘要），WIKI 类型标「知识库·<文档类型>」；空结果/非 JSON/`code≠0` 如实报中文原因 | selftest **E85** ② + 单测 `feishuDocSearchFormat/CleanHighlight` |
| 7 | 缺关键词时反问（不进搜索请求、不调模型）；`99991672/99991679` 权限缺失给出包含权限名与「开通后重新连接飞书」的指引 | selftest **E85** ② ③ |
| 8 | 对话层：反问文案直接以助手消息回复；正常结果并入模型系统上下文（模型看得到标题与链接） | selftest **E85** ③ |
| 9 | 全量门禁：`selftest.ps1 -Full` E1~E85 全 PASS 退出码 0；`unit-tests` 全过（98 项）；各 `check-*.py` 全绿 | 收尾验证记录 |

## 5. 架构四问（新功能必答，WORKFLOW §六规则 3）

| 问 | 答 |
|---|---|
| 放哪一层？ | `integration/`：新增 `DocumentText.*`（文档正文抽取）与 `FeishuDocSearch.*`（飞书搜索纯函数层）。两者仅依赖 QtCore，可无头单测；不依赖 `core`/`features`。文案新增放 `interfaces/TextCatalog`。 |
| 依赖谁？ | `DocumentText` 仅 QtCore（自实现 inflate 与 ZIP 解析，无第三方库）；`FeishuDocSearch` 依赖 `integration/FeishuErrorText`（把飞书错误码转中文）与 `interfaces/TextCatalog`。 |
| 被谁依赖？ | `features/localfiles/LocalFilesExtension`（`read_file` 文档分支）用 `DocumentText`；`integration/FeishuOAuthBackend`（`docsearch` 分支）用 `FeishuDocSearch`；`integration/FeishuCapabilities` 声明能力；`features/feishu/FeishuExtension`、`features/conversation/ConversationExtension`、`core/AppCore`、`core/CommandChannel` 接线；组合根在 `core/AppCore.cpp`。 |
| 如何整体删除？ | 删 `integration/DocumentText.*`、`integration/FeishuDocSearch.*` 与 CMakeLists 对应源/头两处登记；`LocalFilesExtension` 回退到格式拒绝分支、`FeishuCapabilities` 去掉 `docsearch` 行、`FeishuOAuthBackend` 去掉 `docsearch` 分支、`FeishuExtension`/`AppCore`/`CommandChannel` 去掉相关分支与文案常量，即可全量编译通过且 E1~E83/E85 之外断言不受影响（E84/E85 随之退役登记）。 |

## 6. 范围外

- 不做 OCR（扫描件/纯图片 PDF 如实报「无文字层，不支持 OCR」）；不做加密文档解密（如 PDF 打开密码、OOXML 加密容器）。
- 不做旧版二进制格式 `.doc/.xls/.ppt` 的解析（提示另存为 `.docx/.xlsx/.pptx`）；不做 ZIP64 超大文档与加密 ZIP 的抽取。
- 不做飞书云文档「读正文全文/下载附件/写文档」——本轮只做**搜索**（返回标题/摘要/链接，用户可点链接自己打开）；不做云文档按 token 拉正文。
- 不改聊天附件的手动上传规则（拖入 docx 等仍按路径引用显示，需要内容由模型调用 `read_file` 抽取）；不改 `read_file` 的文本文件按字节口径。
- 不做 HTML/CSV/JSON/markdown 等其它格式的专项抽取（文本类走既有文本通路）。

## 7. 依赖

- 飞书开放平台接口 `POST /open-apis/search/v2/doc_wiki/search`，应用需开通 scope `search:docs:read` 并发布版本；**旧授权令牌不含该权限**，用户需在设置页点「连接飞书」重新授权一次。
- 前序：T-1000/D-119（`read_file` 分段与格式拒绝、附件分类）、T-980/D-97（`query_feishu` 注册为工具）、T-232/D-33（`FeishuOAuthBackend` 自建 OAuth 与能力表）、T-946/D-92（工具注册表）。
- 被承接：原 T-1001「文本抽取（加密文档/扫描件/超大表格）独立能力评估与实现」并入本任务并转已撤销。

## 8. 风险

- **PDF 仅覆盖常见子集**：未压缩与 FlateDecode 文本流、ToUnicode CMap（bfchar/bfrange）、简单/双字节字体映射；不规范嵌入字体（无 ToUnicode、自定义编码）的 PDF 可能抽不到字或抽成乱码，须如实标注边界，不承诺「所有 PDF 都能读」。
- **旧格式与加密/扫描件不支持**：用户可能期望「什么都能读」，文案明确告知原因与处理办法（另存新格式 / 取消密码 / OCR 另行处理），避免让用户误以为程序坏了。
- **飞书权限**：应用若未开 `search:docs:read` 或未重新授权，接口返回 99991672/99991679；已做中文指引（含权限名与重新授权步骤），需用户按指引操作一次。
- **正文搜索命中粒度**：飞书接口按关键词匹配正文/标题，返回的是命中片段摘要（高亮已清洗）；结果过多时只返回前 15 条并标注总数，需更具体关键词再搜。
- **性能**：文档读盘上限 64MB、抽取上限 256KB（超限截断并提示），避免超大文件卡顿；ZIP/PDF 解析均有输出上限保护。

## 9. 优先级与理由

P1：两件都是用户点名的能力缺口——办公文档正文读不了让「读文件」能力名不副实，飞书能力表缺搜索让「在云文档/知识库找东西」只能手动翻。两者都是低风险增量（新代码放在 `integration/` 纯函数层、有断言与单测守），依赖既有 `read_file` 与飞书链路，不改主流程；同时把悬置的 T-1001 收口。

---

## 变更记录

| 日期 | 变更 | 说明 |
|---|---|---|
| 2026-12-25 | 创建并交付 | D-140 / T-1035：文档正文抽取（docx/xlsx/pptx/pdf）+ 飞书云文档/知识库正文搜索，断言 E84/E85、单测 98 |
