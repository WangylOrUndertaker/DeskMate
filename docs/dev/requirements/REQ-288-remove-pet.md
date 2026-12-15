# REQ-288 删宠物，DeskMate 只有主窗形态

## 1. 背景

T-286 交付了主窗外壳（`--shell` 分流），T-287 完成改名 DeskMate。宠物形态仍在，
只是不再默认启用。用户要求：

> 「T-288 删宠物，需要保证所有文档都是最新的，把无用的东西都删掉，历史信息你可以评估，
> 不需要的文件删掉，文件中不需要的内容也删掉。但是我们流程不能变，门禁不能变。
> 不确定的内容需要与我讨论，不要擅自都决定了。」

## 2. 用户已确认的三项决策（AskUserQuestion，2026-12-15）

| 决策点 | 用户选择 | 含义 |
|--------|----------|------|
| 8 条宠物专属断言（E1/E2/E3/E4/E10/E12/E26/E28） | **接受减少，但要有替代覆盖** | 允许删，但外壳断言必须扩到覆盖原有业务能力。总数会变，覆盖面不能减 |
| `PetEngine`（914 行，混着宠物行为与业务能力） | **业务能力迁到 AppShell，删 PetEngine** | 不留中间态，架构要干净 |
| 删除范围 | 全选：`ui/assets/pet/`、宠物专属 QML、`PetMenu.qml`、`PetModel`/`PetAnimationController`/皮肤尺寸 + **文档内容也可调整或删除** | 允许动文档内容 |

## 3. 目标

1. DeskMate 只剩**主窗 + 托盘**一种形态，代码里没有宠物。
2. `PetEngine` 的 18 项业务能力**一项不丢**，全部迁到 `AppShell`。
3. 所有文档、HTML、截图与实际一致（门禁必须全绿）。
4. 流程与门禁本身**一个字不改**（不改 `check-gate.py` 规则、不改七阶段、不改铁律）。

## 4. 验收标准

| # | 标准 | 判据 |
|---|------|------|
| 1 | 代码中零宠物残留 | `grep -ri "petview\|petmodel\|petanimation\|petmenu\|onboardingbubble"` 源码命中 0 |
| 2 | 宠物素材已删 | `ui/assets/pet/` 目录不存在 |
| 3 | 业务能力零丢失 | 迁移对照表 18 项逐条断言 |
| 4 | 默认路径就是主窗 | 无 `--shell` 参数时启动主窗（分流参数删除） |
| 5 | 断言全 PASS | 新断言集全绿、退出码 0 |
| 6 | 文档同步 | `check-doc-sync` / `check-doc-facts` / `gen-html-docs --check` 全过 |
| 7 | 门禁未削弱 | `check-gate.py` / `hooks/pre-commit` / `selftest.ps1` 规则与 T-288 前逐字相同 |

## 5. 分步计划（每步独立可验证）

拆成三步，每步都能单独跑通门禁再进下一步 —— 一次性改 3000 行无法定位问题来源。

### 步骤 1：PetEngine 业务能力迁入 AppShell（✅ 已完成 2026-12-15）
- 迁 18 项能力，`AppShell` 成为唯一业务宿主
- 保留 `PetEngine` 文件但**不再加载**（可回退），断言改指向 `AppShell`
- 验证点：功能零回归

**已完成的具体动作**：

| 项 | 落点 | 说明 |
|----|------|------|
| `openSettings` / `openFeatures` / `openChat` | `AppShell` | 先 `showWindow()` 再切页再发信号——只发信号不开窗会表现为「点了没反应」 |
| 提醒四态（title/body/id/visible） | `AppShell` 的 Q_PROPERTY | 订阅 `CapabilityBus::reminderPosted/Cleared`；`notify()` 抑制规则与 `PetEngine::notify` 逐条一致 |
| `statusJson` | `AppShell` | 只报宿主无关事实，**删除 bubble/skin/petSize 三段** |
| 命令通道 `status` / `open-*` | `AppCore.cpp` | 改为 `if (m_shell) ... else if (m_engine) ...`，用「哪个非空」而非 bool 开关 |
| 提醒完成回调 | `app/main.cpp` | `shell->setReminderCompleteHandler(...)` → `todo->complete(id)` |
| 提醒 UI | `MainWindow.qml` + `ReminderBubble.qml` | `ReminderBubble` 改为**属性注入**（`title`/`body`/`dismissed`/`completed`），不再硬编码 `petEngine` |

**新增的替代覆盖**（对应用户「接受减少，但要有替代覆盖」）：见下一节「步骤 1 的验证证据」。

### 步骤 2：删除宠物文件与资源
- 删 `ui/assets/pet/`、`Main.qml`、`PetView.qml`、`BubbleWindow.qml`、`OnboardingBubble.qml`、`PetMenu.qml`
- 删 `PetModel`、`PetAnimationController`、`features/pet/`
- 删 `PetEngine`
- 删 `--shell` 分流，默认走主窗
- 验证点：编译通过 + 断言全绿

### 步骤 3：断言与文档收敛
- 宠物专属 8 条删除，外壳断言扩到覆盖业务能力
- 文档、HTML、截图全面更新
- 验证点：全部门禁 + 完整自测

## 6. 边界

| 不做 | 理由 |
|------|------|
| 不改流程与门禁 | 用户明确「流程不能变，门禁不能变」 |
| 不删历史台账里的历史记录 | `DIRECTIVES.md` 的 D-06/D-07、`TASKS.md` 的历史任务是当年事实。可以精简冗长叙述，但不能改写发生过的事 |
| 不删 `~/.workbuddy/` 用户数据 | 那是用户实际数据，不是仓库内容 |
| 不确定的一律先问 | 用户明确要求 |

## 7. 风险

| 风险 | 处置 |
|------|------|
| 18 项能力迁移中漏项 | 先做**能力对照表**，迁一项勾一项，最后逐条断言 |
| 提醒气泡（ReminderBubble）依赖宠物窗定位 | 迁到主窗后改为相对主窗定位，需截图验证（D-65 教训：断言全绿≠对） |
| 命令通道 `status` 的 JSON 结构变化 | 测试脚本 `e2e_test.py` 与多个 `verify_*.py` 依赖该结构，必须保持字段兼容 |

## 8. 步骤 1 的验证证据

### 8.1 新增的两条检测通道

| 工具 | 用途 | 为什么不能只靠自测 |
|------|------|--------------------|
| `tools/test/probe_shell_cmd.py` | 对**运行中的 `--shell` 进程**走真实命名管道，17 项断言 | `selftest.ps1` 起的是**宠物进程**，验不到「外壳是不是真的成了宿主」 |
| `tools/test/capture_reminder.py` + `T-288-reminder.png` | 起外壳 → 加待办 → 截图 | 数据全对但界面看不见，只有真图能发现 |

### 8.2 迁移中真实踩到的四个故障（都不是断言能发现的）

| # | 现象 | 根因 | 判据化 |
|---|------|------|--------|
| 1 | 探针全部拿到空响应 | `e2e_test.py` 的 `PIPE_NAME` 还是 `DeskMate-pet3d`，服务端已是 `DeskMate-app`。T-287 改名时只替换了 `SpiritPet→DeskMate` 前缀，后缀 `pet3d` 没跟着改 | 已修正；`verify_persist.py` 同一处一并修 |
| 2 | 截图里只看得见标题和正文，**按钮行不见了** | 横幅写在 `contentArea` 之前，同 z 时后声明者画在上面，被整个盖住 | `reminderLayoutJson()` 报 `notClipped` |
| 3 | 横幅跑到窗口最左，盖住品牌名与导航 | 用 `root.horizontalCenter` 居中——root 是整窗（996 宽），中心落在导航一侧 | 同上报 `clearsNav` |
| 4 | 卡片里凭空多一个菱形尾巴 | `pointingUp: false` 只改朝向不改存在，尾巴是"指着宠物"的语义，主窗没有宠物 | 新增 `showTail` 开关 |

### 8.3 假判据的两次教训（D-65 同类）

- **第一次**：`reminderLayoutJson()` 里三个判据原本写成 `banner.isEmpty() || 条件`。QML 还没建好时 `available=false`，三个判据**全报 true** —— 探针显示「不压导航 ✅ 不重叠 ✅ 未裁切 ✅」，而实际上一个数都没读到。改成 `have && 条件`。
- **第二次**：读几何时用 `contentItem()` 递归找不到任何 `objectName`。退一层仍是 0 个。最终改在 **window 对象**上按 QObject 树找（`QQuickWindow` 不是 `QQuickItem`，但 `findChildren` 只要求 `QObject`）。
- **共同点**：判据必须能失败，否则不构成证据（同 E14 那次「永不满足的等待条件仍然 PASS」）。

### 8.4 负向验证（证明判据真的会红）

| 改动 | 期望 | 实测 |
|------|------|------|
| `x: 0`（横幅移到最左） | `clearsNav=false` | ❌ 横幅不压住导航栏 `banner.x=0 nav.right=188` ✅ 按预期变红 |
| `height: implicitHeight / 2`（模拟裁切） | `notClipped=false` | ❌ 横幅高度完整 `h=49.275` ✅ 按预期变红 |

### 8.5 门禁结果

| 门禁 | 结果 |
|------|------|
| `selftest.ps1`（宠物路径 E1~E28） | **全 PASS**（步骤 1 未改动宠物路径，零回归） |
| `probe_shell_cmd.py`（外壳路径 17 项） | **全 PASS** |
| `check-doc-sync.py` | 通过（修了总纲的数字：Markdown 43→44、QML 4100→5600、Markdown 行数 8600→8900） |
| `check-scripts.py` | 通过（48 脚本可解析、可发现） |
| `check-ui-spec.py` | 通过（20 个 QML） |