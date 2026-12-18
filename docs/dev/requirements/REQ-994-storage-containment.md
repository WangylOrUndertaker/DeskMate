# REQ-994 存储层收口——运行时文件一律进保存路径+外部目录门禁

> 状态：已交付
> 优先级：P0（P0~P1000，分级规则见 [ROADMAP](../ROADMAP.md)）
> 来源：D-111（用户铁律：程序所需内容必须在项目路径/保存路径下）
> 对应任务：T-994（见 [TASKS](../TASKS.md)）

---

## 1. 背景与问题

设置/对话/待办/学习表/连接状态/日志/崩溃/贴图全写在 `~/.workbuddy/` 下，文件名仍是 pet3d-state.json、pet-conversation.json、pet-todos.json 等宠物旧名。用户机器上的 `.workbuddy` 是 WorkBuddy 自身目录，重名有碰撞风险；宠物改名遗留从产品名到存储层都未清理，与 README「旧名已全部弃用」不符。用户立铁律：程序所需内容必须在项目路径下；运行生成的内容/配置必须在软件配置的保存路径下；运行时缓存永远在保存路径下（全局性）。

## 2. 目标

所有运行时文件/配置/缓存一律落在用户设置页配的保存根（默认 `%LOCALAPPDATA%/DeskMate`），不再碰 `~/.workbuddy` 与系统 temp/系统缓存目录；旧数据一次性自动迁移不丢、**迁完旧路径内容清理**；**改保存路径后已有内容自动迁新目录、新增内容也存新目录**（用户确认）；**迁移走后台线程不卡界面、成功给提示**（用户要求）；机械门禁 B14 拦住任何新增外部落盘点。

## 3. 用户故事

- 作为用户，我希望我的对话/待办/设置都存在我自己指定的目录，以便不与 WorkBuddy 撞目录、卸载清理可识别、换机可整体搬走。
- 作为接手 AI，我希望任何新增运行时落盘都被门禁强制收口，以便迭代功能不再依赖外部目录。

## 4. 验收标准（必须可自动化）

| # | 判定条件 | 验证方式 |
|---|---|---|
| 1 | 产品代码无自拼 ~/.workbuddy / 系统 temp / QStandardPaths 可写位置作运行时落盘 | 门禁 B14（负向注入必红、豁免必绿、真实仓库绿） |
| 2 | 运行时路径全在保存根下、去宠物旧名、迁移幂等、保存根可配 | selftest E60 |
| 2b | 改保存路径后已有内容迁新目录、迁成功删旧、新数据不覆盖、新增内容落新根 | selftest E61 |
| 2c | 迁移后台线程不卡界面+完成通知 | selftest E62 |
| 3 | 既有功能不破坏 | E1~E62 全 PASS 退出码 0 |
| 4 | 异步工具真链路照常 | verify_web_read / verify_web_search / verify_feishu_tools / verify_rules_files |
| 5 | 分层依赖不破坏 | check-deps.py（integration 不引 platform，回复图目录经组合根注入） |

## 5. 架构四问（新功能必答，WORKFLOW §六规则 3）

| 问 | 答 |
|---|---|
| 放哪一层？ | platform（DataPaths 纯静态工具，无 QObject） |
| 依赖谁？ | 仅 Qt Core（QDir/QFile/QJson/QMutex）；不依赖任何实现层 |
| 被谁依赖？ | core（SettingsStore/AppCore）、features（conversation/todo/feishu）、app（Diagnostics/Bootstrap）；integration 经组合根注入目录 provider，不直接依赖 |
| 如何整体删除？ | 删 platform/DataPaths.* + CMake 两行 + 各调用点回退；但门禁 B14 会拦回退后的外部落盘，故删除须先改判据（登记退役） |

## 6. 范围外

- 凭据（密钥/token）仍走 Windows 凭据管理器（R7/D-108 用户拍板保留），不落明文文件。
- WorkBuddy 联动读取（desk-pet-progress.json / pet-task-snapshot.db）是读另一产品输出，显式豁免（storage-allow B14），不改其约定路径。
- 不做便携模式（exe 旁 data 目录）——用户拍板默认 %LOCALAPPDATA%/DeskMate。

## 7. 依赖

- T-993（D-110 多线程）：worker 线程读保存根，DataPaths 递归锁保证并发安全。
- D-108（R7 凭据管理器）：凭据存储口径不变。

## 8. 风险

- **鸡生蛋**：保存根存在设置里、设置文件又要落保存根 → 固定引导文件 data-root.json 只记保存根（唯一锚点）。已解。
- **迁移死锁**：migrateLegacy 持锁内调 saveRoot 再锁 → 递归锁。已修并 E60 覆盖。
- **杀软误报**：复制+改名旧文件触发启发式（火绒 ADV:Ransom/Genalocker.A）→ 用户点信任；迁移只动 6 个指定文件+logs/crash，不扫整目录，降低命中面。根治待代码签名（另立任务）。
- **旧数据**：搬完改名 .migrated 留底不删，用户确认无误后手动清（待您处理告知）。

## 9. 优先级与理由

P0。用户铁律+门禁要求「立马卡点」；不做则每次迭代都可能再往外部目录写，碰撞与遗留持续累积。

---

## 变更记录

| 日期 | 变更 | 说明 |
|---|---|---|
| 2026-12-18 | 创建 | 初版（骨架） |
| 2026-12-18 | 已交付 | T-994 实现+门禁 B14+E60+四规则同步 |