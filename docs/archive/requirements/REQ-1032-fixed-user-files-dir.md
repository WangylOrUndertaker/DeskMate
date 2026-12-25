# REQ-1032 用户文件目录固定为保存根/用户文件（取消可配置项）

> 状态：已交付（T-1032）
> 优先级：P1
> 来源：D-137（用户指令，见 [DIRECTIVES](../../DIRECTIVES.md)）
> 对应任务：T-1032（见 [TASKS](../TASKS.md)）

---

## 1. 背景与问题

用户要求去掉「用户文件目录」这个可配置项，统一固定为 `保存根/用户文件`（用户另表示「工作区是否默认保存根/工作区」还要再想想，本轮不动 REQ-1026 的工作区默认方案）。

现状（改动前）：`SettingsStore` 暴露 `userFilesDir` Q_PROPERTY / `setUserFilesDir` / `defaultUserFilesDir`，值存 `settings.json` 的 `userFilesDir` 键；设置页「存储与路径」分类共 3 行（保存路径 / 用户文件目录 / 规则目录），第三行打开 `SettingsEditDialog` 的 `userFilesDir` 场景，草稿保存才落盘；`LocalFilesExtension` 构造注入 `SettingsStore` 取用户文件目录；文案 key `#000559`~`#000561`；单测 `settingsUserFilesDir` 与断言 E53/E74/E77 依赖该可配置项。

问题：用户文件目录本应是「保存根之下的固定子目录」（与程序数据分开），做成可配置项后多一个配置入口、一个持久化键、一个编辑子窗口，且允许它指到保存根之外，增加理解成本与迁移面。

## 2. 目标

用户文件目录固定为 `保存根/用户文件`（`DataPaths::defaultUserFilesDir()` 唯一事实源，不可配置）：设置页「存储与路径」只保留「保存路径 / 规则目录」两行，无用户文件目录行与该编辑子窗口；`settings.json` 升 schema v5，迁移时清掉旧的 `userFilesDir` 键；`write_file` / `list_dir` 缺省路径走固定目录；类别子文件夹（文档/表格/图片/代码/数据/其他）、带子目录相对路径尊重结构、绝对路径原样、`..` 逃逸拒绝等行为不变。

## 3. 用户故事

- 作为用户，我不必再操心「用户文件目录去哪配」——它固定就在保存路径下的「用户文件」文件夹里，和程序自己的会话/设置/日志分开。
- 作为用户，我在设置页「存储与路径」只看到保存路径和规则目录两项需要我改的东西。
- 作为老用户，升级后设置里旧的用户文件目录配置自动清掉，已落盘的文件保持原处，不会丢。

## 4. 验收标准（必须可自动化）

| # | 判定条件 | 验证方式 |
|---|---|---|
| 1 | `DataPaths::defaultUserFilesDir() == saveRoot() + "/用户文件"` 且 ≠ saveRoot；`SettingsStore` 无 `userFilesDir` Q_PROPERTY / setter | 单测 `settingsUserFilesDir`（`indexOfProperty("userFilesDir") == -1`） |
| 2 | schema 当前版本 = 5；v2/v4 旧 JSON 迁移到 v5 时 `userFilesDir` 键被清除、版本号=5、幂等 | 单测 `settingsMigratesLegacyFile` / `settingsMigrateLegacyJson` / `settingsMigrateIdempotent` / `settingsLoadLegacyFile` / `settingsV2ToV4NormalizesSiteKeysAndDropsOldTemplates`；E65 |
| 3 | `write_file` 纯文件名落 `保存根/用户文件/<类别>/<文件>`（目录自动创建）、读回一致；`../` 逃逸拒；空内容拒；测后清理探针 | E53 |
| 4 | 类别分组六类路由、子目录相对路径尊重结构、绝对路径原样、`..` 逃逸拒、`list_dir` 缺省列该固定目录（见类别文件夹） | E77（①~⑥） |
| 5 | 设置页存储分类正好 2 行（保存路径/规则目录）；无 `userFilesDir` 编辑场景（`sceneH = 0`）；编辑弹窗场景清单不含 `userFilesDir` | E77 ⑦、E74 ④b |
| 6 | 能力上下文注入「用户文件目录：固定位于保存目录下，不是可配置项」；`translate.json` 无 `#000559`~`#000561` 且无悬空引用 | `check-text-id.py` + E77 + 代码审查 |
| 7 | 全量门禁绿：`selftest.ps1 -Full` E1~E80 全 PASS 退出码 0、`unit-tests` 全 PASS、`sp.py preflight` 全绿 | 三个命令全绿 |

## 5. 架构四问（新功能必答，WORKFLOW §六规则 3）

| 问 | 答 |
|---|---|
| 放哪一层？ | 路径唯一事实源留在 `platform/DataPaths`（`defaultUserFilesDir()`）；去配置项改 `core/SettingsStore`（删成员/属性/迁移升 v5）、`features/localfiles/LocalFilesExtension`（去 SettingsStore 依赖）、`core/AppCore`（装配与能力上下文）；界面改 `ui/qml/settings/SectionStorage.qml`、`ui/qml/SettingsEditDialog.qml`、`ui/assets/translate.json` |
| 依赖谁？ | `features/localfiles` 只 include `platform/DataPaths.h`（不再 include `core/SettingsStore.h`）；`core/AppCore` 已 include `platform/DataPaths.h`；`ui/qml` 只绑 QML 属性（不再绑 `petSettings.userFilesDir`） |
| 被谁依赖？ | `write_file` / `list_dir` 缺省目录、能力上下文、单测/断言 E53/E65/E74/E77、文档台账 |
| 如何整体删除？ | 纯减法：回退 `SettingsStore` 的删除（恢复 `userFilesDir` 属性/setter 与 v4 版本号）、`LocalFilesExtension` 构造注入、QML 行与场景、translate 三 key 即回原状；无新模块、无新依赖、无新持久化文件 |

## 6. 范围外

- 不改 REQ-1026 的工作区默认方案（用户仍在思考「工作区是否默认 `保存根/工作区`」）。
- 不搬已落盘的用户文件：旧 `userFilesDir` 指向的目录内容保持原处，只有之后的新文件走固定目录。
- 不改 `DataPaths::relocate` 的迁移清单（用户文件目录此前就不在迁移清单内）。
- 不改类别路由表（六类及扩展名清单不变）、不改 `read_file` / `match_rule` 行为。
- 不做「用户文件转工作区」的联动。

## 7. 依赖

- 前序：T-1018 / D-128（用户文件独立目录 + 类别分组，已交付）、T-986 / D-103（write_file 初版）、D-111（保存根收口）。
- 既有断言：E53 / E65 / E74 / E77、单测 `settingsUserFilesDir`。
- 既有文档/台账：TESTING / DELIVERY / TASKS / ROADMAP / DIRECTIVES / IMPLICIT-CONTRACTS / ARCHITECTURE / CAPABILITY-ROUTING、`gen-html-docs.py` FEATURE_GROUPS。

## 8. 风险

| 风险 | 说明 | 应对 |
|---|---|---|
| 老用户设置里的旧键残留 | `settings.json` 留着 `userFilesDir` 键会成死配置 | v5 迁移 `out.remove("userFilesDir")` + 单测/E65 断言 |
| 旧用户文件「找不到」 | 之前改过自定义目录的用户，新文件不再落那 | 明确不搬旧文件（用户确认）；能力上下文与文档口径写「固定位于保存目录下」 |
| 测试依赖旧 API 编译不过 | 单测/E53/E74/E77 原来调 `userFilesDir()/setUserFilesDir()` | 全部改判为固定目录 + 清理探针；单测断言无 Q_PROPERTY |
| 用户面文档写变更过程触发 R2 | 用户面三文档禁词（已删除/不再支持/原来…） | FEATURE_GROUPS 只写当前状态；重生成后 `gen-html-docs.py --check` + `check-doc-rules.py` |
| 悬空文案 key | 删 key 后 QML 仍引用或 key 缺失 | 先确认引用点后删 `#000559`~`#000561`、保留仍被占位用的 `#000027`；`check-text-id.py` 校验 |

## 9. 优先级与理由

P1。这是用户明确拍板的小范围收敛（去一个配置项、固定一个目录），改动集中在存储配置与一处 QML 行/场景，风险低、收益是少一个配置入口与持久化键；不做则设置页多一行、多一个子窗口、多一个死配置键，且用户文件目录可指到保存根之外与「用户文件与程序数据分开存放」的模型不一致。

---

## 变更记录

| 日期 | 变更 | 说明 |
|---|---|---|
| 2026-12-24 | 创建 | 按用户要求（D-137）去掉用户文件目录可配置项、固定为保存根/用户文件；任务 T-1032 |
