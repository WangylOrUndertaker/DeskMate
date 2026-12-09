# 灵宠（Spirit Pet）测试建议

> 配合《DELIVERY.md》使用：DELIVERY.md 定义"交付标准"，本文档定义"怎么测"。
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

> 退出码非 0（如 `0xC0000374` 堆损坏 / `0xC0000005` 访问冲突）说明析构顺序有问题，**不得视为通过**。
> 2026-12-09 曾因扩展析构访问已销毁总线导致该问题，已修复（见 DELIVERY.md 变更记录）。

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

**通过标准**：生成 160×160 PNG，橘猫完整（耳/眼/鼻/胡须/围巾/尾巴），背景透明，**退出码 0**。

### 4. 任务数据链路

```powershell
.\tools\mock-progress.exe "验证任务" 60 running
.\SpiritPet.exe --snapshot bubble.png
.\tools\mock-progress.exe --clear
```

**通过标准**：bubble.png 中宠物下方出现气泡，含"验证任务"文字和约 60% 的进度环。

---

## 二、人工测试用例（按 DELIVERY.md 对照）

### T1 拖动与位置记忆（对应 B3/B4）

| 步骤 | 操作 | 预期 |
|------|------|------|
| 1 | 启动程序，左键按住宠物拖到屏幕另一位置 | 宠物跟随鼠标移动 |
| 2 | 松开鼠标 | 宠物停留在新位置 |
| 3 | 右键→退出灵宠，再重新启动 | 宠物出现在步骤 2 的位置 |

### T2 右键菜单（对应 C2/C3/C4）

| 步骤 | 操作 | 预期 |
|------|------|------|
| 1 | 右键宠物 | 弹出 4 项菜单：打开设置/切换大小/勿扰模式/退出灵宠 |
| 2 | 点击"切换大小" | 宠物在小/中/大间循环变化 |
| 3 | 点击"勿扰模式" | 菜单项显示勾选；鼠标可穿过宠物点到桌面图标 |
| 4 | 再次点击"勿扰模式" | 恢复正常，可再次拖动 |
| 5 | 点击"退出灵宠" | 程序完全退出，任务管理器无 SpiritPet.exe |

### T3 点击互动（对应 C1）

| 步骤 | 操作 | 预期 |
|------|------|------|
| 1 | 左键单击宠物 | 宠物播放 Happy 动画（短暂欢快动作） |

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
