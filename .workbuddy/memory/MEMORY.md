# DeskMate Spirit Pet 项目长期记忆

## 项目定位（D-09 用户确认）
- 产品是**办公助手**，桌面宠物是第一种表现形态（可替换）
- 核心能力顺序：WorkBuddy / 飞书接入 → 消息提醒 → 待办提醒

## 文档事实源（铁律 2）
- 需求与优先级：只在 `docs/dev/TASKS.md`
- 交付状态：只在 `docs/test/DELIVERY.md`（通过 T-### 引用）
- 架构规则：`docs/dev/ARCHITECTURE.md`（check-deps.py 自动校验）
- 研发流程：`docs/dev/WORKFLOW.md`（七阶段）
- 产品方向：`docs/dev/ROADMAP.md`

## 汇报规范（铁律 13，用户指令 ③）
只汇报三件事：响应了哪条需求 / 交付结果 / 无法解决的疑问。过程与改动清单不向用户展开。

## 技术约定
- Qt 5.15.2 msvc2019_64 + C++17；QML 仅视图
- 六层：app → 表现(features/pet,ui) → 能力(features/*) → 集成(integration) → 内核(core) → 契约(interfaces) → 平台(platform)
- 自测断言 E1~E6；selftest 退出码必须为 0
- 提交格式 `<类型>(T-###): <描述>`；分支 `feature/T-###-<slug>`
- GitHub 同步走 `tools/dev/github_sync.py -b <branch>`（git push 被网络阻断）

## 待跟进项
| 事项 | 等待谁 | 登记时间 |
|---|---|---|
| D-09 产出 GitHub 同步（GH_TOKEN 不在沙箱环境） | 用户执行一条命令 | 2026-12-09 |
| e2e_test.py 8 项 🤖 转为 ✅ | 用户在普通 PowerShell 执行 | 2026-12-09 |
