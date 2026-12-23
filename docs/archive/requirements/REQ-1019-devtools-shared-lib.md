# REQ-1019 门禁脚本共享库：扫描/读取/对账/报告逻辑去重收口 tools/lib

> 状态：已交付（T-1019/D-129）
> 优先级：P1（P0~P1000，分级规则见 [ROADMAP](../ROADMAP.md)）
> 来源：D-129（用户指令，见 [DIRECTIVES](../../DIRECTIVES.md)）
> 对应任务：T-1019（见 [TASKS](../TASKS.md)）

---

## 1. 背景与问题

工具脚本（tools/dev 35 个 .py，约 1.1 万行）里，「仓库根定位 / 文本读取 / Markdown 表格切分 / ✅❌ 报告 / 文本写入」这五类基础动作被各脚本各抄一份：ROOT 三层 dirname 出现 23 处、read 16 处（7 种编码/拼接口径）、split_md_row 5 处（字节级一致）、fail/ok 4 处、write 3 处。同一口径多份副本，改一处必须记得改其余，迟早对不上——这正是项目铁律 17「单一事实源」要消灭的形状，却存在于执行铁律的工具自身。

用户拍板（D-129）：把这些**provably 一致**的重复逻辑收口到共享库，对账口径从此单一事实源、改一处全体生效。明确不做：不强制铁律「一进一出」封顶、不冻结流程任务占比（用户澄清流程/铁律都是他遇到问题主动提出的解决过程，非 AI 自发膨胀，不该设限）。

## 2. 目标

tools/lib 共享库落地，tools/dev 各脚本改为 import 它；所有静态门禁与工具脚本**行为零变化**（退出码 + 输出逐行一致），重复 helper 定义清零。

## 3. 用户故事

- 作为后期接手的 AI，我希望读取/对账/报告口径只有一份实现，以便改一处全体生效、不再担心多副本漂移。

## 4. 验收标准（必须可自动化）

| # | 判定条件 | 验证方式 |
|---|---|---|
| 1 | tools/lib 含 repokit/mdtable/report 三模块，各脚本 import 它 | grep 确认无残留本地 read/split_md_row/fail/ok/write/ROOT 定义 |
| 2 | 18 项静态门禁退出码与输出行集合 = 重构前基线 | 逐脚本跑 + 与基线 diff（行集合相等） |
| 3 | 无基线的工具脚本（deliver/shard/archive/audit/gen-html/push_gate/stamp/gen-icon/audit-branches/check-gate）行为 = HEAD 原版 | HEAD 原版 vs 重构版 dry-run/只读输出对比 |
| 4 | preflight 全绿 | python tools/dev/sp.py preflight |
| 5 | 脚本总行数下降 | tools/dev+tools/lib 合计 < 基线 11247 |

## 5. 架构四问（新功能必答，WORKFLOW §六规则 3）

| 问 | 答 |
|---|---|
| 放哪一层？ | tools/lib（流程元区，与 tools/dev 同级，不参与产品编译） |
| 依赖谁？ | 仅 Python 标准库（io/os/re）；不依赖产品代码任何层 |
| 被谁依赖？ | tools/dev 下 26 个门禁/工具脚本 import；产品 exe 不依赖 |
| 如何整体删除？ | 删 tools/lib/ + 各脚本恢复本地 helper 定义即可；产品编译完全不受影响（tools 不进 CMake） |

## 6. 范围外

- 不合并**行为不一致**的同名函数（git ×5 / staged_files ×2 / qml_files ×2 / strip_qml_comment ×2 各有差异，合并会改门禁行为，违反「零变化」验收）。
- 不强制铁律一进一出、不冻结流程任务占比（D-129 用户明确撤销）。
- 不动产品代码（core/features/integration/platform/interfaces/ui/app 零改动）。
- 不追求行数大幅下降：普查证实重复集中在小 helper（约 250~300 行毛重复），大头是各脚本互不相同的检查逻辑，非复制粘贴。

## 7. 依赖

- 无前置任务。基线采集自当前 main（HEAD）。

## 8. 风险

- 编码口径差异：read 有 strict/replace 两种、相对/绝对路径两种、split 行列表一种——共享 read 用参数显式保留各脚本原口径，逐调用点对齐，避免静默改行为。
- importlib 加载兼容：assertion_registry/check-gate/sp 被其他脚本以 spec_from_file_location 加载，__file__ 仍指向原位置，ROOT 收口后须保证 sys 已 import（assertion_registry 原缺 import sys，已补）。
- 行数收益低于初估：3~5k 是未普查前的推断，实际净减约 123 行；核心价值是单一事实源而非行数，如实登记不夸大。

## 9. 优先级与理由

P1。不做则工具自身持续多副本漂移，违背铁律 17；做则后期所有门禁维护降本。零产品风险（脚本层重构，门禁基线兜底）。

---

## 变更记录

| 日期 | 变更 | 说明 |
|---|---|---|
| 2026-12-23 | 创建 | 初版（new-task.ps1 骨架） |
| 2026-12-23 | 交付 | 共享库落地 + 26 脚本收口 + 行为零变化验证；归档 |
