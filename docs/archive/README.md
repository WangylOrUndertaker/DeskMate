# 归档区（archive）

> **冷内容归档**：只放「追溯时才需要」的历史正文，不与「当前状态」混放。
> 由 D-120 / T-1002 设立。**日常接手不必读这里，不读也没关系**——要查某条指令的落地过程、
> 某个已交付任务的完整验收细节时，才按指针进来。
>
> **一句话：没有具体问题就别打开这个目录。** 需要追溯时按编号直达单个文件（见下方「怎么查」），
> 或直接跑 `python tools/dev/sp.py ledger <D-xx|T-###>` 让脚本聚合。

## 内部结构（按来源分类，不平铺）

归档区内部**按来源台账分子目录**，每类一个文件夹，文件按编号命名，便于定位：

```
docs/archive/
├── README.md            ← 本说明
├── directives/          ← 指令台账迁出的落地过程（D-xx.md）
├── tasks/               ← 已交付历史任务卡 + 早期任务验收叙述（T-###.md）
├── delivery/            ← DELIVERY 迁出的长验证细节（<ID>.md）
├── requirements/        ← 已交付需求单（REQ-###-slug.md）
└── plans/               ← 已完成 PLAN（PLAN-D-xx.md）
```

- `directives/D-xx.md` —— 指令台账里迁出的「落地过程 / 排查步骤 / 被推翻方案细节」。
  主台账 `docs/DIRECTIVES.md` 的 `### D-xx` 只留结论摘要 + 指向这里的指针。
- `tasks/T-###.md` —— **已交付历史任务卡**（含完整验收叙述）。`docs/dev/tasks/` 只保留
  最近 1 张卡供 R3 校验 + 当前活跃任务卡；其余已交付卡归档这里。
- `delivery/<ID>.md` —— DELIVERY 迁出的长验证细节（按需）。
- `requirements/REQ-###-slug.md` —— **已交付需求单**。ROADMAP 索引留指针；
  未交付需求单 + REQ-POOL + TEMPLATE 留 `docs/dev/requirements/`。
- `plans/PLAN-D-xx.md` —— **已完成 PLAN**（对应任务已交付）。未完成的留 `docs/dev/`。

> 归类原则：**一类一目录，目录内按编号一文件**。新增归档类别须在 check-ledger-shard.py
> 的 ARCHIVE_CATEGORIES 登记。日常接手完全不进这里；追溯时按指针直达对应文件。
>
> **完成即归档（S8 门禁强制，D-120/T-1004）**：已交付需求单 / 已交付历史任务卡（最多留 1 张最近卡）/
> 对应任务已交付的 PLAN，必须归档这里、原位留索引指针；未完成的留外头。
> 后期 AI 通过索引按需查询（`sp.py ledger`），不需要的内容不进上下文。

## 门禁豁免（与 tasks/ 同逻辑）

本目录由台账按编号索引，**不要求**进 README 文档地图逐条链接、不计入「项目文档份数」、
不要求出现在 README 目录树的二级目录列举（`docs/archive/` 整体一行即可）。
豁免登记在 `check-doc-sync.py`（DOC_INDEXED_BY_LEDGER / IGNORED_DIRS）与
`check-doc-facts.py`（fact_md_files）。

## 怎么查

```
python tools/dev/sp.py ledger D-119      # 运行时聚合：主表结论 + 归档过程，一次看全
python tools/dev/sp.py ledger T-1000     # 任务的完整验收（主表摘要 + 任务卡/归档细节）
```

> 原则：**主表保骨架与当前状态，归档保历史正文**。两者用指针连接，
> 解析器只读主表骨架（零改动），追溯时才经指针进归档。
