# REQ-1031 门禁配套：路由表、提示词、工具分类、同义词与示例、新断言登记

> 状态：提出（待评审）
> 优先级：P1
> 来源：D-135（用户指令，见 [DIRECTIVES](../../DIRECTIVES.md)）
> 对应任务：T-1031（见 [TASKS](../TASKS.md)）
> 母单：[REQ-1025 开发与脚本能力](REQ-1025-code-dev-script.md)

---

## 1. 背景与问题

用户要求把「门禁配套」单独作为一项能力立项（D-136）：路由表、提示词、工具分类、同义词与示例、新断言登记。

现状核实（只读，均为现有机械门禁的必查项）：

| 门禁 | 现行判据（`tools/dev/check-capability-sync.py` 等） | 新增开发工具后会卡在哪 |
|---|---|---|
| B7（G-TOOL） | 面向用户的能力必须有对应 `registerTool`；新增 `features/<模块>/` 必须进 `CAPABILITY_TOOL_MAP` 登记（做了工具或写明豁免） | 新模块 `features/devworkspace/` 不登记即拒提交 |
| B9（G-CAT） | 每个工具 `category` 必须属于 `VALID_CATEGORIES = {"todo","files","feishu","task","web"}`；`FeatureManual::categories()` 与功能页自动分类 | 归入现有 `files` 或新增 `dev` 类（新增要同步 `VALID_CATEGORIES` / `FeatureManual::categories()` / QML 图标映射 / DELIVERY 与 `gen-html-docs.py` 分组） |
| B13（G-ROUTE） | `docs/dev/CAPABILITY-ROUTING.md` 工具覆盖表必须覆盖全部注册工具；`kSystemPrompt` 必须含路由关键句与搜索场景关键句；`buildContext` 注入 `kCapabilityCtx`；组合根接线 `setCapabilityContextProvider` | 新工具漏登路由表 → 红；提示词不含开发场景优先级/边界/何时探测环境 → 模型选错或不敢用 |
| B6 / B6b | 工具 `synonyms` ≥1、单字同义词必须带本域锚点 / 路径 token；`examples` ≥1；`aliases` 与 `/` 菜单一致 | 新工具有空示例/单字泛词 → 拒提交 |
| B8（G-FLOW） | 取数/动作分界；新工具必须表态；禁 `{ok,result}` 信封回传 | 新工具未声明取数或动作、或把信封原样回吐 → 拒提交 |
| B10 | 联网能力必须走 `WebPolicy` 安全闸门 | 若工具不联网不涉及，但文案/描述不能暗示绕过 |
| B11 | 工程内零具体站点名 | 描述/示例不能出现具体站点/产品名 |
| B14 / D-111 | 运行时文件一律进保存根 `DataPaths` | 日志/缓存不能写到工作区或保存根外 |
| 断言登记 | 新断言必须进 `tools/dev/assertion_registry.py`（B 档触发路径）与 `docs/test/TESTING.md` 断言表；全仓 E1~En 范围同步 | 未登记/范围不同步 → 门禁拒提交 |
| R2 / 功能条目 | 任务卡若 `kind: feature` 或 `类型: 功能` 必须有 `feature_ids` 且 ID 在 `gen-html-docs.py` 的 `FEATURE_GROUPS`；`功能介绍.html`/`需求路线图.html`/`README.md` 只写结果性当前状态 | 新功能无用户面条目 → 红；用户面文档写变更过程 → 红 |

后果：相关需求（REQ-1026~1030）落地时，**不把这些配套一次做完，提交门禁就会拦**；而且提示词/路由不做，模型即使拿到工具也不会选对、不敢用、用错边界。

## 2. 目标

为「开发与脚本」这组新能力**一次性配齐门禁与路由材料**：在 `CAPABILITY-ROUTING.md` 登记全部新工具并在决策树/提示词补开发场景规则（何时用工作区工具、何时跑命令、先探测环境、越界一律拒绝、确认由程序弹窗不由模型自决、输出截断可续读）；为新工具选定并声明合法分类；为每个新工具写同义词（≥2 字、不泛化）与真实示例；按 B7 登记新模块、按 B8 表态取数/动作；完成新断言的注册与 TESTING 登记及全仓断言范围同步；用户面文档保持只写结果性状态并补用户面功能条目；上述所有项通过现有门禁校验（`sp.py preflight` 全绿）。

## 3. 用户故事

- 作为用户，我说「看看这段代码哪里引用了 old_api」，模型能选对工作区检索工具而不是去读整个文件——它知道这些能力存在、该在什么场景用。
- 作为用户，我说「跑一下测试」时模型不会自作主张直接跑，而是明确告知要执行的命令并走程序弹窗确认——提示词说了「命令是否执行由用户确认决定」。
- 作为用户，在新机器上让它「跑这个 python 脚本」，它会先探测环境是否可用而不是硬跑——提示词说了「不确定就探测并如实报」。
- 作为维护者，新增工具提交时门禁直接指出「路由表漏登 / 分类非法 / 同义词缺示例 / 断言未登记」，不用靠人记。
- 作为接手者，读 `CAPABILITY-ROUTING.md` 就能知道「开发类指令走哪条路由、什么优先级、和现有网页/本地文件怎么区分」。

## 4. 验收标准（必须可自动化）

| # | 判定条件 | 验证方式 |
|---|---|---|
| 1 | B7：新 `features/devworkspace/` 在 `check-capability-sync.py` 的 `CAPABILITY_TOOL_MAP` 登记（列出本组全部工具名），登记项与代码实际注册工具一致 | `check-capability-sync.py` B7 通过 + 新 selftest 断言（工具清单一致） |
| 2 | B9：每个新工具声明 `category`；若归入现有 `files` 则 `VALID_CATEGORIES` 不改；若新增 `dev` 分类则同步 `VALID_CATEGORIES`、`FeatureManual::categories()`、QML 图标/分类映射、DELIVERY/HTML 分组（具体选哪条由评审定，须一次改齐并通过 B9） | `check-capability-sync.py` B9 通过 + 功能页断言（条目出现） |
| 3 | B13：`CAPABILITY-ROUTING.md` 工具覆盖表含全部新工具行；决策树补充开发场景（检索/改文件/跑命令/环境探测/边界拒绝/确认）与优先级；`kSystemPrompt` 增加开发场景关键句且被 B13 的「关键句检查」覆盖（含则同步检查列表）；`buildContext` 注入工作区状态与探测结果元数据（不注入文件内容、不泄敏感路径值以外的数据） | `check-capability-sync.py` B13 通过 + 新 selftest 断言（提示词/上下文含关键要素） |
| 4 | B6/B6b：每个新工具 `synonyms` 非空且无单字泛词（≥2 字或按规则带本域锚点/路径 token）；`aliases`、`examples` 非空且真实可执行（示例里的工具名/参数格式与实现一致）；`/` 菜单可选中执行 | `check-capability-sync.py` B6/B6b 通过 + 新 selftest 断言（同义词/示例字段） |
| 5 | B8：每个新工具明确取数或动作属性（`directResult` 与结果回传形态符合取数/动作分界，不把 `{ok,result}` 信封原样回传）；越界/拒绝类结果给可读原因而非信封 JSON | `check-capability-sync.py` B8 通过 + 单测（结果文案形态） |
| 6 | 断言登记：本组每个需求实现的断言编号写入 `tools/dev/assertion_registry.py`（含档位/触发路径）；`docs/test/TESTING.md` 断言表逐条登记（编号、名称、判据、A/B/C 档）；全仓 `E1~En` 范围声明同步（README/AI_WORK_GUIDE/WORKFLOW/PROCESS-CHECKLIST/DELIVERY/TESTING/selftest.ps1/gen-flowchart 注释） | `check-doc-sync.py` [1] 通过 + `sp.py preflight` 绿 |
| 7 | R2 用户面：`DELIVERY.md` 若有新增交付条目按现有 ID 规则登记；`gen-html-docs.py` 的 `FEATURE_GROUPS` 增对应用户面条目（结果性描述、不写变更过程）；重生成 `功能介绍.html`/`需求路线图.html`；`gen-html-docs.py --check` 通过；任务卡（功能类）`feature_ids` 与分组一致 | `check-doc-rules.py` R2 通过 + `gen-html-docs.py --check` 绿 |
| 8 | 台账同步：新需求单被 `ROADMAP.md` 收录（B4）；TASKS 行 9 列、来源 D-xx 可追溯；DIRECTIVES 索引与正文最大号一致；新模块目录被 B7 登记（见 #1）；长指令归档符合分片门禁 | `check-capability-sync.py` B4 + `check-doc-sync.py` + `check-ledger-shard.py` 通过 |
| 9 | B11/B14：新工具描述/示例/提示词零具体站点名；运行时文件（日志/缓存/配置）一律在保存根 `DataPaths` 下，不写工作区、不写系统目录 | `check-capability-sync.py` B11 + 存储收口门禁/代码审查 |
| 10 | 新增工具不影响既有门禁与既有能力：现有 13 工具的路由、分类、同义词与断言全部保持通过；`sp.py preflight` 全项绿、`selftest.ps1 -Full` E 全 PASS 退出码 0、`unit-tests` 全 PASS | 三个命令全绿 |

## 5. 架构四问（新功能必答，WORKFLOW §六规则 3）

| 问 | 答 |
|---|---|
| 放哪一层？ | 本单**不新增产品运行时代码层**（除路由/提示词/分类所属的声明与工具元数据）：声明材料在 `docs/dev/CAPABILITY-ROUTING.md`、`docs/dev/INTENT-MATCHING.md`（如涉规则）、`features/devworkspace/` 的 `ToolSpec`（category/synonyms/examples/aliases）、`core` 里 `kSystemPrompt`/`kCapabilityCtx`（组合根注入）；门禁脚本改 `tools/dev/check-capability-sync.py`；断言在 `app/selftest.cpp`（由 REQ-1026~1030 各自实现，本单负责登记与对账）；文案在 `ui/assets/translate.json` |
| 依赖谁？ | `tools/dev/check-capability-sync.py`、`tools/dev/gen-html-docs.py`、`tools/dev/assertion_registry.py`、`docs/dev/CAPABILITY-ROUTING.md`、`docs/test/DELIVERY.md`、`docs/test/TESTING.md`、`ui/assets/translate.json`；产品侧仅依赖既有 `core/CapabilityBus` 工具声明与提示词/上下文注入点 |
| 被谁依赖？ | 被 REQ-1026~1030 的提交验收依赖（不配齐则门禁拒）；读文档的接手 AI/人依赖 `CAPABILITY-ROUTING.md` 与提示词理解能力边界；门禁自身是执行点 |
| 如何整体删除？ | 本单是「声明与登记」配套：若母单 REQ-1025 整组撤销，回退 `CAPABILITY_TOOL_MAP`/`VALID_CATEGORIES`/路由表/提示词/功能条目/断言登记对应的新增行即可（git 回滚或按本次改动面逐处删）；产品运行时代码不因本单增加新模块，删除零迁移 |

## 6. 范围外

- 不做新的产品功能（工具实现本身在 REQ-1026~1030 各自需求单）。
- 不改动既有 13 个工具的声明、路由与断言（除非分类新增导致必要的同步）。
- 不新增门禁脚本种类；本单只把现有门禁的必填项补齐并按要求登记（若评审认为需要新门禁检查「工具需确认声明」，另立）。
- 不做提示词的风格大改或意图匹配算法重构（沿用 INTENT-MATCHING.md 规则）。
- 不写性能/负载测试。

## 7. 依赖

- 母单：[REQ-1025](REQ-1025-code-dev-script.md)；指令 D-135 / D-136。
- 被配套的功能需求：[REQ-1026](REQ-1026-dev-workspace.md)、[REQ-1027](REQ-1027-file-edit-search.md)、[REQ-1028](REQ-1028-command-exec.md)、[REQ-1029](REQ-1029-runtime-probe.md)、[REQ-1030](REQ-1030-output-cap.md)。
- 既有：`tools/dev/check-capability-sync.py`（B4/B6/B6b/B7/B8/B9/B11/B13）、`tools/dev/check-doc-sync.py`、`tools/dev/check-doc-rules.py`、`tools/dev/check-ledger-shard.py`、`tools/dev/assertion_registry.py`、`docs/dev/CAPABILITY-ROUTING.md`、`docs/dev/INTENT-MATCHING.md`、`docs/test/TESTING.md`、`docs/test/DELIVERY.md`、`tools/dev/gen-html-docs.py`、`ui/assets/translate.json`。

## 8. 风险

| 风险 | 说明 | 应对 |
|---|---|---|
| 配套滞后导致实现完成了但提交被拒 | 门禁是硬拦，补登记的活容易被忽略 | 与实现同一任务内交付（每个功能需求的验收已含门禁全绿）；本单可作为横切检查清单，交付前逐项过 |
| 新增 `dev` 分类的连锁面 | `VALID_CATEGORIES`、`FeatureManual::categories()`、QML 图标映射、功能页、`gen-html-docs.py` 分组都要同步 | 评审先定分类归属：优先复用现有 `files`（本地文件）降低连锁面；若新增须一次性列清单并写进任务卡 `paths_allow` |
| 提示词越写越长 | 开发场景规则堆进 `kSystemPrompt` 可能挤占原有路由规则 | 规则写成精炼关键句；B13 关键句检查不放松；与既有搜索/令牌优先级规则统一列表 |
| 同义词泛化引发误触发 | 如「运行」「写」这类短词会抢现有意图 | 遵循 B6b 与 INTENT-MATCHING.md 规则 9（便捷性不回归），新增词不得让既有整句式短表述回归候选 |
| 上下文注入泄露 | `buildContext` 若把工作区文件路径全量注入可能暴露敏感目录结构 | 只注入元数据（工作区是否配置、当前路径是否有效），不注入文件内容与整棵目录树 |
| 断言登记与全仓范围同步遗漏 | 断言范围散落多份文档 | 用 `sp.py preflight` + `check-doc-sync.py` 机械校验；不手工抄 |

## 9. 优先级与理由

P1。这组能力要能被模型「看见、选对、用对」并在提交时不被门禁拦，必须把路由/提示词/分类/同义词/断言配套当作交付物的一部分；它与功能需求同批落地，单独列单是为了可追踪、可验收。不做的话：新工具要么提交被拒、要么装上模型不会用、要么误触发既有能力。

---

## 评审记录

（待评审时填写：评估完整性、遗漏风险、副作用；结论登记 `DIRECTIVES.md`。）

---

## 变更记录

| 日期 | 变更 | 说明 |
|---|---|---|
| 2026-12-24 | 创建 | 按用户要求（D-136）从 REQ-1025 拆出的子需求单：门禁与路由配套 |
