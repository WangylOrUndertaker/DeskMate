# 用户指令台账（Directives Log）

> **本文件记录用户下达到本项目的全部指令及其落地情况**，确保零遗漏、可追溯。
> 任何 AI 接手时必读：了解"为什么是现在这个样子"。
> **维护规则**：用户每下达新指令，执行前先登记到本表；执行后更新落地状态。

---

## 指令记录（按时间顺序）

### D-01 项目启动与架构要求（2026-12-09 上午）

| 项 | 内容 |
|----|------|
| 原始指令 | 开发 3D 桌面宠物「灵宠」：Windows 桌面悬浮、始终置顶、可拖动互动，展示 WorkBuddy 任务进度。**架构必须解耦**：WorkBuddy 联动与独立功能分模块，通过接口/能力总线通信，扩展"注册即接入"，删除 WorkBuddy 扩展后其余功能照常运行。技术栈 Qt 5.15.2 msvc2019_64 + QML（仅视图层，业务逻辑全在 C++ 便于断点调试）。代码放 `F:\桌面宠物\`，支持 VS2019 和 Qt Creator。执行流程：先输出 P0 测试指南放桌面 → 分两批交付 P0 → 遗留事项记录成文档放桌面 |
| 落地 | ✅ 架构按需求单 11 章实现（core/ 内核 + features/ 扩展 + CapabilityBus）；双通道构建可用；测试指南与待跟进文档已交付 |
| 关联 | docs/REQUIREMENTS.md 第 11 章 |

### D-02 形象返工（2026-12-09 中午）

| 项 | 内容 |
|----|------|
| 原始指令 | （附截图）"形象丑爆了，要像QQ宠物那样，我都看不出你绘制的是什么玩意"。后补充："可以不一定和qq宠物完全一样，你可以有自己的空间，不如做一个猫，或者狗，然后再修正UI上的问题" |
| 落地 | ✅ 初版程序化形象废弃，重做为程序化橘猫（尖耳/红围巾/奶白肚皮/尾巴），光照过曝问题修复（单灯 brightness 0.9） |
| 关联 | DELIVERY.md A1/A2 |

### D-03 交付前必须自验（2026-12-09 下午，**最高优先级批评**）

| 项 | 内容 |
|----|------|
| 原始指令 | "这些功能我怎么验收啊，我咋感觉你这些功能都没有做啊，你自己验收过吗？你交付给我之前，你自己需要验证啊。而且这些退出啊，打开设置啊，这些功能都是无效的，你至少要保证基本功能可用啊" |
| 落地 | ✅ 修复退出/设置全链路（信号无响应者、setter 未暴露 QML、context property 被同名属性遮蔽三个根因）；建立 `--selftest` 自动化自检；交付前逐项自验并出《灵宠-自验报告.md》 |
| 影响 | **确立"交付前必须自验"为项目铁律**，已写入 AI_WORK_GUIDE.md |

### D-04 五项新增任务（2026-12-09 14:00）

| 项 | 内容 |
|----|------|
| 原始指令 | ① 宠物缩小到 2/3；② 输出交付清单（含完成/未完成/交付标准）存开发目录，后期只维护这一份；③ 核对交付标准，不达标就修正；另输出测试建议；④ 代码上传 GitHub（WangylOrUndertaker/Spirit-Pet），完善说明和仓库描述，内容详尽；⑤ 写工作量标准/README 放仓库，让其他 AI 能按标准执行 |
| 落地 | ✅ 尺寸 190/240/300→130/160/200；✅ DELIVERY.md（含 S1~S5 总则+A~H 功能表）；✅ 核对发现开机自启（未写注册表）和任务完成通知（未实现）两项不达标，已修复并验证；✅ TESTING.md；✅ GitHub 上传 58 文件+描述+topics；✅ AI_WORK_GUIDE.md（铁律/流程/工作量标准/操作手册） |
| 关联 | DELIVERY.md、TESTING.md、AI_WORK_GUIDE.md |

### D-05 四项新增任务（2026-12-09 14:17，本轮）

| 项 | 内容 |
|----|------|
| 原始指令 | ① 需求单也放开发目录；② 仓库代码结构重新排布，考虑后期功能扩展、目录组织，避免文件夹膨胀，架构清晰；③ 执行完任务后都需要更新到 GitHub；④ 所有指令都要落地到文档，避免遗漏，后期其他 AI 需要知道这套思路（先读哪些文件、怎么开发、测试、需求维护等） |
| 落地 | ✅ 需求单 → docs/REQUIREMENTS.md；✅ 目录重构为 app/core/platform/interfaces/features/ui/docs/tools 八层（删除弃用 PetWindow），回归验证通过（selftest 全过+snapshot 正常）；✅ 确立"任务完成必同步 GitHub"规则（见 AI_WORK_GUIDE.md 铁律 7）；✅ 本台账 + AI_WORK_GUIDE.md 阅读顺序章节 |
| 关联 | AI_WORK_GUIDE.md、README.md |

### D-06 工作方式升级：Plan 先行 + 改动完整性 + 测试自动化（2026-12-09 14:28）

| 项 | 内容 |
|----|------|
| 原始指令 | ① 用户指令可能考虑不全面，执行任务时需要先做 plan，再独立评估 plan 的合理性，最后执行；② 执行的修改需要完整——例如"将 lingchong 改为仓库同名"，必须把所有涉及的地方全部修改好；③ 用户说的每句话都需要落地到文件中，形成后期指导；④ 交付前一定需要验证（此前已提过，不重复添加）；⑤ 用户目的是**开发和测试都脱离人工**——所有需要人工测试的场景都要考虑如何自动化测试。最终交付给用户体验，用户只负责体验、给建议，不负责测试 |
| 落地 | ✅ 铁律 9/10/11 写入 AI_WORK_GUIDE.md（Plan 先行、改动完整、测试自动化；随 D-07 执行时补齐落地）；✅ 第②条触发全量改名 lingchong→Spirit-Pet（D-07 已完成）；✅ 第④条与铁律 1 重复，不新增条目，仅在此标注引用；✅ 第⑤条触发 E2E 自动化测试建设（D-08 已落地，外部脚本待沙箱外执行） |
| 影响 | **"人工确认"不再是可接受的交付状态**——一切验证必须自动化；用户角色从"测试员"变为"体验官" |
| 关联 | AI_WORK_GUIDE.md 铁律 9~11、tools/e2e_test.py |

### D-07 全量改名：lingchong → Spirit-Pet（2026-12-09 15:10，由 D-06② 触发）

| 项 | 内容 |
|----|------|
| 原始指令 | "执行的修改，需要完整，比如我现在让你将 lingchong 改为仓库同名，你需要将所有涉及的地方全部修改好" |
| Plan | P1 盘点变体（命名空间 / exe 名 / 注册表值 / 管道名 / 日志标签 / QML 模块名）→ P2 定映射 → P3 批量替换 → P4 运行时语义点单独处理（注册表遗留值迁移）→ P5 不区分大小写 grep 清零 + 重建回归 |
| 独立评估 | ① 完整性靠 `grep -ri` 清零验证而非肉眼；② 注册表值名变更涉及用户机器状态，需遗留值清理+迁移而非仅改名；③ 文档中"历史指令原文"不可改（本台账 D-06 引用）；④ 旧 build 目录含旧目标名产物，需整删重建；⑤ `.gitignore` 中 `qmldir` 规则误排除了源文件 `ui/qml/qmldir`，顺带修正 |
| 落地 | ✅ 映射：`LingChong`→`SpiritPet`（命名空间）、`lingchong`→`SpiritPet`（exe/目标/应用名/日志）、`lingchong-pet3d`→`SpiritPet-pet3d`（管道）、`lingchong_snapshot`→`SpiritPet_snapshot`（数据库连接）、`LingChongSpiritPet`→`SpiritPet`（注册表）；✅ 35 个 C++ 文件 + CMakeLists + qmldir + 4 份文档，代码层残留 0；✅ `AutoStart` 新增遗留值数组、`removeLegacyValues()`、`isEnabledOrLegacy()`，启动时自动迁移；✅ Release/Debug 双配置 selftest/snapshot 均 exit=0 |
| 附带发现 | 回归时发现**改名前即存在**的退出崩溃（Release `0xC0000374`、Debug `0xC0000005`）：QObject `deleteChildren` 按创建顺序销毁，CapabilityBus 先于 ExtensionManager 销毁，扩展析构中 `unregisterTaskSource` 访问悬空总线。用改名前代码（git HEAD）同配置对照实验确认为既有 bug。修复：新增 `IFeature::shutdown()` + `ExtensionManager::shutdownAll()`，由 `PetApplication::~PetApplication()` 在子对象销毁前调用；托盘图标在 `aboutToQuit` 时 `NIM_DELETE`。DELIVERY.md 已知限制 #1 关闭 |
| 关联 | DELIVERY.md 变更记录、TESTING.md 2b 节、AI_WORK_GUIDE.md 铁律 10 |

### D-08 测试全面自动化：E2E 黑盒驱动（2026-12-09 16:40，由 D-06⑤ 触发）

| 项 | 内容 |
|----|------|
| 原始指令 | "我的目的是，开发，测试，都脱离人工，所有我需要人工测试的场景，你需要考虑如何自动化测试。最终交付是给我的，我只是负责体验，给建议，不负责给你测试" |
| Plan | P1 把 SingleInstanceGuard 的"任何数据=激活"升级为行命令协议（超集兼容：activate/status/set-clickthrough/snapshot/quit），PetEngine 新增 statusJson()/snapshotTo()；P2 tools/e2e_test.py 纯 ctypes 黑盒驱动（SendInput 真实鼠标、EnumWindows 数菜单、tkinter 全屏窗口、GetProcessMemoryInfo 采性能、管道计时冷启动）；P3 进程内 E2E 断言 E1~E5 并入 `--selftest`；P4 DELIVERY 全部 ⚠️/⬜ 项改为自动化验证 |
| 独立评估 | ① 沙箱可能拦截 SendInput——脚本对每条注入用例区分 PASS/FAIL/SKIP，SKIP 不算产品缺陷；② 全屏检测器 2s 轮询，用例需重试 ~6s；③ 测试顺序必须先拖动后穿透（穿透模式下鼠标事件不进窗口）；④ 管道协议必须保留 activate 行为，否则二次启动激活失效；⑤ 外部进程控制在沙箱内大概率被拦——需同时准备进程内断言路径作为替代验证 |
| 落地 | ✅ 命令协议 + statusJson/snapshotTo 实现；✅ `--selftest` 新增 E1 置顶/E2 任务栏隐藏/E3 穿透双向/E4 statusJson 完整性/E5 管道回环，全部 PASS，Release/Debug 退出码 0；✅ `tools/e2e_test.py` 实现（B3/C1/C2/C5/G3/H1/H2/H3/C3）；⚠️ **脚本在开发沙箱内被安全策略拦截**（subprocess.Popen/Start-Process/Start-Job 均不可用，无法后台启动 GUI 进程），需用户在普通 PowerShell 执行一次 `python tools/e2e_test.py`。DELIVERY.md 中 B3/C1/C2/C5/H1~H3 标为 🤖"脚本就绪，待沙箱外执行"并写明原因（铁律 11 要求） |
| 状态变化 | B1 置顶、B2 任务栏隐藏、C4 穿透：⚠️ 待人工 → ✅ 自动化通过；C3 退出：补 E2E 外部断言；B3/C1/C2/C5/H1~H3：⚠️/⬜ → 🤖 脚本就绪 |
| 关联 | tools/e2e_test.py、SingleInstanceGuard.h 命令协议注释、TESTING.md 第 5 节、DELIVERY.md 二·五节 |

### 待用户执行（一次性，约 30 秒）

在普通 PowerShell 中：`cd F:\桌面宠物; python tools\e2e_test.py`。把生成的 `e2e-report.json` 交给任意 AI 即可将 🤖 项转为 ✅ 或定位 FAIL。

---

## 指令模式总结（供 AI 理解用户偏好）

从以上指令可以提取用户的工作偏好：

1. **证据先行**：不接受"应该可以"，要求交付前自验、留证据（D-03）
2. **文档即事实**：交付状态只认文档，口头汇报不算数（D-04②、D-05④）
3. **架构长期主义**：目录结构、扩展机制要为后期演化预留（D-01、D-05②）
4. **AI 可接手**：所有决策和流程要落成文档，任何 AI 按文档即可继续（D-04⑤、D-05④）
5. **仓库即交付**：GitHub 仓库是最终交付物，每次任务完成必须同步（D-05③）
6. **Plan 先行**：任务先出计划、独立评估合理性、再执行；指令可能不全面，AI 要主动补全（D-06①）
7. **改动完整**：一个改名/重构必须覆盖所有涉及面，不允许改一半（D-06②）
8. **零人工测试**：用户只体验不给测试劳动，一切验证必须自动化（D-06⑤）
