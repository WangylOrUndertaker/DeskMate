# PLAN-D-93 通用智能匹配策略 + 输入框复制粘贴规则（T-976）

> Plan 先行 · 独立评估。用户报"匹配痛苦"，附截图复现：`/读取文件 <文件绝对路径> F:\…exe 这个文件是什么` → 报错。

## 一、根因（代码事实）

1. **菜单填占位符**：pickSkill 把 `slashUsage`（含 `<文件绝对路径>`）整串填进输入框，用户在其后补路径 → 参数串含占位符。
2. **整串当参数**：runSlashCommand 把命令后**全部剩余文本**当第一个必填参数 → "占位符+路径+问句"整串被当路径 → "需要绝对路径"报错。
3. **三件事混在一层**：命令识别、参数提取、自然语言理解没有分离，任何混合输入必炸。
4. 描述冗长（`<文件绝对路径>` 模板傻）；部分输入框无 selectByMouse（复制粘贴不全）。

## 二、通用策略（四层分离，扩展只声明不改核心）

```
用户输入
 ├─ 有 / 前缀 ─→ ① 命令识别：/命令 + aliases 别名表匹配 ToolSpec
 │               ② 参数提取：按 params[].kind 提取（path 正则/nl 剩余），不整串吞
 │               ③ 问句路由：剩余自然语言 → 有AI交模型 / 无AI附结果
 └─ 无 / ────→ ④ 有AI：function calling（语义）；无AI：别名命中→执行/建议，否则引导
```

- **ToolSpec 增**：`aliases`（QStringList，命令别名）、`params`（QJsonArray，每项 {name,kind,description}，kind=path|nl）。paramsJson 仍供 OpenAI tools（模型侧），params 供本地提取（人侧）——两份同源声明，插件一次写清。
- **extractArgs(spec, argStr)**：path kind 用正则 `(?:[A-Za-z]:[\\/]|\\\\)[^\s"<>|]+|"[^"]+"` 提取首个路径 token（去引号）；nl kind 取去掉已提取路径后的剩余文本。返回 {args, leftover}。
- **resolveCommand(word)**：先 title 精确，再 aliases 包含，再 name 精确。
- **问句路由**：leftover 非空时，有 AI 把工具结果+leftover 交模型续答（复用工具循环）；无 AI 结果后附 leftover 提示"如需进一步分析请配置 AI"。read_file 取数工具 leftover 交模型最自然。
- **无 / 无 AI**：遍历 localCallable 工具，输入含其 title/aliases 之一→视为命中，提取参数执行；否则回友好引导（列出可用 /命令）。不瞎猜。

## 三、描述精炼（全仓）

- slashUsage：`/读取文件`、`/列出目录`、`/设提醒`、`/查任务`（纯命令，菜单填它+空格）。
- 菜单副标题/功能页 examples：一句话精炼（"读取文本文件内容"等），不写 `<占位符>`。
- description（给模型）：保留语义但精炼。
- 报错：精炼一句话（"路径需以盘符开头"等）。

## 四、R10 复制粘贴门禁

- check-ui-spec 增 R10：所有 `TextInput {`/`TextArea {`/`TextEdit {` 块必须含 `selectByMouse: true`（豁免行内 ui-spec-allow R10 +≥6字理由）。
- 补齐：TodoPage newInput、SettingsPage urlField/modelField/keyField（TextInput 默认 selectByMouse=false）。ChatPage inputArea(TextArea 默认 true 但显式写)、bubbleText/FeishuSetupCard 已有。
- 负向：注入无 selectByMouse 的 TextInput → R10 红。

## 五、独立评估（风险/兜底）

- **path 正则误提取**：nl 文本里含盘符串（如"看 C:\ 盘"）可能被当路径——但仅对 path kind 工具生效，且提取后 leftover 仍交模型，误判可被模型纠正；负向验证覆盖。
- **别名冲突**：两工具别名重叠→resolveCommand 取注册序首个；登记表别名互斥由评审守。
- **无 / 无 AI 命中误触发**：仅当输入**包含**完整 title/alias 才命中（D-56 准入：不单独常用词触发），否则引导，不瞎执行。
- **问句路由有 AI 复用工具循环**：leftover 作为新 user 消息+工具结果上下文续答，不新开硬编码桥。
- 不做：语义级模糊匹配（无 AI 时不猜）、飞书桥迁移（D-92 例外保留）。

## 六、强制约束落点

| # | 标准 | 执行点 |
|---|---|---|
| R10 | 输入框必须 selectByMouse | check-ui-spec R10 |
| M1 | 菜单不填占位符 | pickSkill 只填 /命令（代码+截图验证） |
| M2 | 参数按 kind 提取不整串吞 | extractArgs + 截图场景复现断言 |
| M3 | 别名/params 声明式扩展 | 新插件只声明不改核心（diff 核验） |
