# REQ-1023 构建输出分层：产品运行目录与测试工具目录分离

> 状态：已评审
> 优先级：P1（基建，不阻塞功能，但影响每个任务的构建与自测体验）
> 来源：D-133（用户指令，见 [DIRECTIVES](../../DIRECTIVES.md)）
> 对应任务：T-1023（见 [TASKS](../TASKS.md)）

---

## 1. 背景与问题

用户指出：`build-ninja\bin` 里现在同时堆着产品可执行文件、自测 exe 和工具目录——

```
build-ninja\bin\
  DeskMate.exe              ← 产品
  deskmate-selftest.exe     ← 测试
  Qt5*.dll / platforms/...  ← 产品运行库
  tools\unit-tests.exe      ← 工具
  tools\todo-intent-test.exe
```

由此带来三个具体问题：

| # | 问题 | 事实 |
|---|---|---|
| 1 | 安装包会误带测试程序 | `build-installer.ps1` 打包只排除 `tools` 目录（`Where-Object { $_.Name -ne 'tools' }`），`deskmate-selftest.exe` 在 `bin\` 根下，下次重生成暂存目录会被打进安装包（约 2.5MB 测试程序） |
| 2 | `build.ps1` 的产物检查对非默认目标失焦 | 产物检查写死 `bin\<Target>.exe`；`deskmate-selftest` 在 `bin\` 根下能过，但 `unit-tests` 等产物在 `bin\tools\` 时会误报「产物不存在」；且 `cmake --build` 失败时脚本只抛「构建失败（Release / <Target>）」、不显示 cmake/ninja 的真实错误（本轮 T-1022 因此盲查一轮） |
| 3 | 目录语义不清 | 用户从 `build-ninja\bin` 打开 exe 时无法一眼区分「产品」与「测试/工具」 |

同时用户提出「是否另起一个测试产物目录」，经评估**不另起构建根**：

- CMake 静态库（`dm_core`/`dm_features` 等 5 个）、moc/autogen、qrc 只在构建目录里编一次；第二个构建目录 = 再编一遍（磁盘翻倍、改一行编两遍）；
- selftest 与产品 exe 必须链接**同一份编译产物**才能保证「断言的是当前产品代码」（`.selftest-passed` 指纹一致机制依赖这一点）；
- 约 20 个脚本/文档（环境检查、单实例检查、截图脚本、`build-installer.ps1`、`sync-github.ps1`、TESTING 等）硬编码 `build-ninja\bin`，换根目录属伤筋动骨。

## 2. 目标

保留 `build-ninja` 为唯一构建目录，在**同一构建目录内**分层：

- `build-ninja\bin\`：只放产品运行所需（`DeskMate.exe` + Qt 运行库/插件），安装包直接打包此目录即可，无需特判排除；
- `build-ninja\bin\tools\`：所有测试与开发工具 exe（`deskmate-selftest`、`unit-tests`、`todo-intent-test`、`mock-progress`）；
- `build.ps1`：按目标映射产物路径并做新鲜度检查；构建失败时显示 cmake/ninja 的真实错误输出；
- `selftest.ps1`：从 `bin\tools\deskmate-selftest.exe` 启动，并把 `build-ninja\bin` 加进子进程的搜索路径（Qt 运行库/插件可找到）。

## 3. 用户故事

- 作为用户/开发者，我在 `build-ninja\bin` 里只看得到产品程序和它的运行库，测试 exe 统一在 `bin\tools`，不会混淆「双击哪个是产品」。
- 作为开发者，`build.ps1` 失败时我能直接看到编译器/链接器的真实报错，不用再手动拼环境变量重跑。
- 作为发版者，`build-installer.ps1` 的暂存目录里不会再混入测试程序。

## 4. 验收标准（可自动化）

| # | 判定条件 | 验证方式 |
|---|---|---|
| 1 | CMake 构建后 `build-ninja\bin\deskmate-selftest.exe` **不存在**，`build-ninja\bin\tools\deskmate-selftest.exe` 存在 | 文件检查（自测/脚本） |
| 2 | `build-ninja\bin\tools\` 下有 `unit-tests.exe`、`todo-intent-test.exe`、`mock-progress.exe`、`deskmate-selftest.exe`；`build-ninja\bin\` 下只有 `DeskMate.exe` 一个 exe | 文件检查 |
| 3 | `build.ps1 -Target <任意目标>` 的产物检查按目标映射正确（`DeskMate`→`bin\`；其余→`bin\tools\`），构建失败信息包含 cmake/ninja 错误文本 | 脚本检查 + 实测 |
| 4 | `selftest.ps1 -Full` 从 `bin\tools\deskmate-selftest.exe` 启动并全量通过（E1~E79 全 PASS、退出码 0） | 实测 |
| 5 | `unit-tests.exe`、`todo-intent-test.exe` 在新路径下可独立运行通过 | 实测 |
| 6 | `build-installer.ps1` 的暂存目录不含 `deskmate-selftest.exe` / `tools` | 脚本检查（`-SkipBuild` 或构建目录检查） |
| 7 | CI `ci.yml` 中 `unit-tests.exe` 路径与 CMake 输出一致（`build-ci/bin/tools/unit-tests.exe`，已一致，无需改） | 静态核对 |
| 8 | 回归：`sp.py preflight` 全绿、`check-doc-sync` 通过 | preflight |

## 5. 架构四问

| 问 | 答 |
|---|---|
| 放哪一层？ | 构建配置（`CMakeLists.txt` 输出目录）+ 开发脚本（`tools/dev/`），不涉及产品分层 |
| 依赖谁？ | 无新增依赖 |
| 被谁依赖？ | `build.ps1` / `selftest.ps1` / `build-installer.ps1` / CI / TESTING 文档 |
| 如何整体删除？ | 撤销 `bin/tools` 归置即可（CMake 两行输出目录改回 `bin`），脚本路径反向改回，不影响任何产品代码 |

## 6. 范围外

- 不改产品代码与 QML。
- 不改构建根目录名，不新增第二构建目录。
- 不改 `.selftest-passed` 指纹算法。
- 不重新打包安装包（仅验证暂存目录不含测试程序）。

## 7. 依赖

- D-120/T-1003（selftest 独立 exe）、D-72（交付物口径「build-ninja 最新」）。

## 8. 风险

- `selftest.ps1` 启动子进程时若只把 `build-ninja\bin` 加入 `PATH`，Qt 插件（`platforms/qwindows.dll`）查找路径需确认：Qt 在 Windows 上优先从 exe 所在目录找插件，其次按 `QT_PLUGIN_PATH` / `PATH` 里的 Qt 安装目录。需实测 `$env:PATH` 前置 `bin` 是否足够；不足则加 `QT_PLUGIN_PATH` / `QT_QPA_PLATFORM_PLUGIN_PATH`（自测脚本内设置，不改产品）。
- 历史 `.qmlc` 缓存与 `bin\` 下 Qt 运行库已有（windeployqt 部署过），新 exe 在 `bin\tools` 会新增 `deskmate-selftest.exe.manifest` 等，属正常。
- 旧的 `build-ninja\bin\deskmate-selftest.exe` 残留需在构建后清理（`build.ps1` 或 CMake 输出清理），否则「旧路径仍存在」会让断言误判为绿。

## 9. 优先级与理由

P1：不影响功能可用性，但影响每个任务的构建可信度（产物检查失焦/错误不显示）与发版洁净度（安装包误带测试程序），且改动面小、风险可控。排在思考步骤时间线（T-1024）之前做，避免两张卡改同一批构建/自测脚本时冲突。
