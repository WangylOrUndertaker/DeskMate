# DeskMate（Spirit Pet）测试建议

> 配合[DELIVERY.md](DELIVERY.md)使用：DELIVERY.md 定义"交付标准"，本文档定义"怎么测"。
> 供人工验收或其他 AI 验证交付标准时使用。

---

## 一、自动化测试（无需人工，优先执行）

### 1. 编译验证

```powershell
# 前置：Qt 5.15.2 msvc2019_64、VS2019、Windows SDK 10.0.22621.0
# 在 PowerShell 中设置 MSVC 环境（详见 README"构建"章节）
cmake --build build-ninja --target DeskMate
```

**通过标准**：exit=0，生成 `build-ninja/bin/DeskMate.exe`。

### 2. 交互自检（核心功能链路）

> **T-217 起 exe 是 GUI 子系统（不再弹控制台），因此没有 stdout**。日志必须经 `--log <file>` 落盘读取。
> 推荐直接用一键脚本（它已内置日志文件读写与断言）：

```powershell
cd F:\桌面宠物
powershell -NoProfile -ExecutionPolicy Bypass -File "tools\dev\selftest.ps1"
```

#### 测试分级（T-221，2026-12-10）

全套 52 秒并不是花在断言上。实测拆解：

| 环节 | 耗时 | 性质 |
|------|------|------|
| `--selftest` 本体（E1~E28） | 15.1s | **行为断言** |
| `check-selftest-restore` 兜底还原 | 23.0s | 环境检查 |
| `check-no-console` 无控制台 | 6.2s | 环境检查 |
| `check-single-instance` 单实例 | 5.7s | 环境检查 |
| 构建（无改动） | 3.3s | 必需 |
| 文档三项 | 1.0s | 文档 |

**结论：贵的是环境检查（35s），不是断言（14.2s）。** 所以分级切在这里，**不删任何断言**。

| 模式 | 命令 | 耗时 | 何时用 |
|------|------|------|--------|
| L1 快速 | `.\tools\dev\selftest.ps1 -Quick` | ~22s | **每次改完代码** |
| L1 定向 | `.\tools\dev\selftest.ps1 -Quick -Only E9,E11` | ~22s | 只想看相关断言时（信噪比更好） |
| L2 完整 | `.\tools\dev\selftest.ps1` | ~52s | **提交前 / 每天一次** |
| L3 全量 | L2 + `python tools\test\e2e_test.py` | 沙箱外 | 里程碑 / 发版前 |

不知道该跑哪几条？让它按改动文件推导：

```powershell
python tools\dev\plan-tests.py
```

它会列出改动文件、命中的断言编号、以及可以直接复制的命令。规则在 `plan-tests.py` 的 `RULES` 表里，新增模块时记得加一行。

> ⚠ **`-Only` 的语义**：目前只收窄**校验范围**（程序内部仍跑完整断言流程，只是不检查未指定的编号），主要收益是信噪比；真正省时间的是 `-Quick`。
> ⚠ **`-Quick` 跳过的三项检查在提交前必须跑一次**——它们守的是"配置没被误改"（允许第二个实例、exe 退回控制台子系统、自测污染用户数据），坏了不会在业务断言里暴露。

手动跑单个自测时：

```powershell
cd build-ninja\bin
$log = "$env:TEMP\sp.log"
.\DeskMate.exe --selftest --log $log
Get-Content $log -Encoding UTF8 | Select-String "selftest|e2e"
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
| E11 设置面板 | D1~D5 / T-302 / T-279 | 合成鼠标事件点击真实 QML 控件（非直接调 setter）：① **行为区只有两个开关**（任务通知 / 开机自启，`cardBehavior` 内枚举 `PetSwitch` 计数 == 2）且点击后值翻转；② 皮肤与尺寸**不可切换**（设置页无对应控件、设 orange 后 `skinId` 仍为 `grayblue`、无 `cyclePetSize` 入口）；③ `state.json` 已落盘新值；④ 点"恢复默认"后磁盘无 `skin`/`petSize` 残留。两个开关显式声明、按 `objectName` 用 `findChild` 定位（不用 `Repeater`，delegate 不在 QObject 父子树上） |
| E12 点击重触发 | C1 / T-908 | **前置归零**：注入光标做一次 40px 微型拖拽再松手——断言拖拽中 `overlayMood=dragged`、松手后叠加态清空（`onDragStarted` 此前无任何调用方，拖拽态从未进入，本断言顺带覆盖）。随后连续两次 `simulateClickInteraction()`：第一次后 `overlayMood=happy` 且叠加动画为 happy；第二次后 `overlayRetriggerCount` 必须 +1。旧版对同一叠加态只刷新计时不发信号，"再点一次没反应"——本断言是其照妖镜。负向验证：撤掉 `overlayRetriggered` 信号 → 计数 `0->0` FAIL；撤掉 `onDragStarted` 调用 → `dragged=false` FAIL |
| E13 对话流式 | J1 / T-205 | 本地 `QTcpServer` **非阻塞** mock OpenAI 兼容 SSE 流（在 `newConnection` 里用 `waitForReadyRead` 会阻塞 GUI 线程，客户端 `onFinished` 永远排不上事件循环——这是本断言的照妖镜）：**a** 三段增量经 `deltaReceived` 拼成完整回复且 `finished` 的 fullText 一致；**b** 服务端 401 → `failed` 携带含"密钥"的可读中文；**c** 无 `[DONE]` 直接断连 → 仍发出 `finished` 且内容完整（不丢已生成内容）；**d** 挂起连接 → `cancel()` → 不发 `finished`、`isBusy()` 复位。负向验证：撤掉增量累加 → `joined=0` FAIL。本断言不访问外网，额度/网络不影响自检 |
| E14 点击弹出对话卡片 | J3 / T-206 | 合成鼠标按下/松开事件到宠物区 → 必须触发 QML `MouseArea.onReleased` → `conversation.openPanel()`（`panelRequestCount` +1）。覆盖"QML 组件能否加载 + context property 注入是否及时"整条链路——曾因 `ChatPanel.qml` 缺 `import QtQuick.Window`、`conversation` 注入晚于 `engine.load()` 而失效，E13 只测 C++ 层 mock 流式完全没覆盖到。**几何子断言（T-912 层叠照妖镜）**：经 `conv-inject` 注入两条消息 → 断言气泡真实渲染，且每个 delegate 行高必须容纳内部气泡（`bubble.height ≤ 行高`）、相邻行不重叠——旧版行高写 `bubble.implicitHeight + 8` 而 Rectangle 的 implicitHeight 恒为 0，每行仅 8px、33px 的气泡溢出行外全部层叠（用户 2026-12-10 报告）。负向验证：① 移除 `import QtQuick.Window` → `after=before` FAIL；② 行高改回 `bubble.implicitHeight + 8` → `h=8, bubble=33`、`noOverlap=0` FAIL |
| E15 自定义接口开关 | J7 / T-210 / T-211 | **"默认只用免费通道"的照妖镜**，只读式：只切换开关，**不写入、不删除任何用户配置与密钥**。① 关闭开关 → `usingDefault=true`；② 本地存有完整自定义配置但开关关闭 → **仍** `usingDefault=true`（"是否使用"只由开关决定，不能因为本地有配置就自动改走自定义通道）；③ 打开开关 → `usingDefault=false`；④ 再关掉 → 回到 `usingDefault=true`；⑤ 开关与配置就绪状态还原到测试前。输出里 `covered` 表示第 ③ 步是否真实覆盖：本机有完整自定义配置时 `covered=1`，否则跳过第 ③ 步（不影响判定）。**为什么只读**：自检若尝试写入测试密钥，在受限环境下会写不进凭据管理器，随后的"还原"逻辑因此走错分支，曾清空用户真实的主密钥与接口地址。负向验证：把通道选择改回"配置完整就用自定义" → 输出 `off=0 cfgOff=0 ... covered=1` FAIL。同族规则：设置页未开启时自定义区域必须 `enabled=false`（置灰）并显示"未开启"提示，已用截图核验 |
| E16 备用通道开关 | J6 / T-212 | **"不许在用户不知情下自动扣费"的照妖镜**，只读式：① 关闭开关 → `fallbackEnabled=false`（这就是"额度用尽不自动切换"的开关位）；② 打开 → 开关置位，且 `fallbackReady` 不因切换而改变（配置完整性只看地址/模型/密钥是否齐全）；③ 还原到测试前的值。与 E15 同样**不写入任何配置与密钥**。负向验证：把 `applyFallbackConfig()` 里的 `if (!m_fallbackEnabled) return false;` 删掉 → 额度用尽时仍会自动切到计费通道 |
| E17 自测兜底还原 | T-219 | **"selftest 不能污染用户数据"的照妖镜**。缺陷背景：还原只挂在正常退出路径，进程被强杀（Stop-Process / 沙箱超时 / 关窗口 / 崩溃）时还原永不执行，用户皮肤与尺寸被永久留在测试值上——**本项目实际发生过**（用于 UI 截图的脚本 `proc.terminate()` 强杀程序，把用户皮肤留在了 pink）。断言内容：① 本次已落盘 `.selftest-backup` 兜底备份；② 备份内容为合法 JSON 且含 `skin`/`petSize`（否则还原会写坏用户文件）；③ 若启动了残留还原，本次基线不得是测试值（`grayblue`/`large`）。完整强杀→重启还原链路另由 `tools/dev/check-selftest-restore.py` 验证（强杀后必须有备份、再次运行必须完全还原含时间戳、备份清理）。负向验证：把 `restoreFromLeftoverBackup()` 的调用改为 `false` → 用户设置不回滚，脚本报"未恢复到原值" |
| E18 子窗口可拖动（设置页/对话页） | T-222 / 用户实测"拖不动" | **"调用返回 true 但窗口不动"的照妖镜**。设置页/对话页是 `FramelessWindowHint`（`WS_POPUP`），没有可拖动非客户区，Qt 的 `startSystemMove()` 在 Windows 上被实现为 `PostMessage(WM_SYSCOMMAND, SC_DRAGMOVE)`，依赖非客户区 → **静默失败**（返回 true、窗口纹丝不动）。<br>**验证方式不是"看代码有没有调用 `startSystemMove`"**，而是注入假光标（与 E10 同一手法）走 `WindowDragHelper` 的 begin/moveStep/end 真实路径，断言窗口位置发生**预期位移**。四项子断言：① **起手不拖**（`begin()` 后未达阈值前 `isDragging()` 为假）；② **位移跟手**（光标移 (80,60) → 窗口恰移 (80,60)）；③ **松手复位**（`end()` 后 `isDragging()` 为假）；④ **阈值防抖**（位移 1px < `kDragThresholdPx` 时窗口不动，即"点关闭按钮"不会引起抖动）。<br>**踩过的坑**：②的第二次调用前必须把假光标**归位到基准**，否则会拿上一次的终点当起点，断言误判（已修）。<br>负向验证：把 `moveStep()` 里的 `setPosition` 删掉 → ② FAIL |
| E19 飞书连接器 | REQ-232 验收 1~6 / T-232 | **"连不上与没数据必须能区分"的照妖镜**。用假后端（`IFeishuBackend` 注入）构造场景，避免断言随本机授权状态漂移。断言内容：① **状态机**——初始 `Disconnected` → `connect()` 后 `Connected` → `disconnect()` 后必须回 `Disconnected`（断言 `state()` 真实返回值，不是信号发没发）；② **未连接拒查询**——`Disconnected` 下 `query()` 必须返回 false 且错误文案含"连接"（**不能返回空结果冒充"那天没打卡"**）；③ **能力表**——`capabilities()` 含 `attendance`，且该能力有显示名与所需 scope；④ **未知能力**——即使已连接，`query("not_exist")` 也必须明确报"不支持"；⑤ **权限错误分类**——飞书 `99991672`/`missing_scope` 必须转成"缺少 X 权限"并附可复制的授权命令；⑥ **连接失败态**——`probe` 失败时转 `Error` 且保留中文原因。负向验证：把 `query()` 里的状态判断删掉 → ② 变成返回 true FAIL；把 `capabilities()` 改成返回空 → ③ FAIL |
| E20 对话入口 | REQ-232 验收 7~8 / T-234 | **"根本没调接口却像查过了"的照妖镜**。① **意图命中**——"查我这周的打卡"、"我这个月工时多少"都必须命中 `attendance`（工时本质是查打卡，产品不提供口径）；"今天天气怎么样"必须**不命中**（不能把普通聊天误判成查数据）；② **未连接引导**——断开后 `runIntent("attendance", …)` 必须返回 false 且原因含"连接"字样，让用户知道该去连而不是以为没有记录。**只断言"回复里有字"是无效的**——那样即使根本不调接口也能过。 |
| E21 飞书状态询问 | T-243 / 用户报告 | **"模型编造自己没这个能力"的照妖镜**。用户实测：设置页显示飞书已连接，对话里问"飞书连接成功了吗"却回"我本身不支持接入飞书，你可以打开飞书 App 去打卡"。根因不是程序说错，而是**这类问法不含"考勤/待办/日历"关键词 → 意图匹配为空 → bridge 不触发 → 问题被当普通聊天丢给模型**，模型不知道DeskMate有飞书能力，就按通用知识编了一句。断言三项：① **认得出**——"飞书连接成功了吗 / 飞书连上了吗 / 飞书能连上吗 / 飞书授权了吗"都必须识别为状态询问（**每条都含「飞书」归属词**，见下）；② **不误判**——"今天天气怎么样 / 你好 / 帮我写个函数"不能被当成状态询问（否则每句话都去查状态）；③ **答得实**——`describeStatus()` 必须给出实质内容且指向可操作位置（设置页 / 已连接 / 授权），不能是空话；④ **通用词不触发**（D-56 / T-275 新增）——"连接 / 连接好了吗 / 我要连接一下网络"不得识别为飞书状态询问，"我今天的任务好多 / 这个安排挺好"必须返回空意图。<br>**为什么补第 ④ 项**：用户原话「我说连接这个词语，其实跟飞书没有任何关系，它自动就跟飞书关联在一起了」。根因是判据写成 `if (!mentionsFeishu && !mentionsConnect) return false;`——`&&` 的语义是"提到一个就放行"，而状态词表里又有「连接」，于是"连接"一词自相命中直接返回 true。**原来第 ① 项里的"连接好了吗"恰好就是被用户点名的错误行为**，已从正例移到第 ④ 项反例组。<br>**负向验证 2 组**：判据改回 `&&` → `通用词不触发=0` FAIL；把「任务」加回关键词表 → 同样 FAIL。 |
| E22 考勤请求参数 | T-248 / 用户报告 `99992402` | **"参数写错只会报一句看不懂的英文"的照妖镜**。用户实测报 `飞书返回错误：Invalid request param.（错误码 99992402）`，设置页却显示已连接。真实原因有三层，缺一层下次照样复发：<br>① **`employee_type` 用了 `open_id`**——该接口只收 `employee_id` / `employee_no`。飞书 `field_violations` 原文写得很清楚：`employee_type is optional, options: [employee_id,employee_no]`。`open_id` 在本产品其他接口到处都用，唯独这个接口不收，所以"复用同一个 ID"这个直觉是错的。<br>② **`user_ids` 塞了 `[open_id]`**——即使类型改对，拿 `ou_` 开头的东西当工号也查不到人。正解是传**空数组**＝查当前授权用户自己，顺带绕开"要取哪个 ID"这个结构性难题（`user_id`/`employee_no` 在 `user_info` 里都是需要额外字段权限才返回的敏感字段）。<br>③ **身份必须是 `user_access_token`**——文档请求头写的是 `tenant_access_token`，照抄会得到 `99991672`：应用身份要另在后台开通 `attendance:task:readonly` 并发布版本；而用户身份在授权时就已经带了这个 scope，直接可用。<br>**断言方式**：用 `IHttpClient` 捕获型替身 + 真实 `FeishuOAuthBackend`，断言 URL 含 `employee_type=employee_no`、不含 `employee_type=open_id`、body 的 `user_ids` 是空数组、body 里不出现 `ou_` 前缀、日期转成 `yyyyMMdd` 整数。**用假后端测不出来**——要验的正是"URL 与 body 怎么拼"，假后端根本走不到那段代码。负向验证：把 `employee_no` 改回 `open_id` → 三项子断言同时 FAIL。 |
| E23 正文安全富文本 | T-254 / 用户要求「消息列表支持发送链接，直接可以打开浏览器」 | **「链接能点」背后真正的风险是「不该点的也能点」**。气泡从 `PlainText` 改成 `StyledText` 后，模型输出会经过一次 HTML 解释——这是链接可点的代价，也是新的攻击面。<br>**为什么不用 `RichText`**：它是完整 HTML 子集，模型被诱导写 `<img src="file:///C:/Users/...">` 时 Qt 会真的去读那个文件，等于把本地磁盘探测能力交给模型。`StyledText` 只支持 `<a>/<b>/<i>/<u>/<br>`，不支持 `<img>`，是安全与可用之间唯一合适的档位。<br>**断言五项**：① **转义**——正文里的 `<` `>` `&` 必须变成实体，不能当标签解释（`a<b` 不能被吞掉）；② **换行**——`\n` 必须转 `<br>`。这条是**实测踩过的真回归**：改 `StyledText` 后同一条 176 字回复从 213.05px 掉到 177.95px，正好少 2 行，因为富文本排版把裸 `\n` 折叠成了空格——E14 的几何断言偶然抓到了它；③ **链接**——http(s) 变 `<a href>`，且句末标点不能被吞进链接；④ **负向：危险协议不许变链接**——`file:` / `javascript:` / `data:` 命中任一即 FAIL（这是本断言的核心）；⑤ **负向：`<img>` 注入不能穿透**。<br>**为什么放在 C++ 而不是 QML**：安全边界必须能被自动断言覆盖。QML 里的 JS 函数 C++ 自测够不着，只能靠人肉看截图——而这类问题截图根本看不出来。本轮为此把 `renderMessageBody` 从 QML 迁到 `ConversationExtension`。<br>负向验证：把 `renderMessageBody` 的转义步骤去掉 → ①②⑤ 同时 FAIL；把 URL 正则从 `https?://` 放宽成 `[a-z]+://` → ④ FAIL |
| E24 待办解析 | T-276 / D-56，用户原话「我如果模糊的说一个事情，它如果不懂可以问我，而不是自己就去做」 | **"不懂就问"必须是一等公民，不是兜底**。<br>**四类路径**：① 时间✅事由✅ → Ready，直接建；② 有动作有事由但**没时间** → NeedTime，反问"什么时候提醒你？"；③ 有时间有动作但**没事由** → NeedTitle，反问"提醒你做什么？"；④ 时间**模糊**（月底/年底/下个月）→ Ambiguous，反问确认。<br>**为什么"反问"比"猜"重要**：用户遇到过最坏的情况是模型编造"已经设好了"——用户以为办成了、到点没反应，而他不会去验证。猜错的代价是"静默失败"，反问的代价只是多一轮对话。<br>**防骚扰的第一道闸**：必须先命中动作词（提醒我/记得/别忘/叫我…）才进入解析。没有这道闸，用户聊十句会被问八次。动作词准入标准与 T-275 一致——"脱离提醒语境也极常用"的词不许放进来（反例：要/想/帮我）。<br>**断言两层**：① **纯函数层** `parseTodoIntent` 验抽槽——Ready/NeedTime/NeedTitle/Ambiguous/Ignore 各一条核心用例，并校验 `title` 与 `dueAt` 的**具体值**（"明天九点提醒我交周报"→ title=交周报、due=2026-12-15 09:00）；② **真实链路层** 经命令通道 `todo-say` → `ConversationExtension::invokeTodoBridgeForTest` → **对话里同一份** `m_todoBridge`，验"缺时间→反问且数量不变"与"补时间→真的 +1"。<br>**为什么必须验真实链路**：T-274 那次踩过——类写得完全正确、单测全过，但组合根忘了 connect，用户说"提醒我"毫无反应。自己 new 一个 lambda 去调用，验的只是"我这段代码能跑"。<br>**踩到的一个假 FAIL（值得记住）**：第一版用未连接的 `QLocalSocket` 当 `handleCommand` 的替身，`write+flush` 在未连接状态下把数据丢了，读回空 → 断言看到 `handled=false`，而**真机脚本跑同一条命令 4/4 全过**。修法：给回复加一个内存捕获出口（`replyTo`），测试入口与真实链路共用**同一条** handleCommand。**替身选错会被误读成产品缺陷**——这是最浪费时间的假 FAIL。<br>**负向验证 2 组**：① 缺时间改成"默认明天九点" → `问时间=0 反问=0 数=0→1→1` FAIL；② 去掉动作词闸门 → `闲聊=0` FAIL（"我今天好累"被误判成要建待办）。 |
| E25 功能手册 | T-277 / REQ-277 / D-58，用户原话「支持查询什么你可以在右键菜单中增加一个查看功能的入口，比如一个表格形式……但是这个表格需要进行分类……这个表格有点像用户手册，然后用户手册有支持配置，不要全部都揉在一起」 | **「分类」本身就是要解决的问题，不是排版偏好**。用户抱怨的正是「全部都揉在一起」，所以把 4 类合并成一段纵向列表不是简化、是回退——断言必须守住分类结构。<br>**六项断言**：① **分类数=4 且 id 序列恰为** reminder/web/feishu/ai——只断言「数量是 4」不够，改名也算改动，而改名会让「时间提醒」这类用户认知锚点消失；② **每条都有名字 + 说明 + 至少一条示例话术**，空示例的手册条目等于「告诉你这功能存在但不告诉你怎么说」，截图上只表现为「这行下面空着」，极易被当成排版问题放过；③ **飞书条目与 `feishuCapabilities()` 逐 id 完全一致**——这是 T-275 的直接教训：关键词表与展示清单曾是两份数据，改一份另一份不跟着变，手册就会教用户说一句程序已经删掉的词；④ **真实链路**：命令通道 `open-features` 能打开窗口、页签控件真的实例化且有非零宽度（D-35：类写得对不等于接上了，还要验 connect）；⑤ **设置页 grep 不到飞书控件**（feishuAppIdField / feishuConnectButton / feishuSaveAppButton / feishuDisconnectButton）——搬家而不是复制，两处都能改同一份凭证的话，改了一处另一处不刷新，用户会以为「没保存成功」。<br>**为什么第 ⑤ 项用源码 grep 而不是 findChild**：设置窗此刻可能还没创建，findChild 恒为空，会把「还没打开」误判成「已经删干净」——用空的搜索结果当证据，是本项目反复踩过的模式。<br>**为什么配置放在手册页而不是设置页**：用户拍板 Q1「表格和配置在同一个界面里」。设置页的职责是「我的偏好」，飞书授权是「怎么开通」——这是 D-58 划的分工。<br>⑥ **引导文字不得指向已不存在的入口**——飞书配置搬走后，`FeishuExtension`/`FeishuConnector` 里还有 7 处提示写着「请到设置页 →「飞书接入」」，而那地方已经没有飞书了。用户看到「还没授权」，照着提示去找却找不到入口，只能放弃。这条是自查发现的，**不被任何功能测试覆盖**（功能是好的，只是指引错了），而它恰恰是用户遇到问题时唯一能依靠的东西。<br>**负向验证**：把 `entriesFor("feishu")` 改成手写 3 条假数据 → 第 ③ 项 FAIL；把设置页飞书卡片复原 → 第 ⑤ 项 FAIL。 |
| E26 气泡独立成窗 | T-280 / D-57，用户原话「我觉得气泡应该是另一个单独的控件，不和宠物本体在一起，有点像 toast 提示」「猫咪大小可以再小1/3」，并附截图指出「消息提醒和宠物本身距离很远」 | **用户截图里那段空白不是间距没调好，而是「气泡与宠物同窗」这个结构逼出来的**。改之前窗口 260×280：宠物只占顶部 110×110，下面 170px 是**按最高气泡（引导气泡）预留的常驻透明区**，气泡垂直居中于其中。只要还同窗，无论怎么调 anchors，那段空隙都消不掉——因为窗口高度必须容得下最高的气泡，宠物就只能贴在顶部。<br>**所以断言不能写「看起来挺近」**（那是主观的、也无法回归），必须写结构：<br>① **宠物窗是正方形**（85×85 = 73 + 四周各 6px 余量）——宽度等于高度，证明窗口不再被气泡宽度撑成宽扁形；数值写死 85 而不是 `>0`，这样「有人把 petSize 改回 110」会立刻 FAIL；<br>② **气泡是另一个顶层窗口**——`statusJson.bubble.hwnd` 非 0 且 ≠ 宠物窗 hwnd。这条是核心：它防的是「把气泡挪回宠物窗」这种看起来也能调好的回退；<br>③ **气泡不遮挡宠物**（`overlapsPet == false`）——验收原文要求，它同时保证宠物点击区没被挡住；<br>④ **间距 ≤ 12px**（实测 `gapToPet = 5`，= 4px 间隙 + 尾巴凸出的视觉重叠）——这条正对用户报的「离得太远」，是**可以用数字验证的那一半**。<br>**③④ 必须让气泡真的显示出来才有意义**：selftest 此刻通常无任务无提醒，直接读会得到「窗口 0×0、跳过」——那就成了永远不运行的断言。所以断言里临时建一条 `+300ms` 的待办，等提醒气泡真的炸出来、验完再撤掉。走真实链路（`todo-add` 命令通道）而不是伪造属性：位置是「提醒出现 → QML 撑开窗口 → C++ 收到 widthChanged → 重摆」这条链的产物，伪造属性根本走不到。<br>**负向验证**：把气泡挪回 `Main.qml`（恢复同窗）→ ①②同时 FAIL（窗口变非正方形、bubble.hwnd 为 0）；把 `kBubbleGap` 改成 40 → ④ FAIL（gap=40 > 12）。 |
| E27 提醒完成 | T-281 / D-58，用户原话「这种代办提醒的UI很难看，有没有其他什么交互」，选方案 A + C | **防的是「假按钮」**：卡片上画了「完成」，点下去只把气泡收了，待办还躺在列表里——用户以为处理完了，实际没有，这比没有按钮更糟。所以判据不是「按钮存在」也不是「气泡消失」（后者 dismissReminder 也能做到），而是**待办真的从 listJson 里消失了**。<br>① **完成 → 数据真被处理**：造探针待办 → 等气泡出现 → 确认探针在列表里 → 调 completeReminder() → 该 id 不在 listJson 且气泡已收；<br>② **稍后 → 数据不动**：同样造探针 → 调 dismissReminder() → 待办**仍在** listJson 里。这条保证「稍后」确实是「稍后」而不是「变相删除」——否则两个按钮行为相同，做两个就没有意义。<br>**写时踩到的坑**：第一版把 remove(idB) 写在 e27b 求值之前，于是 inList(idB) 读到的永远是「刚被删掉」的状态，恒为 false——却仍判 PASS，因为判据与清场互相掩盖。这类「读在清场之后」的顺序错误不会变红，只会让断言变成**永远绿的空断言**。 |
| E28 右键菜单独立成窗 | T-282 / D-60，用户原话「右键菜单没办法一个页面展示完全，另外，弹出菜单时，把宠物遮挡了，以后这种弹窗能不能做成独立窗口啊……不要遮挡或者公用一个区域」 | **和 E26 是同一个病，只是换了个控件**。改之前菜单是 `Menu`（本质 `Popup`），它的可用空间被**父窗口**夹死——宠物窗只有 85×85，5 项菜单（约 168×157）装不下，于是被系统裁成 2 项、剩下的看不见。**挪 x/y 是无效的**：尺寸上限由父窗决定，不是位置问题。所以断言不能写「菜单看起来完整」，要写结构：<br>① **是独立顶层窗口**——`menu.hwnd` 非 0 且 ≠ 宠物窗 hwnd。这条防的是「把菜单塞回宠物窗再调大小」这种看起来也能显示全的回退（宠物窗 85×85 本身就装不下）；<br>② **项数完整**——`itemCount` 等于 PetMenu.qml 里实际的 `MenuRow` 数（当前 4 项 + 1 条分隔线），证明没被裁；<br>③ **不遮挡宠物**——`overlapsPet == false`，验收原文要求。这条必须与 ② 同时成立才有意义：只判「不重叠」会让菜单跑到屏幕外，只判「在屏内」就会压住宠物（用户投诉的正是这个）；<br>④ **完整在可用区内**——`insideScreen == true`，即窗口矩形四边都在 QScreen.availableGeometry 内（**可用区**而非整屏：压到任务栏或屏幕边缘外同样算看不见）。<br>**T-283 补两项（用户实测报的两个交互缺陷）**：⑤ **启动时不得自动弹出**——用户原话「我软件一打开，右键菜单就弹出来了，这个不行，需要我点击才弹出」。根因是 `SystemIntegrationWin::hideFromTaskbar()` 里为了刷新任务栏而写死的 hide→show 一轮：其中 `ShowWindow(hwnd, SW_SHOW)` **无条件执行**，把菜单窗先显示出来；紧接着 `QWindow::setVisible(false)` 因为 Qt 内部记录的 visible 仍是 false，被判成「没变化」直接返回，原生窗口就留在屏幕上。修法两层：① `attachMenuWindow` 里把 `setVisible(false)` 提到 `hideFromTaskbar` 之前；② `hideFromTaskbar` 先用 `IsWindowVisible` 记住原可见性，只在原本可见时才 `SW_SHOW`。**判据取的是「打开菜单之前」的快照**——放到「确保关着」那行之后取，会永远读到 false，成为永远绿的空断言。<br>⑥ **点别处必须收起**——用户原话「菜单不要常驻，比如我点击其他地方你就消失就好」。原来只有 QML 的 `onActiveChanged`（失焦即关），它漏掉点桌面空白、点宠物本体、点另一个同样置顶的无边框窗口——这些都不一定触发焦点转移。改为 `PetEngine::eventFilter` 在应用级监听 `MouseButtonPress`，判据是**按下的全局坐标是否落在菜单矩形外**（几何事实比焦点可靠）。三个细节：只对 Press 反应（对 Release 反应会把「点菜单项」误判成「点别处」，菜单项还没执行就被收）、**不 return true**（点击该给谁还得给谁，我们只顺带关菜单）、判据里投递的是真实合成事件而不是直接调 `dismissMenuWindow()`（后者只验「函数能关窗」，验不到坐标判定这层最容易写错的地方）。<br>**②③④⑥ 需要菜单真的弹出来**：selftest 此刻菜单是关着的，直接读会得到「可见=0、尺寸 0×0、跳过」——又一个永远不运行的空断言。所以断言内走真实链路（`open-menu` 命令通道 → `toggleMenuWindow()` → QML 撑开窗口 → `heightChanged` → C++ 重摆）。走真实链路还顺带覆盖了「QML 加载失败只会降级成告警、界面上完全看不出来」这个坑——T-282 就踩过：`Window` 没有 `implicitHeight`，加载失败后 `m_menuWindow` 为 null，菜单根本不弹。 |

> **为什么不用鼠标自动化验证拖动**：本机自动化会话**投递不了鼠标拖拽**（用完全相同的
> SendInput 逻辑拖记事本，位移同样为 0——已实测确认），据此判定会产生假 FAIL。
> 改为进程内注入假光标，验证的是"窗口位置是否真被改变"这条真实路径，
> 比模拟鼠标更可靠，也不受会话隔离影响。

> 退出码非 0（如 `0xC0000374` 堆损坏 / `0xC0000005` 访问冲突）说明析构顺序有问题，**不得视为通过**。
> 2026-12-09 曾因扩展析构访问已销毁总线导致该问题，已修复（见 [DELIVERY.md](DELIVERY.md) 变更记录）。

### 2b. 退出崩溃定位方法（仅在自检退出码非 0 时使用）

```powershell
# 用 Debug 构建复现（Debug CRT 会把堆损坏提前暴露为访问冲突，栈更接近根因）
cmake -S . -B build-debug -G Ninja -DCMAKE_MAKE_PROGRAM="F:\Qt\Tools\Ninja\ninja.exe" -DCMAKE_PREFIX_PATH="F:\Qt\5.15.2\msvc2019_64" -DCMAKE_BUILD_TYPE=Debug
cmake --build build-debug
& "D:\Windows Kits\10\Debuggers\x64\cdb.exe" -o -G -g -c "sxe av; g; .echo ===CRASH===; .ecxr; k 30; q" build-debug\bin\DeskMate.exe --selftest
```

读取 `===CRASH===` 之后的调用栈：崩溃帧落在哪个类的析构函数中，即说明该对象在析构时访问了已销毁的依赖。

### 3. 形象快照

```powershell
.\DeskMate.exe --snapshot out.png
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
.\DeskMate.exe --snapshot bubble.png
.\tools\test\mock-progress.exe --clear
```

**通过标准**：bubble.png 中宠物下方出现气泡，含"验证任务"文字和约 60% 的进度环。

### 5. E2E 黑盒测试（外部驱动，覆盖输入注入/全屏/性能）

```powershell
# 需在普通 PowerShell 中运行（开发沙箱禁止后台启动 GUI 进程 + 外部注入）
python tools/test/e2e_test.py                  # 全部用例，约 30 秒
python tools/test/e2e_test.py --only B3,C1,C2  # 子集
```

覆盖：B3 真实拖动+持久化、C1 点击互动、C2 右键菜单（EnumWindows 计数）、G3 单实例、H1/H2/H3 性能、C3 退出码、I4 凭据跨进程持久化、I5 待办跨进程持久化。（C5 全屏隐藏已随 T-279 删除）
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
| `conv-status` | `{"ok":true,"present":bool,"configured":bool,"panelRequestCount":int,"busy":bool,"streamingText":"...","lastError":"...","messageCount":int,"baseUrl":"...","model":"...","apiKeySet":bool,"fallbackActive":bool,"fallbackModel":"...","usingDefault":bool,"customEnabled":bool,"customReady":bool,"customDirty":bool}`（对话扩展诊断；`present:false` 表示扩展未注册；`usingDefault:true` 表示当前走内置免费通道；`customEnabled` 为"使用自定义接口"开关，`customReady` 为自定义配置是否完整，`customDirty` 为是否已导入但尚未保存） |
| `conv-send <text>` | `{"ok":bool}`（经对话扩展发送消息；false = 未配置/正忙/空文本。配合 `conv-status` 轮询可自动化验证真实 LLM 交互） |
| `conv-fallback <baseUrl> \| <model> \| <key>` | `{"ok":bool}`（写入备用通道配置到凭据管理器；主 key 额度用尽时自动切换备用通道重试） |
| `conv-inject <role> \| <content>` | `{"ok":true,"before":int}`（测试专用：不经网络直接注入一条消息并打开对话面板；`before` 为注入前的消息数。E14 用它制造气泡渲染现场） |
| `conv-truncate <n>` | `{"ok":true}`（测试专用：把对话历史截断到前 n 条，用于恢复 `conv-inject` 之后的现场） |
| `conv-custom <0\|1>` | `{"ok":true,"customEnabled":bool,"usingDefault":bool}`（打开/关闭"使用自定义接口"开关；`0`=关、其他=开） |
| `conv-import <path>` | `{"ok":bool,"customDirty":bool,"importError":"..."}`（从指定路径的配置文件导入自定义接口；只读取不启用，`ok=false` 时 `importError` 为中文原因） |
| `conv-save` | `{"ok":true,"customDirty":bool,"customReady":bool}`（等价设置页"保存"按钮：把已导入的配置与密钥落盘；未导入时 `customReady` 反映凭据管理器里的真实情况） |
| `open-settings` | `{"ok":true}`（打开设置窗口；自动化截图用，省去模拟右键菜单） |
| `open-chat` | `{"ok":bool,"panelRequestCount":int}`（打开对话面板；等价右键菜单"打开对话"。T-213 之后单击宠物不再弹面板，自动化改走这条入口） |
| `conv-fallback-switch <0\|1>` | `{"ok":true,"fallbackEnabled":bool,"fallbackReady":bool}`（备用通道开关；`0`=关、其他=开。默认关闭，未开启时额度用尽不会自动切换） |

管道名：`\\.\pipe\DeskMate-pet3d`。请求/响应均为单行，`\n` 结尾。

> 命令中的 ` \| ` 在 Markdown 表格内为转义写法，实际发送时就是一个竖线 `|`。

---

## 二、人工测试用例（按 DELIVERY.md 对照）

### T1 拖动与位置记忆（对应 B3/B4）

| 步骤 | 操作 | 预期 |
|------|------|------|
| 1 | 启动程序，左键按住宠物拖到屏幕另一位置 | 宠物**紧跟鼠标**移动，无滞后、无拖尾（T-906 修复后位移按屏幕坐标计算） |
| 2 | 松开鼠标 | 宠物停留在新位置 |
| 3 | 右键→退出 DeskMate，再重新启动 | 宠物出现在步骤 2 的位置 |

### T2 右键菜单（对应 C2/C3）

| 步骤 | 操作 | 预期 |
|------|------|------|
| 1 | 右键宠物 | 弹出 4 项菜单：**打开对话 / 查看功能 / 打开设置 / 退出 DeskMate**（T-213 去掉"切换大小"，设置页已有；"勿扰模式"已按用户要求移除，T-910；T-277 新增"查看功能"= 功能手册入口，D-58） |
| 2 | 单击宠物本身 | **不**弹对话卡片（T-213 起避免误触）；要聊天请走菜单"打开对话" |
| 3 | 点击"打开对话" | 弹出对话卡片 |
| 4 | 点击"查看功能" | 打开**功能手册页**（独立窗口，与设置平级）：顶部 4 个分类页签（时间提醒 3 / 网络查询 4 / 飞书办公 3 / 对话 AI 1），默认停在"时间提醒"；表格列出功能名 + 说明 + 「你可以这么说」示例话术。切到"飞书办公"时下方出现**开通飞书**配置区（凭证、重定向地址、连接/断开）。设置页里**没有**飞书区块 |
| 5 | 点击"退出 DeskMate" | 程序完全退出，任务管理器无 DeskMate.exe |

### T3 点击互动与待机小动作（对应 C1 / E3，T-908/T-909 用户验收）

| 步骤 | 操作 | 预期 |
|------|------|------|
| 1 | 左键单击宠物 | 宠物明显弹跳 3 下（约 30px），耳朵抖动 |
| 2 | 立刻再点一次 | **再次弹跳**——连点连跳，不会"点一次就不动"（T-908） |
| 3 | 不碰宠物，静置观察 10 秒 | 能看到眨眼（眼睛闭成一条线再睁开，3~5 秒一次）、尾巴持续左右摇摆、偶尔耳朵抖一下（T-909） |

### ~~T4 全屏隐藏~~（对应 C5，已移除）

**已删除**（T-279，用户 2026-12-14）：「行为上面，只需要支持开机自启和任务完成系统通知」。整条链路（设置开关 → 设置项 → PetEngine 响应 → 平台层全屏检测器）与 e2e 用例 C5 一并移除，无可手工验证的对象。编号 T4 留空不复用，避免牵连其他文档对 T 编号的引用。

### T5 开机自启（对应 B5）

| 步骤 | 操作 | 预期 |
|------|------|------|
| 1 | 打开设置，勾选"开机自启" | 注册表 `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` 出现 `DeskMate` 值 |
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
| 2 | 启动程序 | 宠物下方显示"你好，我是DeskMate…"引导气泡 |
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
