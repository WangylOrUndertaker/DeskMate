# AI 协作工作指南（AI Work Guide）

> 本文档供任何 AI 助手接手本项目时阅读。目标：**无需用户逐步指挥，AI 可按本标准独立执行开发任务**。
> 配合 [WORKFLOW.md](WORKFLOW.md)（研发流程）、[ARCHITECTURE.md](ARCHITECTURE.md)（架构）、[DELIVERY.md](../test/DELIVERY.md)（交付标准）、[TESTING.md](../test/TESTING.md)（测试方法）、[DIRECTIVES.md](../DIRECTIVES.md)（用户指令台账）使用。

---

## 〇、接手阅读顺序（必读，按此顺序）

| 顺序 | 文件 | 读什么 |
|------|------|--------|
| 0 | [AI 接手总纲](../handoff/AI-接手总纲.md) | **先读这一篇**：项目是什么、当前状态、必读清单、最容易踩的坑、用户边界、接手后第一件事做什么。它是给"下一个接手的 AI"的入口，本表其余各篇是它的展开 |
| 1 | [DIRECTIVES.md](../DIRECTIVES.md) | 用户下过的全部指令和偏好——理解"为什么是现在这个样子" |
| 2 | [ROADMAP.md](ROADMAP.md) | 产品定位声明与优先级总览——理解"我们要去哪" |
| 3 | [TASKS.md](TASKS.md) | 任务表——找到状态为"排期"或"开发中"的条目，那就是你的工作 |
| 4 | [ARCHITECTURE.md](ARCHITECTURE.md) | 分层规则与集成层接口——决定代码放哪一层 |
| 5 | [WORKFLOW.md](WORKFLOW.md) | 七阶段研发流程与分支策略——决定怎么推进 |
| 5b | [PROCESS-CHECKLIST.md](PROCESS-CHECKLIST.md) | 责任矩阵与每阶段文档产出表——每阶段末对照自检 |
| 6 | [DELIVERY.md](../test/DELIVERY.md) | 当前交付状态——哪些 ✅、哪些 🤖 待沙箱外执行 |
| 7 | [TESTING.md](../test/TESTING.md) | 怎么验证（selftest 断言 / E2E 脚本 / 命令通道协议） |
| 7b | [待您处理.md](../todo/待您处理.md) | 当前有哪些事必须用户出面（同步 GitHub / 沙箱外测试 / 拍板）——交付后要更新它 |
| 8 | 本文余下部分 | 铁律、工作量标准、操作手册 |

读完后应能回答：项目是什么、现在做到哪、下一步做什么、怎么验证、代码放哪一层、按什么流程交付。

---

## 一、项目铁律（不可违反）

1. **交付前必须自验**。任何功能改动，交付前必须跑通对应的自动化自检或截图验证。禁止"代码写完就说完成"。
2. **需求与交付分离，各一个事实源**。需求（要做什么、优先级）只记录在 `TASKS.md`；交付状态（做完了没有、怎么证明）只记录在 `docs/test/DELIVERY.md`，且必须通过任务 ID 引用 TASKS.md。同一需求不得在两处各写一份描述。
3. **内核零 WorkBuddy 依赖**。`core/` 目录不得出现 `#include "features/workbuddy/..."`。任务数据一律经 `CapabilityBus`。
4. **QML 零业务逻辑**。QML 只做布局和属性绑定；状态判断、数据转换、持久化全部在 C++。
5. **不吞错误**。文件读写失败、解析失败要有日志或降级处理，不得静默失败。
6. **保护用户数据**。数据库只读打开（URI 模式）；设置写入用 QSaveFile 原子写；注册表只写 HKCU。
7. **推送 GitHub 只按用户指令执行（D-38）**。**默认不推送**：任务收尾时本地 `git commit` 完成即算交付终点，不要自行上传远端。只有用户明确说"推一下 / 提交到 GitHub / 同步远端"时才执行 `tools/dev/sync-github.ps1`。原因：全量同步一次要 4~5 分钟，而一轮任务常有多次修订，"提交→改→再提交"反复推送会把时间全花在上传上。本机 git 协议被网络策略阻断，推送必须用 Git Data API（`github_sync.py`），见"七、GitHub 同步"。
8. **指令必须登记**。用户每下达新指令，执行前先登记到 `docs/DIRECTIVES.md`，执行后更新落地状态。禁止口头接受指令不留痕。
9. **Plan 先行，独立评估，再执行**。用户指令可能考虑不全面。任何非平凡任务（新功能/重构/改名/架构调整）必须：① 先写 Plan（步骤、影响面、验证方式）；② 以独立视角评估 Plan 的合理性（完整性、遗漏风险、副作用），把评估结论写进 DIRECTIVES.md 对应条目；③ 再执行。禁止拿到指令直接动手。
10. **改动必须完整**。一个改名/重构必须覆盖所有涉及面：代码标识、配置、文档、用户机器上的持久化状态（注册表/配置文件）、历史遗留值。以"不区分大小写 grep 清零"作为完整性证据，不以肉眼检查为准。
11. **测试自动化，零人工测试**。用户只负责体验和提建议，不承担测试劳动。所有验证场景必须想方设法自动化（自检模式、快照、E2E 脚本、Win32 API 断言）。"人工确认"不是可接受的交付状态——确实无法在开发沙箱内自动化的项（如外部进程输入注入被安全策略拦截）必须在 DELIVERY.md 中以 🤖 标注**脚本已就绪 + 被拦截的具体原因 + 用户一键执行命令**，不得回退为"待人工确认"。
12. **析构顺序即正确性**。QObject 子对象按**创建顺序**销毁（`deleteChildren` 正序遍历），不是逆序。任何持有其他子对象裸指针的对象，都必须在 `PetApplication::~PetApplication()`（派生类析构体，子对象尚未销毁时）显式解除引用。扩展必须实现 `IFeature::shutdown()`。验证标准：`--selftest` / `--snapshot` 退出码必须为 0，非 0 即为缺陷。
13. **对用户只汇报三件事**。用户只对需求负责，不对过程负责。汇报只包含：响应了哪条需求、交付结果（做成什么 + 验证结论 + 产物位置）、无法解决的疑问。过程、调试细节、改动清单留在 docs 与 git 记录中，不向用户展开。（铁律 15 补充：交付后另附"验收步骤"，见下。）
14. **流程文档自动产出，不等用户开口**。每个开发阶段必须同步产出对应文档（需求单、评审记录、架构变更、测试断言、交付条目），文档是流程的副产物而非用户的请求。用户"一般不看文档"不等于"不需要文档"——文档的受众是接手的 AI。每个阶段结束前对照 [PROCESS-CHECKLIST.md](PROCESS-CHECKLIST.md) 第三章自检，缺一不得进入下一阶段。
15. **认领即告知，交付附验收**。AI 认领任何新任务（含缺陷）时，须先用一行告知用户：认领了哪个任务、标题、验收标准是什么——用户不应在事后才知道 AI 在做什么。交付汇报在"需求 / 交付结果 / 疑问"三段之外，**必须附"验收步骤"段**：用户按步骤操作即可亲眼确认结果（例如"拖动宠物，应紧跟鼠标"），不以自动化证据替代用户体验。
16. **需要用户做的事，集中写在 `docs/todo/待您处理.md`**。凡是 AI 做不了、必须用户出面的事（同步 GitHub、沙箱外跑测试、提供凭证、拍板决策），一律登记到该文件，按"需要操作 / 需要拍板"分组，每项附一键可复制的命令或明确的决策问题，不写技术细节。汇报时只需告诉用户文件位置，不在对话里展开。用户处理完即删除对应条目；技术性待办仍只在 TASKS.md，不得混入该文件。
17. **关联场景必须同步修改**。任何新增/删除/改名都不是孤立改动，必须同步所有"引用它"的地方。最小关联清单（按改动类型对照）：**新增目录** → README 目录树、本文第八章目录归属表、README 文档地图；**新增/修改 selftest 断言** → TESTING.md 断言表、WORKFLOW/PROCESS-CHECKLIST 门禁中的断言编号、README 当前状态、`selftest.ps1` 范围；**新增文档** → README 文档地图、PROCESS-CHECKLIST 第四章文档地图、本文阅读顺序（若需 AI 必读）；**新增脚本** → WORKFLOW 第四章脚本表；**新增命令通道协议** → TESTING.md 协议节、本文第 4 步自验表。提交前执行 `python tools/dev/check-doc-sync.py` 自动校验，不得以"我记得改过了"为准。
18. **规则必须带执行点，否则不算落地**。本项目出现过"规则写进文档、但实际没照做"（D-15）：文档是靠记忆去读的，长任务或上下文压缩后，"去对照清单"这一步最先被跳过。因此：① 任何能自动判定的规则，必须做成脚本并接入**提交门禁**（`tools/dev/hooks/pre-commit`），让它物理上无法被跳过，而不是写进清单等人执行；② 不能自动化的规则（汇报格式、Plan 先行等判断类）要如实归入"靠自觉"一类，新增此类规则时必须说明为何无法自动化；③ **今后每新增一条铁律，必须同时给出它的执行点**（接入哪个脚本/门禁，或注明"靠自觉 + 原因"），没有执行点的铁律不予登记。执行点对照表见下表。

**铁律执行点对照表**（每条规则靠什么保证——"靠自觉"的是已知弱点，不是控制）：

| 铁律 | 执行点 | 类型 |
|---|---|---|
| 1 交付前自验 / 12 析构顺序 | `--selftest` 退出码 0（selftest.ps1 断言） | 自动 |
| 2 需求与交付单一事实源 | check-doc-sync [5] 校验已交付任务的来源可追溯 | 半自动 |
| 3 内核零依赖 / 六层单向依赖 | `check-deps.py` → 提交门禁 [1] | 自动 |
| 4 QML 零业务逻辑 | — | 靠自觉（代码评审） |
| 5 不吞错误 / 6 保护用户数据 | — | 靠自觉（代码评审） |
| 7 推送只按用户指令（D-38） | **无自动执行点**——默认不推送；`sync-github.ps1` 仅在用户明说时才跑，且它**同步前强制跑门禁**（D-20 之前它是绕过门禁的暗道） | 靠用户指令 |
| 8 指令必须登记 | check-doc-sync [5]：已评审/开发中/已交付任务的来源列必须能追溯到真实存在的 D-xx 或 REQ-xxx（写「AI 建议」的除外） | 自动 |
| 9 Plan 先行 / 10 改动完整 | — | 靠自觉 |
| 11 测试自动化 | `--selftest` 覆盖 + DELIVERY 中 🤖 标注规范 | 半自动 |
| 13 三段式汇报 / 15 认领即告知 | — | 靠自觉 |
| 14 文档自动产出 / 17 关联改动同步 | `check-doc-sync.py` → 提交门禁 [2] | 自动 |
| D-27 文档事实一致（散文数字不脱节） | `check-doc-facts.py` → `check-doc-sync.py` [6] → 提交门禁 | 自动 |
| 16 用户待办集中 | — | 靠自觉（check-doc-sync 保证文件本身存在） |
| 18 规则必须带执行点 | `check-doc-sync.py` [4] + selftest.ps1 自动启用 hooksPath + **sync-github.ps1 同步前门禁** | 自动 |
| D-16 HTML 文档实时维护 | `gen-html-docs.py --check` → 提交门禁 [4] + selftest.ps1 | 自动 |

> **D-20 教训（必须记住）**：本项目日常不走 `git commit`，而用 Git Data API 直传远端。`pre-commit` 只对 `git commit` 生效——**所以在给 `sync-github.ps1` 补上"同步前门禁"之前，所有"提交门禁"对真实提交路径从未生效过**。任何新增的"靠门禁保证"的规则，都要确认它同时接入两条路径：`git commit` 钩子 **和** GitHub 同步脚本。

---

## 二、接手项目的标准流程

### 第 1 步：环境确认（5 分钟）

按顺序检查，缺一不可：

- [ ] Qt 5.15.2 msvc2019_64（本机在 `F:\Qt\5.15.2\msvc2019_64`）
- [ ] MSVC 2019 工具集（本机 `D:\product\VC\Tools\MSVC\14.29.30133`）
- [ ] Windows SDK（本机 `D:\Windows Kits\10`，含 10.0.22621.0）
- [ ] CMake ≥ 3.21

**本机构建速查**（PowerShell，无需 vcvars）：

```powershell
$msvc = "D:\product\VC\Tools\MSVC\14.29.30133"; $sdk = "D:\Windows Kits\10"; $sdkVer = "10.0.22621.0"
$env:INCLUDE = "$msvc\include;$sdk\Include\$sdkVer\ucrt;$sdk\Include\$sdkVer\um;$sdk\Include\$sdkVer\shared;$sdk\Include\$sdkVer\winrt"
$env:LIB = "$msvc\lib\x64;$sdk\Lib\$sdkVer\ucrt\x64;$sdk\Lib\$sdkVer\um\x64"
$env:Path = "$msvc\bin\Hostx64\x64;$sdk\bin\$sdkVer\x64;$env:Path"   # 必须含 rc.exe 目录，否则 CMake 配置阶段链接 manifest 失败
cmake --build "F:\桌面宠物\build-ninja" --target SpiritPet
```

已知坑：
- **改过 QML 文件后**，必须先删除 `build-ninja/qrc_qml.cpp` 再构建，否则资源不更新
- 本机沙箱禁止 cmd.exe / reg.exe，vcvars64.bat 不可用，用上面的显式环境变量方案
- MSBuild 生成 sln 前须移除 http_proxy/HTTP_PROXY 等代理环境变量（否则 MSB6001）
- **提交门禁**：`git config core.hooksPath tools/dev/hooks` 启用（不在版本库里，clone/重装后需重新启用；跑一次 `selftest.ps1` 会自动修复）。提交被拒绝时按提示补齐，**不得用 `--no-verify` 绕过**

### 第 2 步：读任务表，明确任务边界

打开 `TASKS.md`：
- 认领状态为"排期"的最低优先级（P 数字最小）条目，用 `tools/dev/branch.ps1 -New` 创建分支
- 新需求先登记到 TASKS.md（状态"提出"）并写需求单，不要直接开发
- 任务完成后：TASKS 状态改为"已交付"，DELIVERY.md 中对应条目更新为 ✅

### 第 3 步：编码

编码规范：
- C++17；Qt 信号槽用函数指针语法（`connect(obj, &Class::signal, ...)`）
- 类成员命名 `m_xxx`；常量 `kXxx`；每个类头文件顶部写一句职责注释
- 对 QML 暴露的接口用 `Q_PROPERTY`（带 NOTIFY）+ `Q_INVOKABLE`
- **禁止**在 QML 组件内声明与 context property 同名的 `property var`（会遮蔽注入导致 null，本项目踩过坑）

### 第 4 步：自验（硬性要求）

按改动类型执行对应验证：

| 改动类型 | 必须执行的验证 |
|----------|----------------|
| QML 视觉改动 | 删 qrc_qml.cpp → 构建 → `--snapshot` 截图 → 用图像工具核对。**逐帧动画（T-215 后的方案，唯一在用的动画方案）有四条**：① Qt 5.15 的 `Image` **没有 `sourceRect`**（Qt6 才有），切帧只能「clip 视口 + 整张 sheet 平移」（`Image.width = 视口宽 × 帧数`、`x = -帧序号 × 视口宽`）；② 素材尺寸必须等于「帧数 × 单帧宽(512)」，帧数/帧时长要与 `PetView.qml` 的 `stateDefs` 和 `generate_pet_assets.py` 的 `STATES` 三处对齐，改一处就要同步另两处；③ 静态截图证明不了动画在动，必须**连拍多帧比对像素差异**（且只裁宠物区，否则右键菜单会污染整窗）；④ **涉及"能不能操作"的改动（拖动/点击/缩放）必须构造真实操作路径**——只验"结构符合预期"会漏掉静默失败（T-218→T-222 的 `startSystemMove` 就因此漏了两轮） |
| 交互/设置逻辑 | 构建 → `--selftest` → 核对 STEP1~5 日志 + **E1~E21 全 PASS + 退出码 0**。**新增/删除设置项时必须 grep 确认有读取方**：只有 setter 没有 getter 调用的开关是死开关（T-911 教训） |
| 用户可感知的行为（动画/反馈/交互） | 自动化只能证明"状态变了"，证明不了"用户看得见"。交付汇报的验收步骤里必须写明"用户应在几秒内看到什么"，并把该项如实标为待用户确认 |
| 窗口样式/系统能力 | 在 `--selftest` 的 E 断言区新增进程内 Win32 断言（GetWindowLongPtrW 读自己的窗口样式） |
| 任务数据链路 | `mock-progress` 写入 → `--snapshot` → 核对气泡 |
| 开机自启/注册表 | 开启后用 PowerShell 查注册表实际值，再关闭验证删除 |
| 输入注入/全屏/性能 | `tools/test/e2e_test.py`（需沙箱外普通 PowerShell 执行）→ 看 `e2e-report.json` |
| 新功能无自检覆盖 | 先补 `--selftest` 步骤/断言或 `--snapshot` 场景，再交付。**禁止把验证留给用户** |

**自验的退出码红线**：`--selftest` 和 `--snapshot` 的进程退出码必须为 0。非 0 一律视为缺陷，用 docs/test/TESTING.md 2b 节的 cdb 方法定位后再交付。

### 第 5 步：更新交付清单 + 关联文档 + 提交

- 更新 `docs/test/DELIVERY.md` 对应条目状态（✅ 通过 / 🤖 脚本就绪待沙箱外执行 / ❌ 未完成）和验证方法；更新 `TASKS.md` 任务状态为"已交付"
- **关联文档同步**（铁律 17）：对照铁律 17 的最小关联清单逐项核对，然后执行 `python tools/dev/check-doc-sync.py` 自动校验
- 有需要用户出面的事 → 登记到 `docs/todo/待您处理.md`（铁律 16）
- 提交信息格式：`<类型>(T-###): <描述>`，类型用 feat/fix/docs/refactor/test/chore
- 本地 `git commit` 完成即交付终点。**不要自己推远端**（铁律 7 / D-38）：用户说"推 GitHub"时再跑 `tools/dev/sync-github.ps1`（本机 git push 不可用，见"七"）
- 推送前确认 `.gitignore` 生效（build 目录、exe、pdb 不得入库）

---

## 三、工作量评估标准

接到任务时按下表评估并向用户报告（单位：AI 执行轮次，1 轮 ≈ 一次完整的读-改-验循环）：

| 任务规模 | 判定特征 | 预估轮次 | 示例 |
|----------|----------|----------|------|
| XS | 单文件 <30 行改动，无新依赖 | 1~2 | 改文案、调颜色、调尺寸常量 |
| S | 单模块改动，有现成自检验证 | 2~4 | 加一个设置开关、加一个菜单项 |
| M | 跨 2~3 个模块，需新增验证手段 | 4~8 | 新增一种动画、接入新任务源 |
| L | 新模块/新架构组件，需设计+实现+验证 | 8~15 | 守护进程、托盘菜单系统 |
| XL | 涉及外部系统联调或多模块重构 | 15+ | WorkBuddy 主程序实时 IPC、安装包制作 |

**报告格式**（每次接任务时先输出再动手）：

```
任务理解：<一句话>
规模评估：M（约 5 轮）
拆解：1) xxx  2) xxx  3) xxx
验证方式：<自检/截图/人工>
风险：<如有>
```

超过 L 的任务必须先拆解成多个 ≤M 的子任务，逐个交付。

---

## 四、常见任务操作手册

### 加一个新的右键菜单项

1. `ui/qml/PetMenu.qml` 加 `MenuItem`，`onTriggered` 调 `petEngine` 的方法
2. `core/PetEngine.h` 声明 `Q_INVOKABLE void xxx();`，`.cpp` 实现
3. 涉及持久化的状态走 `SettingsStore`（加 Q_PROPERTY + Q_INVOKABLE setter）
4. 自验：`--selftest` 加一步或人工确认 → 更新 docs/test/DELIVERY.md

### 加一种动画

> 当前是**逐帧图片**方案（T-215）。代码里已没有 Qt Quick 3D，`NumberAnimation` 那套是 3D 时期的做法，不要再照着加。

1. 素材：`ui/assets/pet/<skin>/<state>.png`，横向 sheet，单帧 512×512，总宽 = 帧数 × 512
2. 生成脚本 `ui/assets/pet/tools/generate_pet_assets.py` 的 `STATES` 加该状态的帧数/帧时长
3. `ui/qml/PetView.qml` 的 `stateDefs` 加同名条目（**帧数、帧时长必须与第 2 步一致**）
4. `features/pet/PetAnimationController.cpp` 在情绪→动画名映射中注册（若由情绪驱动）
5. `ui/qml/qml.qrc` 登记新素材（alias `pet/<skin>/<state>.png`）
6. 自验：`--snapshot` **连拍多帧**比对像素差异——单张静态截图证明不了动画在动

### 接入新的任务数据源（新扩展）

1. `features/<新模块名>/` 下新建，实现 `interfaces/IFeature.h`（manifest/initialize/setEnabled/shutdown）
2. 在 `setEnabled(true)` 时向 `CapabilityBus::registerTaskSource()` 注册 provider
3. **必须实现 `shutdown()`**：在其中调用 `setEnabled(false)` 并把 `m_bus` 等内核指针置空。原因：CapabilityBus 比 ExtensionManager 先创建即先销毁，若不在 bus 销毁前解除引用，扩展析构时会访问悬空总线导致退出崩溃（铁律 12）
4. `core/PetApplication.cpp` 的 `setupExtensions()` 注册一行
5. 内核和 QML 零改动——任务自动流经总线到气泡
6. 自验：造该数据源的一条数据 → 确认气泡显示；`--selftest` 退出码为 0

### 换肤 / 改配色

1. 皮肤标识与元数据在 `features/pet/PetModel.cpp` 的 `kSkins[]`（`id`/显示名）
2. **颜色已烘焙进素材**：改毛色/围巾色要重出该皮肤的 8 张 sheet，不是改代码色值。运行时 QML 不再调色（`MultiEffect`/`ColorOverlay` 已移除）
3. 新增一整套皮肤：`ui/assets/pet/<新皮肤>/` 放 8 张 sheet → `PetModel.cpp` 的 `kSkins[]` 加一行 → `qml.qrc` 登记 → `SettingsPanel.qml` 加色块（含 `objectName`，E11 靠它点击）
4. 自验：`--snapshot` 三档尺寸各截一张，确认不裁切；`--selftest` E11 覆盖皮肤切换持久化

### 全量改名（标识符 / 产品名 / 可执行文件名）

1. **先盘点变体**：`grep -ri -n <旧名> --include="*.h" --include="*.cpp" --include="*.qml" --include="*.txt" --include="*.md"`，按大小写/上下文分组（命名空间、exe、注册表值、管道名、日志标签、QML 模块名）
2. **区分运行时语义点**（不能只做文本替换）：注册表值名→需遗留值迁移；IPC 管道名→改名期间新旧实例互不可见；配置文件路径→需迁移或保留
3. **批量替换**代码与配置（`sed`），文档单独处理：**当前事实必改，历史指令原文不改**（`docs/DIRECTIVES.md` 中的引用是台账记录）
4. **整删 build 目录重建**（目标名变了，旧产物会干扰）
5. **清零验证**：不区分大小写 grep 代码层必须为 0；文档层只允许历史引用
6. **回归**：Release + Debug 双配置 `--selftest` / `--snapshot`，退出码必须均为 0
7. 更新 docs/test/DELIVERY.md 变更记录 + DIRECTIVES.md 登记

---

## 五、交付沟通标准

每次任务完成的汇报必须包含（缺一不可）：

1. **改了什么**：文件列表 + 一句话说明
2. **怎么验的**：执行了哪些自检/截图，结果是什么（贴关键日志）
3. **交付清单状态**：DELIVERY.md 哪些条目发生了状态变化
4. **遗留与风险**：没覆盖到的、需要人工确认的、已知限制

禁止的汇报方式：
- ❌ "功能已完成"（没有验证证据）
- ❌ "应该可以"（不确定就去做验证）
- ❌ 只列改动不提验证结果

---

## 七、GitHub 同步（**仅按用户指令执行**，见铁律 7 / D-38）

> **默认不推送。** 一轮任务里往往要改几遍，每改一遍全量上传 4~5 分钟，时间全耗在上传上。
> 想推的时候说一句"推 GitHub"即可。没说就不用推——本地 `git commit` 已经留痕。

本机网络策略阻断 git 协议（github.com:443 不通），仅 `api.github.com` 经代理可达。因此**不走 git push，用 Git Data API 同步**：

```powershell
# 推荐：一键同步（自动读仓库外的令牌，且同步前强制跑门禁）
.\tools\dev\sync-github.ps1 -Message "feat(T-210): 自定义接口改为手动开启"
```

脚本做的事：**先跑门禁**（check-deps + check-doc-sync + HTML 一致性，任一失败即中止）→ 收集工作区文件（遵守 .gitignore 排除规则）→ 为每个文件创建 blob → 创建 tree → 创建 commit（父提交为当前 main）→ 更新 main 引用。

底层调用（需要自己管 token 时）：`GH_TOKEN="<token>" python tools/dev/github_sync.py .`

注意事项：
- token 权限需要 `repo` scope；不要把 token 写进任何入库文件
- 该脚本为全量同步（每次上传所有文件），项目变大后可改造为增量
- 同步完成后用 API 核对文件数，或让用户在网页端确认
- **`-SkipGate` 只用于自举场景**（例如门禁脚本本身刚修好、检查还没法通过）。常规交付一律不带该参数——D-20 的流程违规正是因为同步路径绕过了门禁

**提交信息格式**（阶段 7 要求，与 WORKFLOW 一致）：`<类型>(T-###): <描述>`，类型用 feat / fix / docs / refactor / test / chore。

> PowerShell 传参坑：提交说明含英文双引号 `"` 时，PS 5.1 传给原生程序会丢失引号内容导致 argparse 报错。**用中文引号「」代替，且写成单行**（多行也会出问题）。

## 八、目录分层与归属判断

新增文件时按此判断放哪一层（完整的分层规则与依赖方向见 [ARCHITECTURE.md](ARCHITECTURE.md)）：

| 目录 | 放什么 | 判断标准 |
|------|--------|----------|
| `app/` | 程序入口 | 只有 main.cpp。注入、信号响应、自检模式都在这，不放业务 |
| `core/` | 内核 | 与具体平台/业务无关的生命周期逻辑。**不得** include platform/、integration/、features/ |
| `platform/` | 平台层 | Windows API 相关（置顶/穿透/注册表/全屏检测/单实例）。可被 core/ 调用，不得反向依赖 |
| `interfaces/` | 契约 | 扩展与内核之间的纯虚接口。不依赖任何实现 |
| `integration/` | 集成层 | 外部系统接入：飞书、WorkBuddy、HTTP、凭据、调度。只实现 interfaces 或 integration 内的抽象类；**不得**依赖 features/ |
| `features/` | 功能模块 | 一个子目录一个功能。可依赖 core/interfaces/platform/integration，内核不得反向依赖 |
| `ui/qml/` | 视图 | QML 文件。只读 context property，不含逻辑 |
| `ui/assets/` | 资产 | 设计令牌等 |
| `tools/dev/` | 开发脚本 | 构建、分支、同步、新建任务。不参与主程序编译 |
| `tools/test/` | 测试脚本 | E2E 黑盒测试、模拟数据工具 |
| `docs/dev/` | 开发文档 | 路线图、任务表、需求池、架构、流程、AI 指南 |
| `docs/test/` | 测试文档 | 交付清单、测试指南、测试报告 |
| `docs/DIRECTIVES.md` | 指令台账 | 用户指令与落地记录 |
| `docs/todo/` | 待用户处理 | 只有用户能做的事（同步 GitHub / 沙箱外测试 / 提供凭证 / 拍板）；非技术待办，不与 TASKS.md 混用 |

**扩展目录膨胀的处置**：当某个 `features/<模块>/` 超过约 10 个文件时，在其内部按"数据源/逻辑/模型"再分子目录，而不是把文件堆到 features/ 根下。
