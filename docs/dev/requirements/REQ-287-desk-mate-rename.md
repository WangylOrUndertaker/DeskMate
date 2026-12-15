# REQ-287 产品改名 DeskMate（SpiritPet / 灵宠 → DeskMate）

## 1. 背景

用户在 T-286 形态改版的同一句话里提出改名：

> 「灵宠这个名字也不要了，起名，DeskMate，所有场景代码啊，github啊，都用这个名字，
> 如果修改量太大了，你可以按需拆分任务，然后你自己就开始做就行」

现状：代码里品牌名有三个载体 —— `SpiritPet`（标识符与字符串，119 文件 / 515 处）、
「灵宠」（中文文案，34 文件 / 48 处）、`spiritpet`（小写文件名与前缀）。
改名前项目已完成 T-286（主窗 + 托盘外壳），宠物形态将于 T-288 删除。

## 2. 目标

1. 用户能在所有可见位置看到 **DeskMate**：窗口标题、托盘提示、安装包、exe 名、菜单项。
2. **老用户升级后不丢配置、不丢凭据、不丢自启设置**（这是本任务唯一的真实风险）。
3. 改名后全部既有断言（E1~E28）仍然通过。

## 3. 验收标准

| # | 标准 | 判据 |
|---|------|------|
| 1 | 编译产物为 `DeskMate.exe` | `build-ninja/bin/DeskMate.exe` 存在 |
| 2 | 托盘提示为 `DeskMate` | 外壳自检断言「托盘提示=DeskMate」PASS |
| 3 | exe 内嵌品牌图标可加载 | 外壳自检断言「exe 内嵌品牌图标可加载」PASS |
| 4 | 凭据可跨版本读取 | 旧前缀 `SpiritPet/<key>` 写入的条目，新代码 `get()` 能读回 |
| 5 | 凭据清理彻底 | `remove()` 同时删新前缀与旧前缀 |
| 6 | 自启设置不丢 | 旧值名 `SpiritPet` / `SpiritPetSpiritPet` 均被 `isEnabledOrLegacy()` 认出并迁移 |
| 7 | 升级不产生双实例 | 旧管道名 `SpiritPet-pet3d` 仍在探测列表里 |
| 8 | 功能零回归 | E1~E28 全 PASS，退出码 0 |
| 9 | 文档不失同步 | `check-doc-sync.py` / `check-doc-facts.py` 全过 |

## 4. 边界（明确不做什么）

| 不做 | 理由 |
|------|------|
| 不改 `PetEngine` / `PetModel` / `PetAnimationController` / `features/pet/` | 这些是**宠物形态的实现**，T-288 会整体删除。现在改名等于给待拆的墙重新刷漆 |
| 不改 `~/.workbuddy/pet3d-state.json` 等数据文件路径 | 配置路径不含品牌名（`configPath()` 是硬编码 `pet3d-state.json`），改路径才会真丢配置 |
| ~~不改 `%USERPROFILE%\.workbuddy\spiritpet-gh-token` 文件名~~ | ⚠️ **T-294 已改**：先把旧文件复制成 `deskmate-gh-token` 并校验 sha256 一致，再删旧文件。当时的顾虑（改路径会让脚本找不到令牌）本身没错，做法错了——**先迁移数据、再改路径**就不会断。 |
| 不改 GitHub 仓库名 | 仓库改名会变更远端 URL，需用户单独确认 |
| 不改历史台账里的品牌名叙述 | TASKS.md / DIRECTIVES.md / DELIVERY.md 里的历史记录是当年事实，改了就是篡改历史。只改「当前路径引用」 |

## 5. 关键风险与处置

| 风险 | 实际影响 | 处置 |
|------|----------|------|
| 凭据读不到 → 用户以为要重新授权 | 高（飞书 token 是 DPoP 超长串，重新授权麻烦） | 读侧双查：新前缀优先，读不到回退旧前缀；写侧先写新再删旧 |
| 自启项残留 → 开机启动旧 exe 报错 | 高（开机就报错，用户会认为软件坏了） | `kLegacyValueNames` 收录两个旧值名，`setEnabled` 幂等清理 |
| 双实例 → 两个进程抢同一份 settings | 高（后写的覆盖先写的） | `tryLock()` 同时探测新旧管道名 |
| 全局替换误伤域名/路径 | 中 | 逐条核对 diff 中的 URL；实测无 URL 含品牌名 |
| 托盘图标静默退回系统默认 | 中（用户看到白方块） | 已由新断言守住（见 §6） |

## 6. 交付实况

### 6.1 改名分层（不是一次性全局替换）

| 层 | 内容 | 处理方式 |
|----|------|----------|
| 标识符 | `namespace SpiritPet` → `namespace DeskMate`、`SpiritPet::` 限定（104 处） | 全局替换 |
| 字符串 | 窗口标题、`szTip`、`app.setApplicationName`、日志前缀 | 全局替换 + 标题加空格（「DeskMate 气泡」而非「DeskMate气泡」） |
| 文件名 | `SpiritPet.iss`→`DeskMate.iss`、`spiritpet.ico`→`deskmate.ico`、`spiritpet.png`→`deskmate.png` | `git mv` + 同步引用 |
| 环境变量 | `SPIRITPET_*` → `DESKMATE_*`（门禁脚本豁免开关） | 全局替换 |
| 中文 | 「灵宠」→「DeskMate」（48 处） | 全局替换 |
| 类名 | `PetApplication` → `AppCore`（组合根，不是宠物专属） | `git mv` + 14 文件引用更新 |

### 6.2 ~~故意保留旧名的四处（迁移锚点）~~ —— ⚠️ 已被 T-294 推翻，四处已全部删除

> **本节结论作废，保留仅为记录当时的判断。** 用户原话：「这些旧名都是故意保留的兼容代码，用于迁移老用户数据……**你提到的这一点不对，没有老用户，所以你可以直接修改，全部都替换为最新的。**」
> 下面四条共同依赖一个未经核实的前提——「存在需要迁移的存量用户」。判断依据见 DIRECTIVES D-68。
>
> 当时的理由（**现在一条也不成立**）：

1. `platform/AutoStart.cpp` 的 `kLegacyValueNames = { L"SpiritPetSpiritPet", L"SpiritPet" }`
2. `integration/WindowsCredentialStore.cpp` 的 `kLegacyTargetPrefix = "SpiritPet/"`
3. `platform/SingleInstanceGuard.cpp` 的 `kLegacyServerName = "SpiritPet-pet3d"`
4. `tools/dev/sync-github.ps1` 的令牌文件回退路径 `spiritpet-gh-token`

### 6.3 顺带修掉的真 bug：托盘图标一直是系统默认

新增断言「exe 内嵌品牌图标可加载」后**首次运行就失败**，暴露出一个既有缺陷：

`app.rc` 写的是 `IDI_APPICON ICON "deskmate.ico"`，但**没有 `#define IDI_APPICON`**，
于是 `rc.exe` 把 `IDI_APPICON` 当**字符串名**编进资源表。实测资源表：

- `RT_ICON` 的 ID = `[1,2,3,4,5,6,7]`（`.ico` 的 7 个尺寸位图）
- **`RT_GROUP_ICON` 的 ID = 名称 `"IDI_APPICON"`，不是数字 1**

`LoadImage(..., IMAGE_ICON, ...)` 查的是 `RT_GROUP_ICON`，所以原来的
`MAKEINTRESOURCEW(1)` **永远失败** → 静默退回 `LoadIcon(nullptr, IDI_APPLICATION)`
→ 托盘里一直是系统默认图标。而 `isTrayCreated()` 依然返回 true（`NIM_ADD` 用回退图标照样成功），
所以这个 bug 从 T-903 起存在却一直没被发现 —— 与 D-65 记的「断言全绿 ≠ 界面对」同类。

修法：按名称 `L"IDI_APPICON"` 加载，失败再退数字 1（兼容将来补 `#define` 的情况）。
`PetEngine.cpp` 的旧托盘同一处问题一并修。

### 6.4 顺带修掉的测试缺陷：E14 偶发假失败

改名后首次全量自测时 **E14 FAIL**，几何数据全部 `y=0`（正常应为 0 / 47.55 / 112.65…）。
单独重跑三次全部 PASS —— 说明是竞态而非回归。

根因：E14 的等待循环在 `bubbles`（delegate 数量够）变 true 时就退出，
但此时 `Column` 可能还没给子项排位，读到的是中间态几何。
修法：读几何前再转 300ms 事件循环，看到非零 `y` 就走。

**负向验证的意外结论**：把等待条件换成永不满足（`seen>=999`）结果**仍然 PASS** ——
因为 `processEvents` 本身就把布局做完了。据此把注释改成
「不要写成等某个条件成立」，避免后来者误以为这里真在校验布局。