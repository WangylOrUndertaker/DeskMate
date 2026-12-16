# PLAN-D-89 测试分层与提速（T-971）

> 来源：D-89（用户三项拍板：①三档分层+真定向 ②环境按日摊销+证据口径 ③稳定编号+退役登记）。
> 第四分叉「交互层验收升硬门禁」用户未选，**不在本 Plan 范围**。
> 铁律 9：先 Plan、独立评估、再执行。评估结论已写回 D-89「结论与约束」。

## 一、目标（可验证）

1. 常规产品提交自测耗时从 ~17s 降到 ~6-8s（环境检查当日复用省 ~12s；定向真跳过省无关断言执行）。
2. 静默失效类核心契约（托盘/切页/待办/提醒/通知）任何改动必跑，一条不丢。
3. 死测试可凭退役登记正常删除，不再被"编号连续"绑架。
4. 关键问题可检出能力不降：指纹绑定 + 串行区自动升级全量 + 发版全量兜底。

## 二、改动面（按层）

| 文件 | 改动 | 层 |
|---|---|---|
| `tools/dev/assertion_registry.py` | **新增**：断言唯一事实源（编号→档→触发路径→退役状态）+ 必跑集推导 | 流程 |
| `app/selftest.h` / `app/selftest.cpp` | runSelfTest 增 `--only` 真跳过；core 恒跑；输出必跑集标记 | app（表现入口） |
| `app/main.cpp` | 解析 `--only` 传入 runSelfTest | app |
| `tools/dev/selftest.ps1` | 分档执行/真定向/-Full；环境段读 .envcheck-passed 当日复用；证据写必跑集 | 流程 |
| `tools/dev/plan-tests.py` | 改读注册表；输出必跑集 + 串行区升级判定 | 流程 |
| `tools/dev/check-gate.py` | 增 envcheck/env-digest 子命令；selftest 证据改"指纹+必跑集⊆通过集" | 流程 |
| `tools/dev/check-doc-sync.py [1]` | 连续性改注册表驱动（退役留空档合法） | 流程 |
| `tools/dev/hooks/pre-commit` | 环境段改读 .envcheck-passed | 流程 |
| `tools/dev/sync-github.ps1` | 环境段改读 .envcheck-passed | 流程 |
| TESTING/WORKFLOW/GUIDE/README/PROCESS-CHECKLIST/IMPLICIT-CONTRACTS | 同步分级表/底线/证据口径/退役表/命令协议 | 文档 |

## 三、关键设计决定

1. **注册表是唯一事实源**：档位、触发路径、退役状态都在 `assertion_registry.py`；
   selftest.ps1 / plan-tests / check-gate / check-doc-sync 全部读它，不各抄一份。
2. **必跑集 = A 档 ∪ 改动命中的 B 档**；碰串行区/共享接线 → 升级全量（A∪B）。
3. **真定向**：C++ 按 `--only` 裁剪执行（core 恒跑），不再"内部全跑只收窄校验"。
4. **环境摊销判据**：`.envcheck-passed` 记 `date=YYYY-MM-DD envdigest=<环境相关代码指纹> console=ok single=ok`。
   当日 + envdigest 一致 → 复用；跨日或环境相关代码（子系统/单实例/启动）变了 → 重跑。
   **环境相关指纹独立于产品全量指纹**：改业务代码不作废环境结论，改启动/子系统才作废。
5. **证据口径**：`.selftest-passed` 记 `digest + scope=<本次通过集>`；check-gate 验
   `digest==当前暂存区指纹` 且 `必跑集 ⊆ scope`。指纹算法（git hash-object 归一）不改。
6. **退役登记**：注册表 `retired={编号:理由}`；check-doc-sync [1] 活跃断言须全在册，
   退役编号允许空档；TESTING 退役表与注册表对账。

## 四、验证方式（含负向）

- 正向：完整 selftest E1~E31 全 PASS 退出码 0；preflight 全绿；定向 `-Only E28,E29` 真只跑剪贴板组+core。
- 负向：① 退役一个活跃断言但注册表未标退役 → check-doc-sync [1] 必红；
  ② 必跑集含 E25 但 scope 不含 → check-gate selftest 必拒；
  ③ 环境标记跨日 → 强制重跑；④ 改 CMakeLists → plan-tests 判全量。
- 计时：定向+环境复用实测 vs 旧 ~17s。

## 五、固定流程与强制约束（用户 2026-12-16 追问拍板）

**结论：三项调整定义为固定流程，对任何执行 AI 具强制约束，按门禁机制逐步执行；
凡机械可判的未按标准执行一律判不通过（拒绝提交/推送）。** 依据铁律 18（规则必须带执行点）
与 D-46（能机械判定的必须做成门禁）。约束分两级，如实标注：

### 5.1 硬门禁（物理拦下，违反即不通过）

| # | 标准 | 执行点 | 不通过条件 |
|---|---|---|---|
| G1 | 活跃断言全部登记于注册表，编号在册 | check-doc-sync [1] | 代码有活跃断言但注册表/TESTING 漏登；或引用不存在编号 |
| G2 | 退役必须登记（注册表 retired + TESTING 退役表） | check-doc-sync [1] | 删断言但无退役记录（空档无解释） |
| G3 | 产品代码改动必须有自测证据：内容指纹一致 | check-gate selftest | 无标记 / 指纹≠当前暂存区 / 旧格式 |
| G4 | 本次必跑集 ⊆ 已通过集 | check-gate selftest | 必跑集有断言不在 scope（漏跑核心契约/命中组） |
| G5 | 串行区/共享接线改动 → 必跑集=全量 | plan-tests + check-gate | 碰串行区却只跑子集（scope 不含全部活跃断言） |
| G6 | 环境结论当日有效且绑定环境相关指纹 | check-gate envcheck / pre-commit / sync-github | 标记缺失 / 跨日 / envdigest≠当前 / console|single 非 ok |
| G7 | 定向必须真跳过（core 恒跑） | selftest.ps1 + C++ --only | -Only 仍内部全跑（计时/日志判据）；core 被跳过 |
| G8 | 豁免必须留痕 ≥6 字 | 铁律 20 各开关 | 静默豁免（无理由）一律拒绝 |

### 5.2 靠自觉（判断类，无法静态判定，如实标注）

| 标准 | 为何不能机械判 |
|---|---|
| 新增断言必须"能失败"（附负向验证） | "什么错误实现会让它红"是设计判断；脚本只能验存在性，验不了有效性 |
| 触发路径映射是否覆盖真实影响面 | 映射完整性属评审；漏映射由"未命中→保守全量"兜底，但"该映射未映射"靠评审 |
| 交互改动是否补 IPC/截图 | 本轮**未升硬门禁**（用户未选第四分叉）；仍按 D-87 靠自觉 + 交付验收步骤 |

### 5.3 约束范围

- **适用**：本仓库（F:\桌面宠物）任何 AI/人的产品代码提交与推送。
- **不适用**：纯文档/工具改动（无产品代码指纹变化，G3-G7 自动跳过）；其他项目（按用户跨项目规则）。
- **发版/架构变更**：在固定流程之上额外要求 L3 全量（e2e + 性能红线），由 WORKFLOW DoD 守。

## 六、风险与兜底

- 跨功能干扰延迟发现（上限 1 天/1 版本）→ 串行区升级 + 发版全量。
- 注册表与代码漂移 → check-doc-sync [1] 活跃断言对账 + 负向验证。
- 环境摊销误复用 → envdigest 绑定环境相关代码 + 跨日强制重跑。
- 本轮不改 check-gate 指纹算法、不删任何活跃断言、不动交互硬门禁。
