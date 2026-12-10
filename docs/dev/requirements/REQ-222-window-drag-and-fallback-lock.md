# REQ-222 子窗口拖动 / 备用通道默认禁用 / 测试分级收紧

- **需求单编号**：REQ-222
- **关联任务**：T-222（子窗口拖动）、T-223（备用通道默认禁用）、T-224（测试分级收紧与全量同步）
- **来源指令**：D-25
- **提出人**：用户
- **提出时间**：2026-12-10
- **优先级**：P0（前两项为用户直接反馈的可用性/正确性问题）

## 一、原始诉求（用户原话）

> 第一个是另外窗体需要支持拖动，这个是必须的，不光是设置窗口还是聊天窗口。
> 第二个是我们默认使用的是免费模型，所以设置页面的备用按钮应该是禁用状态啊，现在默认就是启用
> 第三个，大中小切换和皮肤切换这个功能我觉得不需要重复测试了，如果后期遇到问题我再让你测试
> 第四个所有修改，文档啊，用例啊，github啊，md文件啊，都需要同步更新，所有内容都需要最新，安装包，文档，代码，所有东西。然后不需要的东西也清理干净。

## 二、问题定位

### 1. 子窗口拖不动（T-222）

设置页与对话页在 T-218 已去掉系统标题栏（`FramelessWindowHint`），当时用 QML 的
`Window.startSystemMove()` 补拖动。**代码存在、`plugins.qmltypes` 里也有该方法、
调用不报错，但用户实测拖不动。**

根因（读 Qt 源码确认）：Windows 平台实现是

```cpp
bool QWindowsWindow::startSystemMove() {
    ReleaseCapture();
    PostMessage(m_data.hwnd, WM_SYSCOMMAND, 0xF012 /*SC_DRAGMOVE*/, 0);
    return true;
}
```

`SC_DRAGMOVE` 是"拖动窗口非客户区（标题栏）"的系统命令，依赖窗口具备可拖动的非客户区。
`FramelessWindowHint` 的窗口样式是 `WS_POPUP`，根本没有非客户区，该消息落到窗口上
什么也不做——**返回 true 但窗口不动，属于静默失败**。

> 这是"看代码看不出来"的典型：接口存在、类型声明存在、调用成功，效果为零。

### 2. 备用通道默认启用（T-223）

用户实测：默认（走内置免费通道）情况下，设置页的"启用备用通道"开关处于**打开**状态。

两层问题：

- `ConversationExtension` 的 `m_fallbackEnabled` 默认值确实是 `false`，但**历史配置里被写成
  true 过**（E16 早期版本会 `setFallbackEnabled(true)` 后还原，若中途被强杀就留在 true），
  `load()` 原样读回，于是界面显示启用。
- 更本质的是语义错误：备用通道的用途是"**自定义接口**额度用尽时切到备用计费接口"。
  走内置免费通道时根本不存在"额度用尽"，此时允许开启这个开关等于**替用户开一条计费通道**。
  所以正确行为不是"默认关、让用户自己关"，而是**不可用即禁用**。

### 3. 重复测试成本（T-224）

用户判定：大中小与皮肤切换已稳定，不必每次重复验证；出问题再单独测。

## 三、实现方案

### T-222：C++ 拖动助手

新增 `platform/WindowDragHelper.{h,cpp}`：

- 按下时记录「窗口位置 + 全局光标位置」；移动时用 `QCursor::pos()` 计算位移
  ——**不用 MouseArea 局部坐标**，因为窗口自身在动，局部坐标会跟着跳；全局光标与窗口位置无关。
  这套算法与宠物本体拖动（`PetEngine::beginDrag/moveDrag`）一致，已被 E10 验证。
- 位移低于 `kDragThresholdPx(3)` 不移动，避免点关闭按钮时窗口抖动。
- `clampToScreen()` 保证至少 `kMinVisiblePx(60)` 留在屏幕内，防"拖出去找不回来"。
- 光标位置经 `setCursorPositionProvider()` 注入 → **selftest 可喂假坐标做真实断言**（E18）。

QML 侧（两个窗口）：

- 拖动热区从"标题文字的字形区域"扩大到**整块页头/标题行**。
- 关键补丁：设置页的拖动区在 `ScrollView` 内，`Flickable` 默认会把按下+移动当滚动手势
  **偷走** → 必须 `preventStealing: true`，否则收不到 `onPositionChanged`，表现依旧是"拖不动"。

### T-223：备用通道准入

`ConversationExtension` 新增：

```cpp
bool fallbackAvailable() const { return m_customEnabled && customReady(); }
bool canUseFallback()    const { return fallbackAvailable() && m_fallbackEnabled && fallbackReady(); }
```

- `setFallbackEnabled(true)` 在不可用时**直接拒绝**（C++ 侧拦截，不只依赖 QML 的 `enabled`）。
- `load()` 增加迁移：读到的开关状态若与 `fallbackAvailable()` 不一致，归零。
- QML：开关 `enabled: conversation.fallbackAvailable`，提示文案区分
  「免费通道下锁定」与「已启用自定义接口但备用开关没开」。

### T-224：分级收紧与全量同步

- `--skip-heavy`（exe）/ `-SkipHeavy`（selftest.ps1）：跳过 E11 的皮肤/尺寸切换段。
  **日志如实标注"已跳过"，不假装通过。**
- 全量模式仍跑全部（提交前 / 每天一次）。

## 四、验收标准

| 项 | 判定方式 | 自动化 |
|---|---|---|
| 设置页可拖动 | E18：注入假光标，位移 (80,60) → 窗口位移必须 (80,60) | 🤖 |
| 对话页可拖动 | E18 同上 | 🤖 |
| 点按钮不抖动 | E18：位移 1px < 阈值时窗口不动 | 🤖 |
| 免费通道下备用开关禁用 | E16：`fallbackAvailable()==false` 且强行 `setFallbackEnabled(true)` 被拒 | 🤖 |
| 切换后仍可正常开启 | E16：启用自定义接口后 `fallbackAvailable()==true` 且能打开 | 🤖 |
| 用户配置不被测试污染 | E17 + `check-selftest-restore.py` | 🤖 |
| 文档/用例/GitHub/安装包同步 | `check-doc-sync.py` + `gen-html-docs.py --check` + 手工核对远端 | 🤖 + 手工 |

## 五、风险与说明

1. **自动化的边界**：本机自动化会话**投递不了鼠标拖拽**（用相同 SendInput 逻辑拖记事本，
   位移同为 0，已实测）。因此拖动改为"进程内注入假光标 + 断言窗口位置真被改变"，
   验证的是真实判定路径，但**不覆盖"真实鼠标按下能否命中断层"**——这一点仍需用户真机确认。
2. **缩放未改**：`startSystemResize` 与 `startSystemMove` 同源（`WM_SYSCOMMAND`/`SC_SIZE`），
   理论上同样对 WS_POPUP 无效。本轮只按用户要求解决"拖动"，缩放保持原状并在文档中标注。
3. **降级测试不等于放弃测试**：`-SkipHeavy` 只跳过用户明确判定稳定的皮肤/尺寸切换，
   断言代码完整保留，随时可全量跑。

## 六、遗留决策（交用户拍板）

1. 备用通道是否**完全移除**（若产品定位只提供免费通道 + 自定义接口，备用通道就是多余功能）。
2. 子窗口缩放是否要一并修（`startSystemResize` 同源问题）。
3. UI 视觉（按钮样式、间距、配色）仍按 D-24 边界外发，本轮未改任何纯视觉项。
