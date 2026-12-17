# PLAN-D-95 意图匹配架构 + 富 chip + 扩展强制门禁（T-978）

> Plan 先行 · 独立评估 · 用户评审拍板（①方向认可 ②Ph1+Ph2+Ph3 全做 ③离线轻量语义 ④富 chip）。
> 追加诉求：后期新增功能必须有门禁强制按本方法做。

## 一、现状痛点（代码事实）

- P1 resolveCommand 只认 title/name/aliases 精确相等 → "/读一下文件"不命中。
- P2 tryLocalNaturalLanguage 用 contains(别名) → "我不想读文件"误执行、"看看这文件讲啥"漏匹配。
- P3 无同义/近义/语义层，aliases 人工穷举不尽。
- P4 extractArgs path 正则只抓首个 token，多路径/中间路径/中文标点粘连提取错。
- P5 无上下文，"再读一遍/换另一个"无法承接。
- P6 兜底只列命令，无纠正路径。
- P7 /命令是纯文本（pickSkill 填 usage+" "），可误删误改、无样式、无参数提示。
- P8 菜单仅 title+description，无参数/示例/分类。

## 二、模块划分（新增 IntentResolver，不动总线/工具循环）

```
输入 → IntentResolver
  ① Normalize  全角/空白/标点归一
  ② SlashChannel  /前缀模糊命令（编辑距离≤2/前缀/同义）
  ③ RuleChannel  同义词表 + 字符 bigram 相似度（离线零依赖）
  ④ NegationGuard  否定/询问拦截（否决权，降级澄清）
  ⑤ ContextStore  上轮 intent/args TTL5min 指代消解
  ⑥ Arbiter  置信仲裁 ≥0.8执行 / 0.5-0.8候选 / <0.5澄清
  ⑦ Fallback  top1-3 候选 + 真实示例
  → IntentResult{toolName,args,confidence,source,leftover}
  → CapabilityBus.invokeTool（现有不改）
```

放 core/（组合根装配，可被 conversation 引用；不依赖 features）。

## 三、互补策略

| 场景 | 主 | 辅 | 仲裁 |
|---|---|---|---|
| 有AI自然语言 | Semantic(function calling) | Rule 否决 | 模型 intent + NegationGuard 拦截 |
| 有AI /命令 | Slash | Semantic 补槽 | 命令明确直接执行 |
| 无AI /命令 | Slash 模糊+同义 | — | 距离≤阈值/同义→执行否则候选 |
| 无AI自然语言 | Rule 同义+bigram | — | 命中且非否定→执行；低置信候选/澄清 |

规则层有否决权：否定（不要/别/不想/不用）/询问（是什么/什么意思/怎么/吗）即使语义判中也降级澄清。

## 四、同义近义与上下文

- 同义词表：ToolSpec.synonyms（插件声明）。
- 模糊：编辑距离≤2 + 前缀包含（命令通道）。
- 离线轻量语义：字符 bigram Jaccard 相似度（零依赖，仅候选不直接执行）。
- ContextStore：{toolName,args,ts} TTL5min；"再/又/重新"复用 tool+args；"换/另一个"复用 tool 参数待补；"它/这个"指代上轮对象；仅当前句无明确新意图时承接。

## 五、兜底

候选 top1-3（相似度排序）+ 真实可执行示例（从 params/examples 生成）+ "输入 / 查看全部"。低置信澄清问句给 2-3 真实示例。

## 六、Ph3 富 chip

- CommandChip.qml：原子对象，accentSoft 底 + accent 字 + radiusSmall + ✕（整体删）。
- 光标不可入 chip 内；Backspace 在 chip 后且参数空→整体删 chip；点击 chip 选中。
- 参数区普通文本（R10 复制粘贴保持）+ 占位提示（fieldPlaceholder）+ 缺必填参 chip 描边 warning。
- 菜单卡片：图标 + 命令名 + 分类标签 + 一句话说明 + 参数提示 + 真实示例。
- 发送：chip→toolName，参数区→extractArgs，结构化不靠字符串切分。

## 七、扩展强制门禁（机械可判，pre-commit 物理拦）

| 门禁 | 强制 | 执行点 | 负向 |
|---|---|---|---|
| G-INTENT | 新工具 synonyms≥1 + examples≥1 | check-capability-sync B6 扫 registerTool | 无 synonyms 注入→红 |
| G-NEG | 否定/询问否决不可绕过 | IntentResolver 统一拦截（代码强制） | 否定句对任何工具不执行 |
| G-CHIP | /命令必须走 CommandChip | check-ui-spec R11 禁纯文本填命令 | 纯文本填命令注入→红 |
| G-SRC | 示例从 examples 派生不得手写 | check-doc-sync 同源校验 | 手写示例≠examples→红 |
| G-CORE | 新插件核心零改动 | check-task-card 白名单+diff | 改 IntentResolver→越界拒 |

## 八、分阶段（本轮 Ph1+Ph2+Ph3+Ph4 全做）

- Ph1：Normalize+同义词表+模糊命令+bigram+否定询问拦截+候选兜底+ContextStore。E35/E36+语料集。
- Ph2：有AI语义通道+Arbiter 置信仲裁+否决。语料集有AI段。
- Ph3：CommandChip 富 chip+菜单卡片+参数提示+缺参 warning。E37/E38+截图。
- Ph4：本地学习表（点候选→记映射下次命中；显式纠正→负样本降权；可导出 synonyms 补充）+扩展机制（examples 派生菜单/功能页文案同源 G-SRC）。E39/E40。隐私：学习表只存本地不上传。
- 门禁 B6/R11 随 Ph1/Ph3 交付。

## 九、风险与验证

| 风险 | 兜底 | 验证 |
|---|---|---|
| 语义误判执行 | 否定/询问否决+置信阈值+中置信候选 | 负向语料 0 误执行 |
| 模糊过宽误中 | 距离阈值+同义评审 | 相似异义语料对 |
| chip QML 复杂度 | 原子对象+整体删，富 chip 渐进 | 交互断言+截图零WARN |
| 上下文承接错 | TTL+仅无新意图承接 | 多轮语料 |
| 离线相似度不准 | 仅候选不直接执行 | 候选命中率 |

验证：intent_corpus.json（正例/负例/多轮）+ E35-E38 + 交互截图 + 门禁负向（B6/R11）。
