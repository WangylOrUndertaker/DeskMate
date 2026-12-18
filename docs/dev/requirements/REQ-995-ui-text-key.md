# REQ-995 界面文案 key 化——translate.json 唯一事实源+硬门禁

> 状态：已交付
> 优先级：P0（P0~P1000，分级规则见 [ROADMAP](../ROADMAP.md)）
> 来源：D-112（用户：本地存一份 translate.json，只存 key+value，界面代码替换为对应 key，后续新增文案都用 key）
> 对应任务：T-995（见 [TASKS](../TASKS.md)）

---

## 1. 背景与问题

界面上的中文文案（按钮/标签/占位/弹窗/空态/说明）硬编码在 12 个 QML 文件里，一部分包了 `qsTr()`（不装翻译器等同于写死）、23 条是裸串；C++ 侧另有 28 处界面字（托盘菜单/对话框标题/功能手册分类/工具标题与描述/飞书能力名/待办时间前缀）散落在 7 个文件。改一句文案要翻遍多个文件，且没有任何机制阻止新文案继续硬编码——用户要求把文案表做成唯一配置源、界面只配 key，并「指定为规则，之后需要强行限制」。

## 2. 目标

`ui/assets/translate.json` 作为界面文案唯一事实源（只存 `key → value`，编译进 qrc）；界面代码全部改为按 key 取文案（QML `tr.id("#xxxxxx")`、C++ `TextBridge::t("#xxxxxx")`）；用机械门禁 T1~T5 强制「后续文案新增都用 key」，QML 代码零中文、禁 `qsTr(`、key 必须可解析；断言 E63 保证文案表在运行时真能加载与解析。

## 3. 用户故事

- 作为用户，我希望改界面文案只改 `translate.json` 一处，不必翻 QML/C++，且新增文案不会再硬编码回退。
- 作为接手 AI，我希望「新增文案必须走 key」由门禁拦住，而不是靠记忆。

## 4. 验收标准（必须可自动化）

| # | 判定条件 | 验证方式 |
|---|---|---|
| 1 | translate.json 存在且为扁平 `{key:value}`：key 为 `#`+6 位数字、value 非空、占位符仅 `%1~%9` | `check-text-id.py` T3 |
| 2 | QML 代码（剥注释后）零中文字符文案、无 `qsTr(`；`tr.id` 引用的 key 均存在 | `check-text-id.py` T1/T2/T4 |
| 3 | C++ `TextBridge::t` 引用的 key 均存在且非空 | `check-text-id.py` T5 |
| 4 | 运行时 translate.json 可从 qrc 加载、关键 key 解析/占位符填充/未知 key 回退正确 | `--selftest` E63 |
| 5 | 新门禁负向注入必红（裸中文/悬空 key/坏 JSON）、正向真实仓库绿 | 手工三向验证 |
| 6 | 既有功能不破坏 | E1~E63 全 PASS 退出码 0；`check-deps.py`/`check-ui-spec.py`/`check-intent-coverage.py`/`check-command-table.py` 全绿 |

## 5. 架构四问（新功能必答，WORKFLOW §六规则 3）

| 问 | 答 |
|---|---|
| 放哪一层？ | 桥接 `interfaces/TextBridge`（QObject，QML 上下文对象 tr）；数据 `ui/assets/translate.json`（qrc）；注入 `app/Bootstrap.cpp` |
| 依赖谁？ | 仅 Qt Core（QFile/QJsonDocument/QHash/QMutex），不依赖任何实现层 |
| 被谁依赖？ | app（Bootstrap 注入 tr + TodoAdapter）、core（AppShell/AppCore）、features（FeatureManual/LocalFilesExtension）、integration（FeishuCapabilities）、platform（NativeFolderDialog）；QML 经上下文属性 tr |
| 如何整体删除？ | 删 interfaces/TextBridge.* + ui/assets/translate.json + assets.qrc 条目 + CMake 两行 + Bootstrap 注入；QML 需回退为字面量（但门禁 check-text-id 会拦，故删除须先登记退役改判据） |

## 6. 范围外

- `interfaces/TextCatalog.*`（B 段 167 条对话/提示词等 + C++ 非界面文本）：保留不动（门禁 B13 读它校验能力路由）。
- B/C/D/E-2/E-3 段（对话回复/系统提示/通知/日志）：本轮不迁，后续需要时另立任务。
- `installer/DeskMate.iss` 4 条（#000446~#000453）：Inno Setup 脚本非 C++，无法走 `TextBridge::t`，为天然例外。
- 不做多语言/热切换（translate.json 只存单语 value）。

## 7. 依赖

- 无硬依赖；`platform/DataPaths.*` 的 B14 收口修正随本任务一并提交（另一 AI 的未提交修复）。

## 8. 风险

- **R1 门禁误报**：文案 key `"#000001"` 与色值字面量 `"#RRGGBB"` 同形 → `check-ui-spec.py` R1 先摘除 `tr.id(...)` 实参。已解。
- **增量构建缓存旧 rcc**：`assets.qrc` 未声明 translate.json 依赖时改表不生效 → CMake 补 `OBJECT_DEPENDS translate.json`。已解。
- **`tr` 注入过晚**：QML 加载时解析标识符，Bootstrap 必须在 `engine.load` 前注入 → 已放在 load 前并注释说明。已解。
- **工具 title 被用于命令匹配**：`TextBridge::t` 返回 value，值与原字面量一致，下游透明；若改 value 会影响命令匹配，改值须同步验证。已记录。

## 9. 优先级与理由

P0。用户明令「必须使用 key，后续新增文案都使用 key」并要求强行限制；不做则新增文案继续硬编码，文案表形同虚设。

---

## 变更记录

| 日期 | 变更 | 说明 |
|---|---|---|
| 2026-12-18 | 创建 | 初版（骨架） |
| 2026-12-18 | 已交付 | T-995 实现：translate.json 149 条 + TextBridge + QML 134 处/C++ 28 处替换 + 门禁 T1~T5 + E63 + 文档四规则同步 |
