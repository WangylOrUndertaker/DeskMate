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

---

## 9. 步骤 2 的验证证据（真正删文件）

### 9.1 删除清单

| 类别 | 文件 | 备注 |
|------|------|------|
| 宠物内核 | `core/PetEngine.h` / `.cpp` | 914 行；18 项业务能力已在步骤 1 迁入 `AppShell` |
| 宠物内核 | `core/EmotionStateMachine.h` / `.cpp` | 情绪叠加态的唯一使用者是 `PetEngine` |
| 宠物功能 | `features/pet/PetModel.{h,cpp}`、`PetAnimationController.{h,cpp}` | 帧动画时钟、拖拽跟手、点击穿透 |
| 宠物素材 | `ui/assets/pet/`（8 张帧图 + `generate_pet_assets.py`） | 素材与生成脚本一起删——留着生成器会让人以为"还能重新生成" |
| 宠物视图 | `ui/qml/`：`Main.qml`、`PetView.qml`、`BubbleWindow.qml`、`OnboardingBubble.qml`、`ProgressBubble.qml`、`PetMenu.qml` | 右菜单改独立窗口的成果随菜单本身消失（`Window` 形态的 `MenuRow` 写法保留在 `FeatureManual.qml` 之外无复用点，一并删） |
| 门禁脚本 | `tools/dev/check-selftest-restore.py` | 自测已不改任何用户设置，没有可"还原"的东西 |

**改名而非删除**：`ui/qml/` 六个封装层控件 `git mv` 去掉 `Pet` 前缀（`PetPrimaryButton→PrimaryButton`、`PetSecondaryButton→SecondaryButton`、`PetIconButton→IconButton`、`PetTextButton→TextButton`、`PetSwitch→ToggleSwitch`、`PetField→FormField`）。它们在主窗四页里是全量复用的通用控件，**"Pet" 前缀只说明出身、不说明用途**——留着会让后来者以为这是一套宠物专用控件而绕开它另写一套。

### 9.2 `app/main.cpp` 2898 → 443 行的构成

| 切除项 | 行数 | 为什么必须一起删 |
|--------|------|------------------|
| 宠物路径整段（`if (!useShell)` 分支 + QML 组件装配） | ~2400 | 宠物窗口、气泡窗、菜单窗、引导窗的创建与摆放 |
| `useShell` 分流本身 | 1 + 14 | 参数消失后分流只有一个出口，留着会让人以为"另一种形态还在" |
| `--snapshot` / `--skip-heavy` | ~30 | 前者截的是宠物窗，后者跳的是 E11 的皮肤/尺寸段——**两者指向的对象都已不存在** |
| `petEngine` / `petModel` 两个 context property | 4 | 见 9.3 |

### 9.3 一个"看起来能用、实际永不生效"的陷阱

`petEngine` / `petModel` 删掉后，QML 里那些 `petEngine ? petEngine.x : fallback` 的写法**不会报错**——它只是对一个永远为 null 的对象求值，永远走 fallback 分支。**这类残留最难查**：没有警告、没有异常，只是某条路径静默失效。

处置：context property 一并删除，并在 `main.cpp` 写明注释。`petSettings` **保留**——`SettingsPanel.qml` 的 178/310/317 行在真实使用它，它服务的是设置页而不是宠物。

### 9.4 真正的缺陷：`AppCore::m_window` 恒为 null

| 项 | 内容 |
|----|------|
| 现象 | 用户重复双击 exe，主窗**不会被唤到前台**，日志里没有任何错 |
| 根因 | `main.cpp` 只调了 `shell->attachWindow(shellWindow)`，没调 `petApp.attachWindow(shellWindow)`。两个函数**同名不同责**：前者设窗口标志（去 Tool / 置顶 / 无边框），管"长什么样"；后者只记下"主窗是谁"，`onActivationRequested` 靠它工作，管"第二次启动唤谁到前台" |
| 为什么既有断言都验不到 | 所有断言都在验"第一次启动之后的状态"，这条链路的触发条件是"**第二次**启动" |
| 修复 | `main.cpp` 两处都调，并在两侧写注释说明职责差异 |
| 为什么宠物路径时代没有这个缺口 | 那时 `main.cpp` 调的就是 `petApp.attachWindow()`——缺口是这次改接线时**新引入**的，不是老 bug |

### 9.5 命令通道的"无差别兜底"（本轮最危险的假阳性）

命令通道末尾原本是：

```cpp
// 其余命令：一律视为"激活"
QJsonObject reply;
reply["ok"] = true;
replyTo(reply, client);
onActivationRequested();
```

后果：`open-menu` / `snapshot` / `set-clickthrough` 三条命令**删掉之后仍然回 `ok=true`**。探针三条全绿，而那三个窗口早就不存在了。

**为什么这类假通过比报错危险**：报错会让人看一眼，假通过不会。脚本会据此认为"被测能力还在"，直到某天有人真的依赖它。

修法：兜底只认 `activate`（`SingleInstanceGuard` 发的正是 `probe.write("activate\n")`），其余如实回 `ok=false` 并把命令名带回。**任何"默认成功"的分支都必须被质疑——默认值应当是失败，成功需要被明确命中。**

---

## 10. 步骤 3 的验证证据（断言与文档收敛）

### 10.1 断言集 28 → 20 的去向

| 消失的断言 | 原判据 | 为什么可以少 |
|------------|--------|--------------|
| E1 宠物窗可见 | 宠物窗口 visible | 被测对象不存在 |
| E2 帧动画在跑 | 帧序号递增 | 帧时钟随 `PetAnimationController` 删除 |
| E3 情绪叠加态 | `EmotionStateMachine` 输出 | 状态机整文件删除 |
| E4 拖拽跟手 | 拖后窗口坐标跟随 | 宠物窗是拖拽主体，主窗是标准窗口 |
| E10 点击穿透 | `WS_EX_TRANSPARENT` | 点击穿透只对无边框宠物窗有意义 |
| E12 皮肤数 = 1 | `kSkins[]` 长度 | 皮肤在 T-279 已收成一条，素材本次删除 |
| E26 宠物窗 85×85 + 气泡几何 | 两窗坐标/间距 | 气泡独立窗与宠物窗一起删除 |
| E28 菜单窗 6 项 | 独立窗 + 项数 + 不遮挡 + 点外关闭 | 菜单随宠物删除 |

**关键点：这不是"太麻烦不测了"，是"被测对象不存在了"。** 同时 `PetEngine` 原本承载的 18 项业务能力**全部有替代覆盖**（见 10.2），所以是等价替换而非净损失。

### 10.2 E1~E20 对原有业务能力的覆盖

| 原能力 | 新断言 |
|--------|--------|
| 主窗显示 / 隐藏、托盘往返 | E1 默认可见、E2 托盘创建、E3 提示=DeskMate、E4 内嵌图标、E5 托盘往返 |
| 四个页面与页面切换 | E6 导航 4 页、E7 默认 chat、E8 切页生效、E9 非法页名被拒 |
| 待办增删改查 | E10 返回 id、E11 进列表、E12 完成、E13 完成后移除、E14 删除移除 |
| 提醒链路 | E15 开关不被抑制、E16 空操作、E17 statusJson、E18 弹出、E19 指向正确 id、E20 完成后收起且已完成 |
| 截图核验 | 由 `capture_shell.py` / `capture_reminder.py` 承担，不进断言编号 |

### 10.3 E9 是本轮唯一一条一上线就红的断言（且是真缺陷）

| 项 | 内容 |
|----|------|
| 现象 | `setCurrentPage("__no_such_page__")` 被接受，`status` 里 `page` 字段显示该值，而内容区**一片空白** |
| 根因 | `AppShell::setCurrentPage` 是**裸赋值**，任何字符串都接受。`MainWindow.qml` 按页名拼 `qrc:/qml/pages/__no_such_page__.qml`，Loader **静默失败** |
| 为什么难发现 | 出错的地方（Loader）和看得出问题的地方（`status`）**不在一处**——数据全对、界面全空 |
| 触发途径 | 不止 `--page` 命令行参数，还有命令通道、以及将来任何新增的调用点 |
| 修复 | 加 `pages().contains(page)` 白名单。**用 `pages()` 而不另写一份字符串清单**——两份清单必然在加页时走散，那时症状是"新页能显示但切不过去"或反之，都很难联想到白名单 |

### 10.4 负向验证（证明"已删"是真的删了）

`probe_shell_cmd.py` 新增 4 条：

| 断言 | 期望 | 实测 |
|------|------|------|
| `open-menu` | 不返回 `ok=true` | ✅ `ok=false error=未知命令` |
| `snapshot` | 不返回 `ok=true` | ✅ 同上 |
| `set-clickthrough` | 不返回 `ok=true` | ✅ 同上 |
| `open-features feishu` | `categoryApplied=false` | ✅ 如实回报"分类参数未生效" |

**通用规则：删掉的东西也需要断言**，否则它在某个 PR 里悄悄回来（"为了兼容旧脚本"）时没有任何信号。

### 10.5 最费时的假 FAIL：断言行缺 PASS 字样

| 项 | 内容 |
|----|------|
| 现象 | 20 条断言全绿、退出码 0，门禁报「E1~E20 未 PASS」 |
| 根因 | 断言行写的是 `✅ E1 主窗默认可见`。`selftest.ps1` 的判据是 `$line -match "E$e\b"` **且** `$joined -match 'PASS'`——`✅` 图标只是给人看的 |
| 危害 | **产品是对的，报告说全错。** 这类失败最耗时，因为排查方向被带偏 |
| 修复 | 输出改为 `"  ✅" << tag << name << "PASS"`，失败侧 `"FAILED"`；并在 `check` lambda 上方写明「编号必须进输出行、行尾必须带 PASS」 |

### 10.6 门禁同步的边界

本轮动了五个门禁相关文件，每一处都是「**同步被测对象已删除**」这一事实：

| 文件 | 改动 | 性质 |
|------|------|------|
| `check-doc-facts.py` | 移除右键菜单一致性整节 | 事实源 `PetMenu.qml` 已删，无事实可查 |
| `selftest.ps1` | 删 `-SkipHeavy` 参数、删 STEP1~5 检查块 | 前者跳的 E11 段已不存在，后者是宠物路径轨迹 |
| `check-selftest-restore.py` | 整脚本 `git rm` | 自测不再改用户设置 |
| `pre-commit` | 标记字符串 `restore=ok console=ok single=ok` → `console=ok single=ok` | 同步标记格式 |
| `TESTING.md` | T1/T2/T3 → M1~M4 | 宠物用例无对象可验 |

**没有一处放宽判据。** 用户原话「流程不能变，门禁不能变」——改了却不说等于自己给自己放水，所以上述五项全部先经 AskUserQuestion 拍板。

### 10.7 门禁结果（步骤 2+3 完整模式）

| 门禁 | 结果 |
|------|------|
| `selftest.ps1`（完整模式，E1~E20） | **20 PASS / 0 FAIL**，退出码 0 |
| 环境检查（无控制台 / 单实例） | 均 PASS（含负向验证：`cmd.exe` 必须被判为会弹控制台） |
| `probe_shell_cmd.py` | **21/21 PASS**（含 4 条负向验证） |
| `check-doc-sync.py` | 10 项全通过（断言编号 E1~E20 在 6 份文档中一致） |
| `check-doc-facts.py` | 5 项全通过 |
| `check-ui-spec.py` | 18 个 QML 通过 R1/R2/R3/R4/R6/R7/R8（当时只扫顶层 14 个；`pages/` 四页是 T-292 才纳入的，见该任务记录） |
| `check-scripts.py` | 退出码 0 |
| `gen-html-docs.py --check` | HTML 文档与数据源一致 |

### 10.8 遗留与后续

| 项 | 状态 |
|----|------|
| 131 条候选需求优先级标注 | **等用户标注**，不在本任务范围 |
| `docs/design/UI-DESIGN-SPEC.md` 里宠物相关章节 | 已随 T-288 清理，剩余内容全部适用主窗 |
| 截图基线 | `T-286-shell*.png` / `T-288-reminder.png` 保留；宠物截图不再有更新意义 |
