# REQ-983 功能页分类规则重构（按用途统一归类 + 新增自动归入）

| 项 | 内容 |
|---|---|
| 来源 | 用户 2026-12-17（D-100） |
| 优先级 | P1 |
| 状态 | 已交付（T-983） |
| 对应任务 | T-983（见 [TASKS](../TASKS.md)） |

## 一、背景与问题

功能页的分类是历年功能逐条堆叠出来的：分类 id 与条目文案都手写在 `FeatureManual.cpp` 的静态表里，新功能要么忘记加、要么另起一类，读者看不出归类的统一依据。具体问题：

1. **分类缺乏统一规则**：原五分类（时间提醒 / 本地技能 / 网络查询 / 飞书办公 / 对话 AI）混用了「用途」「来源」「对象」三种划分口径；「本地技能」与「时间提醒」下多条内容与工具注册表重复。
2. **「对话 AI」不是清单里的一项功能**：它是整个产品的交互形态，用户明确要求功能页不展示/删除该分类。
3. **未实现的能力占了条目**：「网络查询」4 条只有示例话术、代码无实现，长期以 `available=false` 占位。
4. **新增功能不会自动出现**：工具注册表已经是能力唯一事实源，但功能页仍靠手写第二份清单，改一处漏一处的老问题必然复发。

## 二、目标

功能页按「用户要做什么」（用途/使用场景）固定四类且顺序固定——待办提醒 / 本地文件 / 飞书办公 / 任务进度；条目全部由单一事实源自动派生——工具声明 `ToolSpec.category` 即自动归入对应分类，新增飞书能力加表即自动多一条；页面不展示「对话 AI」。

## 三、用户故事

- 作为用户，我希望功能页每类都回答「这类能帮我做什么」，分类名一眼看懂，不看到未实现的占位和重复条目。
- 作为后续开发者，我希望新增一个工具时只写一行 `category`，功能页就自动多出对应条目，不用再去改第二份清单。

## 四、范围

- 改 `core/CapabilityBus.h`：`ToolSpec` 增加必填字段 `category`；`localToolList()` 输出该字段。
- 改工具注册：`core/AppCore.cpp` 中 6 个工具、`features/localfiles/LocalFilesExtension.cpp` 中 2 个工具各自声明 `category`。
- 改 `features/manual/FeatureManual.h/.cpp`：删除手写静态条目表与静态 `entriesFor()/totalCount()`；固定四类；工具类条目按 `category` 过滤工具注册表派生，飞书按 `feishuCapabilities()` 逐条生成；统一入口 `entriesForCategory()`。
- 改 `ui/qml/pages/FeaturesPage.qml`：订阅 `entriesChanged`、`reload()` 校验 `currentCat` 失效回退首类、不可用条目置灰标「未实现」、分类图标改为显式字面量映射。
- 改 `core/CommandChannel.cpp`：`open-features` 改实例口径（`categoriesForUi()/totalEntryCount()`），`tool-list` 输出 `category`。
- 门禁：`tools/dev/check-capability-sync.py` 新增 **B9（G-CAT）**；B3 扩展识别显式字面量 `return`。
- 断言：`app/selftest.cpp` 新增 **E45**；`tools/dev/assertion_registry.py` 登记 45 号触发路径；相关文档同步。

## 五、验收标准（可自动化）

| # | 判定条件 | 验证方式 |
|---|---|---|
| 1 | 功能页分类恰为 `todo/files/feishu/task` 四类且顺序固定，无 `ai` / `web` | selftest E45 |
| 2 | 每类条目非空、无 `available=false` 条目；四类条目数之和 == `totalEntryCount()` | selftest E45 |
| 3 | 8 个注册工具各自声明合法 `category`，且其条目都能在对应分类 `entriesOf` 找到（`query_feishu` 是飞书统一入口，不单独成条） | 门禁 B9 + selftest E45 |
| 4 | `open-features` 返回的 `totalEntries/categories` 与实例口径一致；`tool-list` 每项带 `category` | selftest E45 |
| 5 | 新增工具只声明一行 `category` 即被功能页收录；缺 `category` 或非法值提交被拒 | 门禁 B9 负向验证 |
| 6 | 前端 `reload()` 在 `currentCat` 失效时回退到首类；`entriesChanged` 后页面自动刷新 | 代码审查 + QML `Connections` |
| 7 | 功能页截图显示四分类（待办提醒 / 本地文件 / 飞书办公 / 任务进度），无「对话 AI」 | 截图核对 |

## 六、边界与范围外

- 不改对话/意图匹配/飞书查询/工具执行逻辑（`open-features` 的 `requestedCategory/categoryApplied=false` 语义保留）。
- 不实现「网络查询」能力（按用户要求后续「网络连接任务」支持不在本次范围；T-278 仍待确认，未实现不占位）。
- 不改 `FeatureManual::Entry / Category` 结构体字段与 `entriesChanged` 信号之外的 QML 可调用接口语义。

## 七、架构四问

| 问 | 答 |
|---|---|
| 放哪一层？ | 分类规则与条目派生在 `features/manual/FeatureManual`；分类字段契约在 `core/CapabilityBus`（ToolSpec.category）；表现层 `ui/qml/pages/FeaturesPage.qml` 只渲染不写死分类与条目 |
| 依赖谁？ | `features/manual` 依赖 `core/CapabilityBus`（工具注册表）与 `integration/FeishuCapabilities`（飞书能力表）；不反向 |
| 被谁依赖？ | `core/AppCore` 在组合根注入 `FeatureManual`（`m_manual`）；`core/CommandChannel` 读实例口径；QML `featureManualModel` 消费 |
| 如何整体删除？ | 删 `features/manual/` 目录并从 `CMakeLists.txt` 源清单、`core/AppCore` 的 `m_manual` 注入、`CommandChannel` 的 `open-features`/`tool-list` 分支与 QML `featureManualModel` 引用处移除即可；工具注册表本身不依赖手册页 |

## 八、依赖

- 无前置任务（单任务内完成）。
- 既有依赖：`core/CapabilityBus` 工具注册表（T-975）、`integration/FeishuCapabilities`（T-980）。

## 九、风险

- 遗漏给某个工具声明 `category` 会导致该工具在功能页静默消失 → 由门禁 **B9（G-CAT）** 强制必须声明且合法，缺失/非法即红。
- 旧静态方法 `entriesFor()/totalCount()` 被删除，其它调用方若仍引用会编译失败 → 全仓 grep 确认已无调用方，且 `open-features` 已改实例口径。
- 功能页截图 `T-286-shell-features.png` 仍是旧五分类 → 已重截替换。

## 十、优先级与理由

P1：功能页是用户发现「能做什么」的入口，分类混乱直接影响可用性；且新增功能不能自动归入会导致后续每个任务都要手工维护第二份清单，属于会持续产生维护成本的结构性问题。

---

## 变更记录

| 日期 | 变更 | 说明 |
|---|---|---|
| 2026-12-17 | 创建 | 初版（D-100 / T-983） |
