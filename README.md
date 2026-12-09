# 灵宠（Spirit Pet）

> 一个 Windows 桌面 3D 宠物，悬浮在桌面上陪你工作——展示 WorkBuddy 任务进度、有情绪、可互动。
> 基于 Qt 5.15.2 + Qt Quick 3D，QML 仅做视图层，业务逻辑全部在 C++。

![灵宠预览](preview-final.png)

## 它能做什么

- **桌面悬浮**：透明窗口、始终置顶、任务栏无图标，可拖动到任意位置并记住位置
- **3D 橘猫**：程序化几何构建的橘猫（尖耳、红围巾、奶白肚皮、上翘尾巴），支持 3 种皮肤（橘猫/英短灰蓝/樱粉）和 3 档大小
- **情绪系统**：双层状态机——基础层（空闲/工作中/困倦/入睡）+ 叠加层（被拖拽/困惑/庆祝/开心），叠加层有优先级仲裁
- **八种动画**：呼吸、敲键盘、打哈欠、蜷缩入睡、被拖拽、庆祝、开心、困惑，由情绪状态自动驱动
- **任务联动**：读取 WorkBuddy 任务进度文件，气泡显示任务名+进度环；任务完成弹系统通知并触发庆祝动画
- **设置面板**：换肤、尺寸、全屏自动隐藏、任务通知、陪伴行为、开机自启，全部即点即生效且重启不丢失
- **首启引导**：第一次运行时介绍自己
- **单实例**：重复启动时激活已有实例
- **开机自启**：写入当前用户注册表（无需管理员权限）

## 快速开始

### 环境要求

| 组件 | 版本 |
|------|------|
| Qt | 5.15.2（msvc2019_64 预编译包） |
| 编译器 | MSVC 2019（VS 16.11，工具集 v142） |
| Windows SDK | 10.0.19041.0 或 10.0.22621.0 |
| CMake | ≥ 3.21 |

### 构建（命令行 Ninja）

```powershell
# 1. 配置（Qt 安装在 F:\Qt\5.15.2\msvc2019_64 时）
cmake -S . -B build-ninja -G Ninja `
  -DCMAKE_PREFIX_PATH="F:\Qt\5.15.2\msvc2019_64" `
  -DCMAKE_CXX_COMPILER="cl.exe"

# 2. 编译（需要 MSVC 环境；PowerShell 中手动设置 INCLUDE/LIB/PATH，
#    或在 "x64 Native Tools Command Prompt for VS 2019" 中执行）
cmake --build build-ninja

# 3. 部署 Qt 运行时
F:\Qt\5.15.2\msvc2019_64\bin\windeployqt.exe build-ninja\bin\lingchong.exe `
  --qmldir qml --no-translations

# 4. 运行
build-ninja\bin\lingchong.exe
```

### 构建（Visual Studio 2019）

```powershell
# 生成 sln（注意：若环境变量中存在 http_proxy/HTTP_PROXY 等代理变量，
# 需先全部移除，否则 MSBuild 报 MSB6001）
cmake -S . -B build-vs -G "Visual Studio 16 2019" -A x64 `
  -DCMAKE_PREFIX_PATH="F:\Qt\5.15.2\msvc2019_64"
```

打开 `build-vs\lingchong.sln`，F5 即可断点调试（业务逻辑全在 C++，可直接断点）。

### 运行时依赖

程序运行依赖 Qt DLL。用 `windeployqt` 部署（见上文步骤 3），或将 Qt 的 bin 目录加入 PATH。

## 开发者自检工具

程序内置两个自检模式，**改动后请先跑自检再交付**：

```powershell
# 交互自检：自动执行"打开设置→换肤→改大小→关闭设置→退出"并输出日志
.\lingchong.exe --selftest

# 形象快照：启动 1.5 秒后截图保存并退出
.\lingchong.exe --snapshot out.png

# 模拟 WorkBuddy 任务进度（供气泡联调）
.\bin\tools\mock-progress.exe "任务名" 45 running   # 写入 45% 进行中任务
.\bin\tools\mock-progress.exe --clear                # 清空（模拟全部完成）
```

自检通过标准见 [TESTING.md](TESTING.md)。

## 架构

```
┌─────────────────────────────────────────────────┐
│ QML 视图层（qml/）                               │
│  Main / PetView / ProgressBubble / SettingsPanel │
│  仅布局与展示，零业务逻辑                         │
└────────────────────┬────────────────────────────┘
                     │ context property 注入
┌────────────────────▼────────────────────────────┐
│ 内核（core/）                                     │
│  PetApplication  组合根：创建并连线所有对象        │
│  PetEngine       粘合层：状态机+动画+总线+窗口行为  │
│  EmotionStateMachine  双层情绪状态机              │
│  SettingsStore   设置持久化（JSON）               │
│  CapabilityBus   能力总线（任务源注册/分发）       │
│  ExtensionManager 扩展管理（注册即接入）           │
│  SystemIntegrationWin 置顶/穿透/任务栏隐藏        │
│  FullscreenDetector 全屏检测                     │
│  SingleInstanceGuard 单实例守护                   │
│  AutoStart       开机自启（注册表）               │
└────────────────────┬────────────────────────────┘
                     │ IFeature 接口
┌────────────────────▼────────────────────────────┐
│ 扩展层（features/）                               │
│  pet/          PetModel（皮肤配色）+ 动画控制器    │
│  workbuddy/    任务联动：进度文件+DB快照+IPC       │
└─────────────────────────────────────────────────┘
```

**关键设计约束**：

1. **内核零 WorkBuddy 依赖**：`core/` 不 include 任何 `features/workbuddy/` 头文件。任务数据一律经 `CapabilityBus` 获取。删除 workbuddy 模块后本体照常运行。
2. **QML 仅视图层**：所有业务逻辑（状态机、设置、任务解析）都在 C++，QML 只做布局和属性绑定，便于断点调试。
3. **扩展注册即接入**：新功能实现 `IFeature` 接口，在 `PetApplication::setupExtensions()` 注册一行即接入。

## 目录结构

```
├── app/main.cpp             # 入口：注入 context property、响应设置/退出信号、自检模式
├── core/                    # 内核：生命周期/情绪/设置/总线/扩展管理（零业务依赖）
│   ├── PetApplication       # 组合根
│   ├── PetEngine            # 粘合层
│   ├── EmotionStateMachine  # 双层情绪状态机
│   ├── SettingsStore        # 设置持久化
│   ├── CapabilityBus        # 能力总线
│   └── ExtensionManager     # 扩展管理
├── platform/                # 平台层：Windows 系统集成
│   ├── SystemIntegrationWin # 置顶/穿透/任务栏隐藏
│   ├── FullscreenDetector   # 全屏检测
│   ├── AutoStart            # 开机自启（注册表）
│   └── SingleInstanceGuard  # 单实例守护
├── interfaces/              # 扩展契约：IFeature / ITaskSource
├── features/                # 扩展层（一目录一扩展）
│   ├── pet/                 # 宠物模型与动画控制器
│   └── workbuddy/           # WorkBuddy 任务联动（可拆卸）
├── ui/
│   ├── qml/                 # QML 视图（仅布局与绑定，零业务逻辑）
│   └── assets/              # 设计令牌等资产
├── tools/
│   ├── mock-progress.cpp    # 模拟任务进度
│   └── github_sync.py       # Git Data API 同步工具（本机 git 协议被阻断）
├── docs/
│   ├── REQUIREMENTS.md      # 产品需求单（P0/P1/P2、验收标准）
│   └── DIRECTIVES.md        # 用户指令台账（全部指令与落地记录）
├── DELIVERY.md              # ★ 唯一交付清单（含交付标准）
├── TESTING.md               # 测试建议（自动化+人工用例）
└── AI_WORK_GUIDE.md         # AI 协作指南（阅读顺序/铁律/工作量标准）
```

**分层依赖规则**：`app → core → platform`（单向）；`features` 可依赖 core/platform/interfaces；`core` 不得依赖 features/platform 之外任何层；`ui/qml` 只读 C++ 注入的 context property。

## 配置与数据文件

| 文件 | 用途 |
|------|------|
| `%USERPROFILE%\.workbuddy\pet3d-state.json` | 设置持久化（皮肤/尺寸/位置/开关/引导标记） |
| `%USERPROFILE%\.workbuddy\desk-pet-progress.json` | WorkBuddy 任务进度（由主程序或 mock 工具写入） |
| `%USERPROFILE%\.workbuddy\pet-task-snapshot.db` | 任务数据库快照（兜底数据源，只读打开） |
| `HKCU\Software\Microsoft\Windows\CurrentVersion\Run\LingChongSpiritPet` | 开机自启注册表项 |

## 已知限制

- `--snapshot` 自检模式在退出阶段有一个析构期段错误（截图已保存完成后发生，不影响正常使用）
- 任务气泡与引导气泡锚定同一位置，逻辑互斥但极端情况可能同帧出现
- 改 QML 文件后 CMake 不自动重新生成资源，需删除 `build-ninja/qrc_qml.cpp` 再构建
- 托盘图标暂用系统默认图标（无 .ico 资源）
- 无安装包，绿色目录运行

## 交付状态

完整功能清单与交付标准见 [DELIVERY.md](DELIVERY.md)。
P0 范围：形象渲染、桌面驻留、交互、设置、情绪动画、任务联动、单实例、自启、首启引导。
P0 范围外：守护进程自愈、跨设备迁移、语音交互、安装包、自动更新。

## License

MIT
