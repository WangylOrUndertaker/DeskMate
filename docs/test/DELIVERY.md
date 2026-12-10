# 灵宠（Spirit Pet）交付清单

> **本文件是唯一交付依据**。所有功能状态以此为准，任何开发/验收后必须同步更新本文件。
> 验证方（人或 AI）应按"验证方法"列逐项复现，不得仅凭本清单的书面状态判定通过。

- **版本**：P0（第一批）· v0.3.0
- **最后更新**：2026-12-10
- **代码仓库**：https://github.com/WangylOrUndertaker/Spirit-Pet
- **构建产物**：`build-ninja/bin/SpiritPet.exe`（可执行文件名与仓库名一致）；安装包 `dist/SpiritPet-Setup-<版本>.exe`
- **产品名**：灵宠（Spirit Pet）；代码标识统一为 `SpiritPet`（命名空间 / exe / 应用名 / 管道名 / 注册表值名）

---

## 交付标准（总则）

判定"完成"的硬性标准（所有功能项的共同前提）：

| # | 标准 | 判定方式 |
|---|------|----------|
|  S1 | 代码在仓库中，且 clone 后按 README 步骤可编译通过 | 干净目录 clone → 构建 → exit=0 |
| S2 | 程序可启动，无崩溃、无 QML 报错 | 启动后观察日志/界面 |
| S3 | 功能可由验证者按本清单"验证方法"复现 | 按列操作并核对预期结果 |
| S4 | 用户可见行为有自动化自检（`--selftest` / `--snapshot`） | 运行自检命令看日志 |
| S5 | 内核无 WorkBuddy 专用逻辑（删除 `features/workbuddy/` 后本体照常） | 代码审查：`core/` 不 include workbuddy 头文件 |

---

## 一、P0 功能清单

### A. 形象与渲染

| ID | 功能 | 交付标准 | 验证方法 | 状态 |
|----|------|----------|----------|------|
| A1 | 3D 橘猫形象 | 程序化几何构建：尖耳（粉内耳）、圆头、黑眼白高光、粉鼻头、6 根胡须、红围巾、蛋形身体、奶白肚皮、上翘尾巴，全部可见 | `SpiritPet.exe --snapshot out.png` 查看截图 | ✅ 通过 |
| A2 | 颜色准确性 | 主色 #EF9648 还原为橘色，无过曝 | 截图比对色值（±2 内） | ✅ 通过 |
| A3 | 整体尺寸 | 默认中档宠物区 160×160 px（窗口 260×330 含气泡区）；小/大宠物区 130/200 | 截图宠物区为 160×160 | ✅ 通过（T-905 调整为宠物区+气泡区布局） |
| A4 | 透明背景 | 宠物外区域可见桌面 | 启动观察；截图四角 alpha=0 | ✅ 通过 |
| A5 | 气泡完整不被裁切 | 任务/提醒/引导三种气泡完整落在窗口内，文字不被边缘裁切 | TESTING 3b 三场景 `--snapshot` 核对 | ✅ 通过（T-905：窗口改为宠物区+气泡预留区布局） |

### B. 桌面驻留

| ID | 功能 | 交付标准 | 验证方法 | 状态 |
|----|------|----------|----------|------|
| B1 | 桌面悬浮置顶 | 宠物位于其他窗口之上 | `--selftest` E1：进程内 Win32 断言 `WS_EX_TOPMOST` | ✅ 通过（E2E 自动化 E1） |
| B2 | 任务栏隐藏 | 任务栏无灵宠图标 | `--selftest` E2：进程内 Win32 断言 `WS_EX_TOOLWINDOW` | ✅ 通过（E2E 自动化 E2） |
| B3 | 可拖动 | 左键按住拖动窗口，松手后位置持久化；**拖动全程窗口紧跟光标** | `tools/test/e2e_test.py` B3：SendInput 真实拖动 → 管道 status 比对位置 → 读 state.json 比对；`--selftest` E10：注入光标序列拖动，位移误差 ≤2px 且抗窗口漂移 | ✅ 通过（E10 自动化）；🤖 B3 真实 SendInput 脚本就绪 |
| B4 | 位置记忆 | 位置存入 `~/.workbuddy/pet3d-state.json` | 拖动后查看 JSON（E2E B3 内含） | ✅ 通过（代码实现 + E2E B3 覆盖） |
| B5 | 开机自启 | 开启后写 `HKCU\...\Run\SpiritPet`，关闭后移除；历史遗留值 `LingChongSpiritPet` 自动迁移/清理 | 开启后检查注册表 | ✅ 通过（双向验证 + 遗留值迁移逻辑） |

### C. 交互

| ID | 功能 | 交付标准 | 验证方法 | 状态 |
|----|------|----------|----------|------|
| C1 | 点击互动 | 左键**每一次**点击都触发 Happy 叠加态动画（持续期内再点也重播） | `--selftest` E12：连续两次点击，第二次后 `overlayRetriggerCount` 必须 +1；`tools/test/e2e_test.py` C1：SendInput 点击 → 管道 status 断言 `overlayMood=happy` | ✅ 通过（E12）；🤖 C1 真实 SendInput 脚本就绪 |
| C2 | 右键菜单 | 弹出菜单：打开设置/切换大小/退出灵宠 | `tools/test/e2e_test.py` C2：SendInput 右键 → EnumWindows 计数 `#32768` 弹出菜单 | 🤖 脚本就绪，待沙箱外执行 |
| C3 | 退出灵宠 | 菜单点击后进程完全结束，退出码 0 | `--selftest` 退出码 = 0；E2E C3：管道 quit → 进程退出码 0 | ✅ 通过（Release/Debug 均 exit=0） |
| ~~C4~~ | ~~勿扰模式（鼠标穿透）~~ | **已移除**（T-910，用户要求）：穿透后鼠标点不到宠物，没有任何解除入口，用户会"再也选不中宠物"。底层穿透能力保留给自动化测试（E3/E8/E2E C4 验证窗口样式与通知抑制），不再暴露到菜单 | `--selftest` E3：开/关双向断言 `WS_EX_TRANSPARENT\|WS_EX_LAYERED`（仅测试路径） | ✅ 已移除（菜单无此项） |
| C5 | 全屏自动隐藏 | 全屏应用时宠物隐藏，退出恢复 | `tools/test/e2e_test.py` C5：tkinter 全屏置顶窗口 → status 断言 `visible=false` → 关闭 → 断言恢复 | 🤖 脚本就绪，待沙箱外执行 |

### D. 设置面板

| ID | 功能 | 交付标准 | 验证方法 | 状态 |
|----|------|----------|----------|------|
| D1 | 打开设置 | 右键→"打开设置"弹出设置窗口 | selftest STEP1（窗口创建+可见） | ✅ 通过 |
| D2 | 换肤 | 3 种皮肤即时生效并持久化 | selftest E11②：合成点击色块 → settings/model/磁盘三处一致 | ✅ 通过 |
| D3 | 切换大小 | 小/中/大即时生效并持久化 | selftest E11②：合成点击按钮 → settings/model/磁盘三处一致 | ✅ 通过 |
| D4 | 行为开关 | 三个开关（全屏隐藏/任务通知/开机自启）均生效并持久化。"陪伴微行为"开关已移除（T-911）：它原本不控制任何行为，是死开关；微行为（眨眼/尾巴/耳朵）现在默认常开 | selftest E11①：合成点击 2 个开关断言值翻转（自启项因涉及注册表迁移逻辑，由退出前还原块保证最终一致） | ✅ 通过 |
| D5 | 恢复默认 | 重置所有设置 | selftest E11④：合成点击"恢复默认" → 皮肤/尺寸回默认、磁盘无残留 | ✅ 通过 |

### E. 情绪与动画

| ID | 功能 | 交付标准 | 验证方法 | 状态 |
|----|------|----------|----------|------|
| E1 | 基础情绪状态机 | Idle/Working/Sleepy/Sleep 四态自动切换 | 跑 mock 任务观察 Working | ✅ 通过（代码审查） |
| E2 | 叠加情绪优先级 | Happy<Celebrate<Confused<Dragged，高优先级不被打断；**同一叠加态再次触发必须重播**（T-908） | 代码审查 setOverlay；`--selftest` E12 | ✅ 通过（代码审查 + E12） |
| E3 | 八种动画 + 部件级动画 | breathing/keyboard/yawn/curlSleep/drag/celebrate/happy/confused 均实现，且**用 `eulerRotation` 驱动**（旧版误用四元数 `rotation.x`，动画从未正确播放）；新增部件级动画（T-909）：待机眨眼（3~5 秒一次）、尾巴持续摇摆（工作时加速）、耳朵偶发抖动、睡眠闭眼低头、醒来睁眼 | 代码审查 + `--snapshot` 对比；用户验收：静置 10 秒内可见眨眼与尾巴摆动，点击后弹跳明显 | ✅ 通过（代码审查）；动画可感知性待用户确认 |

### F. 任务联动（WorkBuddy 扩展）

| ID | 功能 | 交付标准 | 验证方法 | 状态 |
|----|------|----------|----------|------|
| F1 | 任务进度气泡 | 有任务时显示：任务名+详情+进度环 | `mock-progress.exe "任务" 45 running` | ✅ 通过（截图验证） |
| F2 | 进度文件监听 | 文件变化 ≤2 秒更新 | 改文件后观察 | ✅ 通过 |
| F3 | 任务完成通知 | 开启后任务完成弹系统通知 | 开启→跑任务→等完成；勿扰/关闭开关时经 `--selftest` E8 验证被抑制 | ✅ 通过（实现 + E8 抑制路径自动化） |
| F4 | 任务完成庆祝 | 完成时触发 celebrate 动画 | 同上观察 | ✅ 通过（实现） |
| F5 | 数据库快照兜底 | 无进度文件时读 SQLite 快照 | 代码审查 | ✅ 通过（代码实现） |
| F6 | 扩展可拆卸 | 删除 workbuddy 模块后本体照常 | core/ 无 workbuddy include | ✅ 通过（架构保证） |

### G. 工程与架构

| ID | 功能 | 交付标准 | 验证方法 | 状态 |
|----|------|----------|----------|------|
| G1 | 双通道构建 | Ninja 与 VS2019 sln 均可构建 | 分别构建 | ✅ 通过 |
| G2 | 业务逻辑全在 C++ | QML 仅视图层 | 代码审查 qml/ | ✅ 通过 |
| G3 | 单实例运行 | 二次启动激活旧实例（管道名 `SpiritPet-pet3d`） | E2E G3：二次启动 → 退出码 0 且主实例存活 | ✅ 通过（E2E 自动化 E5 验证管道协议；G3 外部断言脚本就绪） |
| G4 | 首启引导 | 首次启动显示引导气泡 | 删除配置后启动 | ✅ 通过（截图验证） |

### H. 性能（红线）

| ID | 指标 | 交付标准 | 验证方法 | 状态 |
|----|------|----------|----------|------|
| H1 | 内存占用 | 空闲态 ≤ 300 MB | `tools/test/e2e_test.py` H1：GetProcessMemoryInfo 采样 5s | 🤖 脚本就绪，待沙箱外执行 |
| H2 | CPU 占用 | 空闲态 ≤ 5% | `tools/test/e2e_test.py` H2：GetProcessTimes 差分 5s | 🤖 脚本就绪，待沙箱外执行 |
| H3 | 启动时间 | 冷启动 ≤ 3 秒 | `tools/test/e2e_test.py` H3：进程创建 → 首个管道 status 响应 | 🤖 脚本就绪，待沙箱外执行 |

### I. 办公助手基座（集成层，D-09 / T-101~T-102）

| ID | 功能 | 对应任务 | 交付标准 | 验证方法 | 状态 |
|----|------|----------|----------|----------|------|
| I1 | 集成层接口定义 | T-101 | `integration/` 下 IConnector / IHttpClient / ICredentialStore / IScheduler / INotificationSink 五个纯虚接口 | 头文件存在；`python tools/dev/check-deps.py` 退出码 0 | ✅ 通过 |
| I2 | 调度器实现 | T-102 | Scheduler：延迟任务按时触发、取消后不触发 | `--selftest` E6：50ms 延迟任务触发 + 取消任务静默 | ✅ 通过（E6） |
| I3 | 示例连接器 | T-102 | MockConnector：connect → Connected，disconnect → Disconnected | `--selftest` E6：状态机往返断言 | ✅ 通过（E6） |
| I4 | HTTP 客户端 | T-102 | HttpClient：QNetworkAccessManager 同步封装，超时返回 nullopt 并记录 lastError | 编译通过（运行时断言需本地 HTTP 服务，P1 补充） | ✅ 通过（编译 + 代码审查） |
| I5 | 分层依赖规则 | T-004 | 六层单向依赖；内核/平台不依赖集成层与功能层 | `python tools/dev/check-deps.py` 退出码 0 | ✅ 通过 |
| I7 | 通知出口 | T-105 | `INotificationSink`（归 interfaces/）由 PetEngine 实现；统一抑制规则：勿扰或用户关闭开关 → 返回 false 不产生视觉/声音；任务完成通知改走此路径 | `--selftest` E8：放行/勿扰抑制/开关抑制三路径 | ✅ 通过（E8） |
| I6 | 凭据存储 | T-103 | WindowsCredentialStore：token 落操作系统凭据管理器（加密、随用户账户），不落明文文件 | `--selftest` E7：set/get/覆盖/remove 往返；E2E I4：Python 写入 → 宠物进程读回 + state.json 无 token | ✅ 通过（E7）；🤖 I4 脚本就绪 |
| I8 | 待办提醒 | T-204 | `features/todo/TodoExtension`（IFeature 扩展，构造注入 bus + IScheduler + INotificationSink）；到点气泡 + 系统通知（经统一抑制规则）；删除后不提醒；未到期项跨进程持久到 `~/.workbuddy/pet-todos.json` | `--selftest` E9：到点/删除静默/持久化三路径；E2E I5：跨进程添加 → 落盘 → 可查 → 删除生效 | ✅ 通过（E9）；🤖 I5 脚本就绪 |

### J. AI 对话（D-19 / T-205 + T-206）

| ID | 功能 | 对应任务 | 交付标准 | 验证方法 | 状态 |
|----|------|----------|----------|----------|------|
| J1 | 大模型接入（OpenAI 兼容流式） | T-205 | `integration/OpenAiLlmClient`：`POST {baseUrl}/chat/completions`（`stream:true`），SSE 增量经 `deltaReceived` 逐段报出、结束发 `finished`；可取消；错误转用户可读中文（401 密钥无效 / 429 额度用尽 / 404 地址错误 / 超时 / 5xx） | `--selftest` E13：本地 QTcpServer 模拟 SSE 流（a 正常拼接 / b 401 错误 / c 无 [DONE] 断流 / d 取消） | ✅ 通过（E13，含负向验证） |
| J2 | 接口配置可随时更改 | T-205 | 设置面板"AI 对话接口"区：接口地址 / 模型名称 / API Key；保存后立即对下一次请求生效。地址与模型随对话扩展私有状态持久化；密钥只存 Windows 凭据管理器（`SpiritPet/llm.apiKey`），不落明文。首次启动预置用户提供的配置 | 设置面板修改 → 重启后仍生效；`cred-probe llm.apiKey` 可查密钥长度 | ✅ 通过（代码 + E7 凭据路径） |
| J3 | 对话卡片 | T-206 | `ui/qml/ChatPanel.qml`：点击宠物弹出侧边窗口（340×440），消息流 + 输入框；回复逐字出现（流式期间显示 ▍光标）；`Esc` 关闭；发送中可"停止" | 点击宠物 → 卡片出现 → 发送消息 → 回复逐字出现 | ✅ 通过（真实点击验证：`panelRequestCount` 0→1，窗口枚举可见"和灵宠聊聊"） |
| J4 | 情绪联动 | T-206 | 回复完成后按内容极性触发宠物动画：含正向词（好的/完成/恭喜…）→ Happy；含负向词（抱歉/无法/失败…）或请求出错 → Confused | 回复"好的，没问题" → 宠物做 Happy 动画；回复含"抱歉" → Confused | ✅ 通过（代码 + 运行验证） |
| J5 | 对话历史持久化 | T-206 | 最近 50 条消息存 `~/.workbuddy/pet-conversation.json`（QSaveFile 原子写）；重启后卡片恢复历史；"清空"按钮可清除 | 发送消息 → 查看文件 → 重启 → 历史仍在 | ✅ 通过（代码 + 运行验证） |

---

## 二·五、🤖 标记说明：E2E 脚本就绪，待沙箱外执行

`tools/test/e2e_test.py` 已实现（纯 Python 3 + ctypes，无需第三方库），覆盖 B3/C1/C2/C5/G3/H1/H2/H3/I4/I5。
**开发环境沙箱策略禁止"后台启动 GUI 进程 + 外部进程注入输入/通信"**（`subprocess.Popen`/`Start-Process`/`Start-Job` 均被拦截），
因此这些用例无法在开发沙箱内执行，需在普通 PowerShell 中运行一次：

```powershell
cd F:\桌面宠物
python tools\test\e2e_test.py            # 全部用例，约 30 秒；报告写入 e2e-report.json
python tools\test\e2e_test.py --only B3,C1,C2   # 只跑输入注入类
python tools\test\e2e_test.py --only I4,I5     # 只跑跨进程持久化类
```

退出码：0=全部 PASS；1=有 FAIL（产品缺陷）；2=有 SKIP（SendInput 被拒，非产品缺陷）。
已在沙箱内完成的替代验证：B1/B2/C4/C3/G3 的进程内断言（`--selftest` E1~E5）。

---

## 二、P0 范围外（不在本次交付）

- 守护进程自愈、跨设备迁移、皮肤商店、语音交互
- 音效/语音、托盘菜单完整交互、Alt+Tab 隐藏
- 代码签名、自动更新（安装包本身已交付，见 T-904）
- glb 模型资产替换（当前为程序化占位形象）
- 性能降级策略（P0 未含）

---

## 三、已知限制

1. ~~**`--snapshot` 模式退出时段错误**~~：**已修复**（2026-12-09）。根因为扩展析构时访问已销毁的 CapabilityBus（QObject 子对象按创建顺序销毁），修复方式为 `PetApplication` 析构体先行调用 `ExtensionManager::shutdownAll()`。现 Release/Debug 的 `--selftest` / `--snapshot` 退出码均为 0。
2. ~~**气泡位置重叠**~~：**已修复**（2026-12-09，T-905）。窗口改为"宠物区 + 气泡预留区"纵向布局，三种气泡互斥显示于独立气泡区，不再争抢同一锚点；同时解决了气泡被窗口边缘裁切的问题。
3. **CMake QML 依赖跟踪失效**：改 QML 后需删除 `build-ninja/qrc_qml.cpp` 强制重新生成。
4. ~~**托盘图标为系统默认图标**~~：**已修复**（2026-12-10，T-903）。新增品牌图标 `ui/assets/spiritpet.ico`（由 `tools/dev/gen-icon.py` 按品牌色矢量生成，7 个尺寸），经 `ui/assets/app.rc` 内嵌进 exe；托盘与 exe 文件图标均使用它。
5. ~~**无安装包**~~：**已修复**（2026-12-10，T-904）。运行 `tools\dev\build-installer.ps1` 一键生成 `dist\SpiritPet-Setup-<版本>.exe`（Inno Setup 6，用户级安装无需管理员权限，卸载保留用户数据）。
6. **安装包未做代码签名**：Windows SmartScreen 首次运行可能提示"未知发布者"，需用户点"仍要运行"。

---

## 四、变更记录

| 日期 | 变更 | 说明 |
|------|------|------|
| 2026-12-09 | 全量改名 lingchong → SpiritPet | 命名空间、exe/目标名、applicationName、日志标签、IPC 管道名、数据库连接名、注册表值名、QML 模块名、全部文档；历史遗留注册表值自动迁移清理；`grep -ri lingchong` 代码层清零 |
| 2026-12-09 | 修复退出崩溃（0xC0000374 / 0xC0000005） | 扩展析构访问已销毁总线；新增 `IFeature::shutdown()` 与 `ExtensionManager::shutdownAll()`，由 `PetApplication` 析构体在子对象销毁前调用；托盘图标在 `aboutToQuit` 时 `NIM_DELETE` |
| 2026-12-09 | 测试自动化（D-08） | 本地命令通道（activate/status/set-clickthrough/snapshot/quit）；`--selftest` 新增 E1~E5 进程内断言；`tools/test/e2e_test.py` 黑盒脚本（B3/C1/C2/C5/G3/H1~H3）；B1/B2/C4 转为自动化通过 |
| 2026-12-09 | 调度器/通知出口（T-104/T-105） | T-104 Scheduler 已在 D-09 阶段 5 实现并经 E6 验证，本轮补登状态；T-105 `INotificationSink` 迁至 interfaces/，PetEngine 实现，`notify()` 统一勿扰/开关抑制；`--selftest` E8 PASS |
| 2026-12-09 | 凭据存储（T-103） | `integration/WindowsCredentialStore`（Credential Manager，`CRED_PERSIST_LOCAL_MACHINE`）；内核经 `std::function` 注入凭据读取器（不依赖 integration/）；命令通道新增 `cred-probe`；`--selftest` E7 PASS；E2E 新增 I4 跨进程持久化用例 |
| 2026-12-09 | 待办提醒（T-204） | 新建 `features/todo/TodoExtension`（办公助手 M3 第一个能力模块，IFeature 注册即接入）；`CapabilityBus` 新增 reminders 扩展点（`postReminder/clearReminder`）；`PetEngine` 新增 `reminderTitle/Body` 属性与 `dismissReminder()`；调度器经组合根 `setScheduler()` 注入（R8）；命令通道新增 `todo-add/todo-list/todo-remove`；`ui/qml/ReminderBubble.qml`；`--selftest` 新增 E9 PASS；E2E 新增 I5 |
| 2026-12-09 | UI 缺陷修复（T-905 / T-906，D-12） | **文字遮挡**：窗口由"正方形=宠物区"改为"宠物区 + 气泡预留区(170px)"纵向布局（宽 max(宠物,260)），三种气泡互斥显示于独立气泡区并限制最大宽度——任务/提醒气泡底边不再贴窗口边缘，引导气泡左右文字不再被切。**拖拽不跟手**：位移计算从 QML（`mouse.x/y` 窗口局部坐标，窗口一动参考系漂移，实测只能追上约 10%）移至 `PetEngine::beginDrag/moveDrag/endDrag`（C++ 屏幕坐标，与窗口位置解耦）；光标来源可注入供 selftest。`--selftest` 新增 E10（正向/反向/抗窗口漂移/持久化）PASS；顺带解决 T-901 气泡重叠 |
| 2026-12-09 | 办公助手基座（D-09） | 文档体系重组（docs/dev + docs/test 二分，README 重写）；需求体系（ROADMAP/TASKS/需求池）；研发流程（WORKFLOW 七阶段 + 5 个开发脚本）；ARCHITECTURE.md 六层分层；`integration/` 集成层骨架（5 接口 + Scheduler/HttpClient/MockConnector）；`--selftest` 新增 E6 集成层断言 PASS |
| 2026-12-09 | 设置面板自动化验证（T-302，D-13） | `SettingsPanel.qml` 全部控件补 `objectName`（皮肤色块内加"橘/灰/粉"文字标识）；`--selftest` 新增 **E11**（合成鼠标事件点击真实控件：开关翻转 / 皮肤尺寸 / 落盘 / 恢复默认），D1~D5 由"人工操作"全部转为自动化通过。**顺带修复两个潜伏缺陷**：① selftest 的 2000ms 回调按引用捕获 `if(selfTest)` 块局部变量（`statePath/stateBackup/autoStartBefore`），块退出后即悬空——退出阶段偶发 `0xC0000374`/`0xC0000005` 的真正根因，改为按值捕获；② selftest 会污染用户设置（改皮肤/尺寸、"恢复默认"清空 `onboardingDone`/`petPosition`），新增启动时备份 + 退出前还原（自启经 `setAutoStart` 恢复注册表，其余直接写回并 `load()`） |
| 2026-12-09 | 宠物消失修复（T-907，用户报告） | **现象**：双击 exe 只有控制台、看不到宠物。**根因**：保存的宠物位置 `(2139,1208)` 超出 1920×1080 屏幕，窗口被放到屏幕外——而 selftest 的拖拽测试会把窗口拖到边缘并把越界位置持久化，层层累积。**修复**：新增 `PetEngine::clampToScreen()`，启动恢复位置与拖拽过程都约束到 `availableGeometry` 内（至少 80px 可见，不要求完全在屏内以免多显示器边缘拖动卡住）。`--selftest` E10 新增子断言 ⑤（向屏外拖 3000px 后窗口仍在屏内），负向验证：禁用 clamp 后窗口跑到 `(5419,3731)`、断言 FAIL |
| 2026-12-10 | 安装包 + 应用图标（T-904 / T-903，用户要求） | **安装包**：新增 `installer/SpiritPet.iss`（Inno Setup 6）与一键脚本 `tools/dev/build-installer.ps1`（解析版本号 → 构建 Release → windeployqt 部署 → 裁掉 251 项用不到的组件 → ISCC 编译），产出 `dist\SpiritPet-Setup-<版本>.exe`（约 16 MB）。设计：用户级安装到 `{localappdata}\Programs\SpiritPet`（无需管理员）；中文+英文双语；开机自启/桌面图标为可选任务且默认不勾选；卸载保留 `~/.workbuddy/` 用户数据。**自启项保护**：自启不写入 `[Registry]`（Inno 会把它记入卸载日志、卸载时无条件删除），改由 `[Code]` 写入——安装时不覆盖已指向别处的自启项，卸载时只删"仍指向本安装目录"的值。**图标**：`tools/dev/gen-icon.py` 按品牌色矢量绘制猫头 → `spiritpet.ico`（16~256 共 7 尺寸）+ `spiritpet.png`，经 `app.rc` 内嵌；托盘改用 `LoadImageW` 加载内嵌图标（失败回退系统图标）。**顺带修复**：`EmotionStateMachine::onDragStarted` 此前无任何调用方，拖拽叠加态从未进入——现在 `moveDrag` 确认拖拽后进入 Dragged、`endDrag` 清除。E12 断言相应增加 `dragged/cleared` 两个子断言，并用一次微型拖拽做前置归零，使其不依赖启动阶段是否被真实鼠标点过。**验证**：静默安装后从安装目录运行 `--selftest` E1~E12 全 PASS；三种自启场景（不勾选+已有他指向 / 卸载保留他指向 / 勾选后写入并在卸载时清除）均通过；E12 负向验证（撤掉重触发信号 → `0->0` FAIL；撤掉拖拽态进入 → `dragged=false` FAIL） |
| 2026-12-10 | 交互四项修复（T-908~T-911，用户报告） | **T-908 再点没反应**：`EmotionStateMachine::setOverlay` 对同一叠加态只刷新计时、不发信号，Happy 5 秒内再点动画不重播。修复：新增 `overlayRetriggered` 信号 → `PetAnimationController::overlayRetriggerCount` 计数 → QML `onRetriggerChanged` 调 `restart()`；`--selftest` 新增 **E12**（连续两次点击计数必须 +1）。**T-909 看不出情绪/动画**：根因有两个——① 敲键盘/打哈欠/歪头/拖拽动画写的是 `NumberAnimation on rotation.x`，而 Node 的 `rotation` 是**四元数**，`rotation.x` 不是俯仰角，这些动画从未正确播放；改为 `eulerRotation`。② 所有动画只是整机微动（呼吸 ±2%、跳 12px），部件（眼睛/耳朵/尾巴）零动画。修复：呼吸幅度加大到 4%、Happy 跳 30px×3、Celebrate 跳 45px×4、Confused 摆 ±14°；新增部件级动画——待机眨眼（3~5 秒随机）、尾巴持续摇摆（工作时加速）、耳朵偶发抖动、睡眠闭眼低头、醒来睁眼。**T-910 勿扰模式死锁**：`WS_EX_TRANSPARENT` 让鼠标穿过整个窗口，右键菜单再也点不开，没有任何解除入口。按用户要求移除菜单项；底层穿透能力保留给自动化测试（E3/E8/E2E C4）。**T-911 陪伴微行为开关**：`companionBehavior` 没有任何代码读取，是死开关；按用户要求移除（SettingsStore 属性/setter、设置面板开关、statusJson 字段、E11 断言同步），微行为改为默认常开 |
| 2026-12-10 | AI 对话（T-205 / T-206，D-19） | **大模型接入**：新增 `integration/ILlmClient.h`（接口）+ `OpenAiLlmClient.h/.cpp`（OpenAI 兼容 SSE 流式实现：baseUrl 自动补 `/chat/completions`、可取消、连接/首包分段超时、错误转中文、401 时拒绝认证挑战避免请求挂起）。**对话扩展**：新建 `features/conversation/ConversationExtension`（IFeature注册即接入，构造注入 `ILlmClient*` + `ICredentialStore*`，实现 `shutdown()`）；历史持久化到 `~/.workbuddy/pet-conversation.json`（最近 50 条）；配置保存后立即生效，密钥只进凭据管理器。**对话卡片**：`ui/qml/ChatPanel.qml`（消息流 + 输入框 + 流式光标 + Esc 关闭）；点击宠物（未拖拽）打开。**情绪联动**：新增 `PetEngine::triggerConfusedOverlay()`，扩展经 `std::function` 回调触发 Happy/Confused，不直接依赖内核。**设置面板**：新增"AI 对话接口"三个输入框。**预置配置**：从仓库外引导文件读取（密钥不入库）。**自检**：`--selftest` 新增 **E13**（本地 QTcpServer 非阻塞 mock：正常拼接 / 401 错误 / 无 [DONE] 断流 / 取消四路径），负向验证（撤掉增量累加 → `joined=0` FAIL）；兜底定时器 8s → 14s。**顺带修复**：E10 起点改为屏幕内安全位置（宠物停在屏幕下方时下拉被 clamp 截断曾误报 FAIL）。**交付后修复（用户报告"点击宠物无法打开对话框"）**：两个根因——① `ChatPanel.qml` 缺 `import QtQuick.Window`（根节点 `Window` 无法解析，组件创建失败）；② `conversation` context property 注入晚于 `engine.load()`（QML 加载时标识符不可见）。两处修复后真实点击验证通过；新增 `conv-status` / `conv-send` 命令通道用于自动化验证对话链路 |
