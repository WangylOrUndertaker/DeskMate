# AI 协作工作指南（AI Work Guide）

> 本文档供任何 AI 助手接手本项目时阅读。目标：**无需用户逐步指挥，AI 可按本标准独立执行开发任务**。
> 配合 [DELIVERY.md](DELIVERY.md)（交付标准）与 [TESTING.md](TESTING.md)（测试方法）使用。

---

## 一、项目铁律（不可违反）

1. **交付前必须自验**。任何功能改动，交付前必须跑通对应的自动化自检或截图验证。禁止"代码写完就说完成"。
2. **交付清单是唯一事实源**。功能状态只记录在 `DELIVERY.md`。完成一项更新一项，不得口头汇报了事。
3. **内核零 WorkBuddy 依赖**。`core/` 目录不得出现 `#include "features/workbuddy/..."`。任务数据一律经 `CapabilityBus`。
4. **QML 零业务逻辑**。QML 只做布局和属性绑定；状态判断、数据转换、持久化全部在 C++。
5. **不吞错误**。文件读写失败、解析失败要有日志或降级处理，不得静默失败。
6. **保护用户数据**。数据库只读打开（URI 模式）；设置写入用 QSaveFile 原子写；注册表只写 HKCU。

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
$env:Path = "$msvc\bin\Hostx64\x64;$env:Path"
cmake --build "F:\桌面宠物\build-ninja" --target lingchong
```

已知坑：
- **改过 QML 文件后**，必须先删除 `build-ninja/qrc_qml.cpp` 再构建，否则资源不更新
- 本机沙箱禁止 cmd.exe / reg.exe，vcvars64.bat 不可用，用上面的显式环境变量方案
- MSBuild 生成 sln 前须移除 http_proxy/HTTP_PROXY 等代理环境变量（否则 MSB6001）

### 第 2 步：读交付清单，明确任务边界

打开 `DELIVERY.md`：
- 找到状态为 ⚠️（代码完成待确认）、⬜（未验证/未实现）的项——这些是候选工作
- 新需求先确认是否属于"P0 范围外"（清单第二章），是则提醒用户排期而非直接做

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
| QML 视觉改动 | 删 qrc_qml.cpp → 构建 → `--snapshot` 截图 → 用图像工具核对 |
| 交互/设置逻辑 | 构建 → `--selftest` → 核对 STEP1~5 日志 |
| 任务数据链路 | `mock-progress` 写入 → `--snapshot` → 核对气泡 |
| 开机自启/注册表 | 开启后用 PowerShell 查注册表实际值，再关闭验证删除 |
| 新功能无自检覆盖 | 先补 `--selftest` 步骤或 `--snapshot` 场景，再交付 |

### 第 5 步：更新交付清单 + 提交

- 更新 `DELIVERY.md` 对应条目状态（✅/⚠️/⬜）和验证方法
- git commit 消息格式：`<类型>: <描述>`，类型用 feat/fix/docs/refactor/test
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

1. `qml/PetMenu.qml` 加 `MenuItem`，`onTriggered` 调 `petEngine` 的方法
2. `core/PetEngine.h` 声明 `Q_INVOKABLE void xxx();`，`.cpp` 实现
3. 涉及持久化的状态走 `SettingsStore`（加 Q_PROPERTY + Q_INVOKABLE setter）
4. 自验：`--selftest` 加一步或人工确认 → 更新 DELIVERY.md

### 加一种动画

1. `features/pet/PetAnimationController.cpp` 在情绪→动画名映射中注册
2. `qml/PetView.qml` 添加对应 `NumberAnimation`，绑定 `petEngine.currentAnimation`/`overlayAnimation`
3. 自验：临时把情绪切换间隔调小 → `--snapshot` 连拍核对

### 接入新的任务数据源（新扩展）

1. `features/` 下新建模块，实现 `interfaces/IFeature.h`（manifest/initialize/setEnabled）
2. 在 `setEnabled(true)` 时向 `CapabilityBus::registerTaskSource()` 注册 provider
3. `core/PetApplication.cpp` 的 `setupExtensions()` 注册一行
4. 内核和 QML 零改动——任务自动流经总线到气泡
5. 自验：造该数据源的一条数据 → 确认气泡显示

### 改形象/配色

1. 皮肤配色表在 `features/pet/PetModel.cpp` 的 `kSkins[]`
2. 几何形状在 `qml/PetView.qml`（注意：贴面部件 z 坐标要凸出主体球面，否则会被埋没）
3. 光照在 `qml/Main.qml` 的 `DirectionalLight`——**brightness 保持 0.9 单灯**，调高会过爆（橘变黄、灰变白）
4. 自验：`--snapshot` 截图核对色值（主色误差 ±2 内）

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
