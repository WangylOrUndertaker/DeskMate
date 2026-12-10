# 灵宠（Spirit Pet）测试建议

> 配合[DELIVERY.md](DELIVERY.md)使用：DELIVERY.md 定义"交付标准"，本文档定义"怎么测"。
> 供人工验收或其他 AI 验证交付标准时使用。

---

## 一、自动化测试（无需人工，优先执行）

### 1. 编译验证

```powershell
# 前置：Qt 5.15.2 msvc2019_64、VS2019、Windows SDK 10.0.22621.0
# 在 PowerShell 中设置 MSVC 环境（详见 README"构建"章节）
cmake --build build-ninja --target SpiritPet
```

**通过标准**：exit=0，生成 `build-ninja/bin/SpiritPet.exe`。

### 2. 交互自检（核心功能链路）

```powershell
cd build-ninja\bin
$env:QT_FORCE_STDERR_LOGGING = "1"
.\SpiritPet.exe --selftest 2>&1 | Select-String "selftest"
```

**通过标准**：依次输出 STEP1~STEP5 且无 FAILED，**且进程退出码为 0**（`$LASTEXITCODE`）：
- STEP1 result: settings window created, visible = true
- STEP2 result: skin = "grayblue"  model.skinId = "grayblue"
- STEP3 result: size = "large"  model.sizeId = "large"
- STEP4: settings window closed
- STEP5: calling requestQuit()

**E2E 进程内断言（STEP4 与 STEP5 之间输出，必须全部 PASS）**：
| 断言 | 覆盖条目 | 检查内容 |
|------|----------|----------|
| E1 置顶 | B1 | `WS_EX_TOPMOST` 已设置 |
| E2 任务栏隐藏 | B2 | `WS_EX_TOOLWINDOW` 已设置 |
| E3 穿透开关 | C4 | 开启时 `WS_EX_TRANSPARENT\|WS_EX_LAYERED` 同时置位且 `isClickThrough()=true`；关闭后两者均清除 |
| E4 statusJson | 命令通道 | 含 settings/state，窗口宽高 >0，hwnd 与真实句柄一致 |
| E5 命令通道回环 | 命令通道 | 通过真实命名管道发送 `status`，收到 `ok=true` 的 JSON 响应 |
| E6 集成层骨架 | I1~I3 | Scheduler：50ms 延迟任务触发、取消的任务静默；MockConnector：connect/disconnect 状态往返 |
| E8 通知出口 | I7 | 经 `INotificationSink*` 调用 notify：放行路径返回 true；勿扰（穿透）开启时返回 false 且抑制；用户关闭通知开关时返回 false 且抑制。验证后恢复原设置 |
| E7 凭据存储 | I6 | WindowsCredentialStore：set→get 一致、覆盖写入生效、remove 后读回为空；沙箱拦截 CredWrite 时输出"被环境拦截"（不判失败，由 E2E I4 复核） |
| E9 待办提醒 | I8 | 经真实命令管道 `todo-add` 300ms 到期 → `statusJson` 含 `reminder` 且通知未被抑制；`todo-add` 后立即 `todo-remove` → 600ms 内无提醒；`todo-list` 可查且持久化文件存在 |
| E10 拖拽跟手 | B3 / T-906 / T-907 | 注入确定性光标序列驱动 `PetEngine::beginDrag/moveDrag/endDrag`：① 拖 (+120,+80) 窗口位移误差 ≤2px；② 反向拖 (−70,−40) 无累积漂移；③ **每步故意把窗口放偏 15px**（模拟窗口滞后一帧）仍精确到位——这是旧 QML 局部坐标算法的"照妖镜"；④ 位置已持久化；⑤ **向屏幕外拖 3000px**，窗口仍被约束在屏幕内（至少 80px 可见）——这是"程序在运行但看不到宠物"的照妖镜 |
| E11 设置面板 | D1~D5 / T-302 | 合成鼠标事件点击真实 QML 控件（非直接调 setter）：① 行为开关（全屏隐藏 / 任务通知）点击后值翻转；② 皮肤色块 + 尺寸按钮点击后 `settings` 与 `petModel` 同步变化（目标值取"三值环移的下一项"以保证必变）；③ `state.json` 已落盘新值；④ 点"恢复默认"后皮肤/尺寸回默认且磁盘无残留。控件经 `Repeater::itemAt(index)` 定位（delegate 不在 QObject 父子树上，`findChild` 找不到） |
| E12 点击重触发 | C1 / T-908 | **前置归零**：注入光标做一次 40px 微型拖拽再松手——断言拖拽中 `overlayMood=dragged`、松手后叠加态清空（`onDragStarted` 此前无任何调用方，拖拽态从未进入，本断言顺带覆盖）。随后连续两次 `simulateClickInteraction()`：第一次后 `overlayMood=happy` 且叠加动画为 happy；第二次后 `overlayRetriggerCount` 必须 +1。旧版对同一叠加态只刷新计时不发信号，"再点一次没反应"——本断言是其照妖镜。负向验证：撤掉 `overlayRetriggered` 信号 → 计数 `0->0` FAIL；撤掉 `onDragStarted` 调用 → `dragged=false` FAIL |
| E13 对话流式 | J1 / T-205 | 本地 `QTcpServer` **非阻塞** mock OpenAI 兼容 SSE 流（在 `newConnection` 里用 `waitForReadyRead` 会阻塞 GUI 线程，客户端 `onFinished` 永远排不上事件循环——这是本断言的照妖镜）：**a** 三段增量经 `deltaReceived` 拼成完整回复且 `finished` 的 fullText 一致；**b** 服务端 401 → `failed` 携带含"密钥"的可读中文；**c** 无 `[DONE]` 直接断连 → 仍发出 `finished` 且内容完整（不丢已生成内容）；**d** 挂起连接 → `cancel()` → 不发 `finished`、`isBusy()` 复位。负向验证：撤掉增量累加 → `joined=0` FAIL。本断言不访问外网，额度/网络不影响自检 |

> 退出码非 0（如 `0xC0000374` 堆损坏 / `0xC0000005` 访问冲突）说明析构顺序有问题，**不得视为通过**。
> 2026-12-09 曾因扩展析构访问已销毁总线导致该问题，已修复（见 [DELIVERY.md](DELIVERY.md) 变更记录）。

### 2b. 退出崩溃定位方法（仅在自检退出码非 0 时使用）

```powershell
# 用 Debug 构建复现（Debug CRT 会把堆损坏提前暴露为访问冲突，栈更接近根因）
cmake -S . -B build-debug -G Ninja -DCMAKE_MAKE_PROGRAM="F:\Qt\Tools\Ninja\ninja.exe" -DCMAKE_PREFIX_PATH="F:\Qt\5.15.2\msvc2019_64" -DCMAKE_BUILD_TYPE=Debug
cmake --build build-debug
& "D:\Windows Kits\10\Debuggers\x64\cdb.exe" -o -G -g -c "sxe av; g; .echo ===CRASH===; .ecxr; k 30; q" build-debug\bin\SpiritPet.exe --selftest
```

读取 `===CRASH===` 之后的调用栈：崩溃帧落在哪个类的析构函数中，即说明该对象在析构时访问了已销毁的依赖。

### 3. 形象快照

```powershell
.\SpiritPet.exe --snapshot out.png
```

**通过标准**：生成 260×370 PNG（宠物区 200 + 气泡预留区 170），橘猫完整（耳/眼/鼻/胡须/围巾/尾巴），背景透明，**退出码 0**。

### 3b. 气泡完整性（T-905 回归项）

三种气泡都必须完整落在窗口内、文字不被任何边缘裁切：

| 场景 | 触发方式 | 预期 |
|---|---|---|
| 引导气泡 | 删除 state.json 或 `onboardingDone=false` 后 `--snapshot` | 标题 + 正文 + 三个圆点 + "下一步"按钮全部可见 |
| 任务气泡 | `mock-progress.exe "任务" 60 running` → `--snapshot` | 任务名 + 详情 + 进度环完整，下边框不贴窗口边缘 |
| 提醒气泡 | 管道发送 `todo-add 提醒 \| +50` → `--snapshot` | 标题 + 正文 + "知道了"按钮完整 |

截图可用像素检查辅助判定：四角 alpha 应为 0（透明），气泡区域边缘应有完整边框像素。

### 4. 任务数据链路

```powershell
.\tools\test\mock-progress.exe "验证任务" 60 running
.\SpiritPet.exe --snapshot bubble.png
.\tools\test\mock-progress.exe --clear
```

**通过标准**：bubble.png 中宠物下方出现气泡，含"验证任务"文字和约 60% 的进度环。

### 5. E2E 黑盒测试（外部驱动，覆盖输入注入/全屏/性能）

```powershell
# 需在普通 PowerShell 中运行（开发沙箱禁止后台启动 GUI 进程 + 外部注入）
python tools/test/e2e_test.py                  # 全部用例，约 30 秒
python tools/test/e2e_test.py --only B3,C1,C2  # 子集
```

覆盖：B3 真实拖动+持久化、C1 点击互动、C2 右键菜单（EnumWindows 计数）、C5 全屏隐藏（tkinter 全屏窗口）、G3 单实例、H1/H2/H3 性能、C3 退出码、I4 凭据跨进程持久化、I5 待办跨进程持久化。
报告写入 `e2e-report.json`。退出码 0=全 PASS，1=有 FAIL，2=有 SKIP（SendInput 被环境拒绝，非产品缺陷）。

**本地命令通道协议**（`tools/test/e2e_test.py` 的依赖；也可手工用任意命名管道客户端调试）：

| 命令 | 响应 |
|------|------|
| `activate` | `{"ok":true,"cmd":"activate"}` + 激活窗口（任何未知命令同此行为） |
| `status` | `{"ok":true,"status":{window/settings/state/...}}` |
| `set-clickthrough <0\|1>` | `{"ok":true,"clickThrough":bool}` |
| `snapshot <path>` | `{"ok":bool,"path":"..."}`（GUI 线程内 grabWindow） |
| `quit` | `{"ok":true}` 后进程退出，退出码 0 |
| `cred-probe <key>` | `{"ok":true,"exists":bool,"length":int}`（只报存在性与长度，不回传 secret；未注入时 `probe:"unavailable"`） |
| `todo-add <标题> \| <+ms 或 ISO时间>` | `{"ok":true,"id":"<n>"}`；失败时 `{"ok":false,"error":"..."}`。标题与时间用 ` \| ` 分隔；`+300` 表示 300ms 后，也可用 `2026-12-09T18:00:00` 绝对时间 |
| `todo-list` | `{"ok":true,"todos":[{id,title,dueAt,reminded}]}` |
| `todo-remove <id>` | `{"ok":true,"removed":bool}` |
| `conv-status` | `{"ok":true,"present":bool,"configured":bool,"panelRequestCount":int,"busy":bool,"streamingText":"...","lastError":"...","messageCount":int,"baseUrl":"...","model":"...","apiKeySet":bool}`（对话扩展诊断；`present:false` 表示扩展未注册） |
| `conv-send <text>` | `{"ok":bool}`（经对话扩展发送消息；false = 未配置/正忙/空文本。配合 `conv-status` 轮询可自动化验证真实 LLM 交互） |

管道名：`\\.\pipe\SpiritPet-pet3d`。请求/响应均为单行，`\n` 结尾。

> 命令中的 ` \| ` 在 Markdown 表格内为转义写法，实际发送时就是一个竖线 `|`。

---

## 二、人工测试用例（按 DELIVERY.md 对照）

### T1 拖动与位置记忆（对应 B3/B4）

| 步骤 | 操作 | 预期 |
|------|------|------|
| 1 | 启动程序，左键按住宠物拖到屏幕另一位置 | 宠物**紧跟鼠标**移动，无滞后、无拖尾（T-906 修复后位移按屏幕坐标计算） |
| 2 | 松开鼠标 | 宠物停留在新位置 |
| 3 | 右键→退出灵宠，再重新启动 | 宠物出现在步骤 2 的位置 |

### T2 右键菜单（对应 C2/C3）

| 步骤 | 操作 | 预期 |
|------|------|------|
| 1 | 右键宠物 | 弹出 3 项菜单：打开设置/切换大小/退出灵宠（"勿扰模式"已按用户要求移除，T-910） |
| 2 | 点击"切换大小" | 宠物在小/中/大间循环变化 |
| 3 | 点击"退出灵宠" | 程序完全退出，任务管理器无 SpiritPet.exe |

### T3 点击互动与待机小动作（对应 C1 / E3，T-908/T-909 用户验收）

| 步骤 | 操作 | 预期 |
|------|------|------|
| 1 | 左键单击宠物 | 宠物明显弹跳 3 下（约 30px），耳朵抖动 |
| 2 | 立刻再点一次 | **再次弹跳**——连点连跳，不会"点一次就不动"（T-908） |
| 3 | 不碰宠物，静置观察 10 秒 | 能看到眨眼（眼睛闭成一条线再睁开，3~5 秒一次）、尾巴持续左右摇摆、偶尔耳朵抖一下（T-909） |

### T4 全屏隐藏（对应 C5，默认开启）

| 步骤 | 操作 | 预期 |
|------|------|------|
| 1 | 打开浏览器播放视频并全屏 | 2 秒内宠物隐藏 |
| 2 | 退出全屏 | 宠物重新出现且置顶 |

### T5 开机自启（对应 B5）

| 步骤 | 操作 | 预期 |
|------|------|------|
| 1 | 打开设置，勾选"开机自启" | 注册表 `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` 出现 `SpiritPet` 值 |
| 2 | 取消勾选 | 该注册表值被删除 |

### T6 任务完成通知（对应 F3/F4）

| 步骤 | 操作 | 预期 |
|------|------|------|
| 1 | 设置中开启"任务完成系统通知" | 开关保持 |
| 2 | `mock-progress.exe "通知测试" 50 running` | 气泡显示任务 |
| 3 | `mock-progress.exe --clear`（模拟完成） | 2 秒内弹出系统通知"任务完成"，宠物播放 celebrate 动画 |

### T6b 待办提醒（对应 I8，可用命令通道替代手工操作）

| 步骤 | 操作 | 预期 |
|------|------|------|
| 1 | 向管道发送 `todo-add 喝水 \| 2026-12-09T18:00:00`（或 `+60000`） | 返回 `{"ok":true,"id":"1"}` |
| 2 | 到点 | 宠物显示"待办提醒"气泡 + 系统通知；宠物做困惑表情 |
| 3 | 点击气泡"知道了" | 气泡收起 |
| 4 | 在设置面板关闭"任务完成系统通知"后重复步骤 1~2 | 气泡仍显示，但**不弹系统通知**（经 T-105 统一抑制规则；勿扰模式已无 UI 入口，该路径由 `--selftest` E8 自动化覆盖） |

### T7 首启引导（对应 G4）

| 步骤 | 操作 | 预期 |
|------|------|------|
| 1 | 关闭程序，删除 `%USERPROFILE%\.workbuddy\pet3d-state.json` | — |
| 2 | 启动程序 | 宠物下方显示"你好，我是灵宠…"引导气泡 |
| 3 | 点击"开始使用" | 气泡消失，不再出现 |

### T8 性能红线（对应 H1/H2/H3）

| 步骤 | 操作 | 预期 |
|------|------|------|
| 1 | 启动程序，静置 5 分钟 | 任务管理器：内存 ≤ 300 MB，CPU ≤ 5% |
| 2 | 冷启动计时（双击到宠物出现） | ≤ 3 秒 |

---

## 三、回归测试触发条件

以下改动后必须重跑自动化测试 1~4：

- 修改 `ui/qml/` 下任何文件（注意：需先删除 `build-ninja/qrc_qml.cpp` 再构建）
- 修改 `core/PetEngine.*`、`core/SettingsStore.*`、`app/main.cpp`
- 修改 `features/workbuddy/` 下数据读取逻辑

---

## 四、测试结果记录模板

验证方完成测试后，按下表记录并附在交付记录中：

```
测试人/AL：
测试日期：
自动化测试：编译[ ] 自检[ ] 快照[ ] 数据链路[ ]
人工测试：T1[ ] T2[ ] T3[ ] T4[ ] T5[ ] T6[ ] T7[ ] T8[ ]
发现问题：（描述+复现步骤）
结论：通过 / 有条件通过（列条件）/ 不通过（列阻塞项）
```
