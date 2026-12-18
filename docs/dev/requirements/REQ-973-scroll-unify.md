# REQ-973 页面滚动规则统一（共享 ScrollArea + 门禁强制）

> 状态：开发中
> 优先级：P1
> 来源：D-90（用户指令，见 [DIRECTIVES](../../DIRECTIVES.md)）
> 对应任务：T-973（见 [TASKS](../TASKS.md)）

---

## 1. 背景与问题

四个页面的滚动各用一套实现，没有共享组件，规则不一致：
- ChatPage：ListView + WheelHandler + 16ms jumpSync 定时器 + followBottom 自动跟随。自动跟随与用户滚动抢同一 contentY → "发消息后滚轮卡死、切页恢复"。
- TodoPage / FeaturesPage 条目：裸 ListView，无滚动条样式、无统一边界。
- FeaturesPage 分类栏：Flickable + 未样式化 ScrollBar（系统默认粗滚动条，违反 UI-DESIGN-SPEC §9.5）。
- SettingsPage：ScrollView + 手写 contentHeight 漂移补偿。

此前其他 AI 五次返修未根治（交接文档仅供参考，其描述的代码状态与当前仓库不符，已按实际代码核验）。

## 2. 目标

所有可滚动页面遵循同一套规则（滚动条显示/隐藏/样式 + 滚动行为），且新增可滚动页面自动遵循（门禁强制），不依赖每页单独处理。

## 3. 用户故事

作为用户，我希望每个页面的滚动条样子一致、滚动手感一致，发消息后不再卡死，回到底部能看到完整最新回复。

## 4. 验收标准（必须可自动化）

| # | 判定条件 | 验证方式 |
|---|---|---|
| 1 | 四页可滚动容器全部走 ScrollArea，无裸 ListView/Flickable/ScrollView/WheelHandler | check-ui-spec R9 静态门禁 |
| 2 | 滚动条样式统一（6px/圆角/令牌色/AsNeeded） | AppScrollBar 单一组件 + 截图核对 |
| 3 | 聊天页发送/进页/回复结束后最后一条完整可见 | IPC 注入消息 + 截图核对 lastItem 底边在视口内 |
| 4 | 静置时 contentY 无人改写（不弹来弹去） | verify_no_y_writer 类脚本（IPC 读几何，不注入滚轮） |
| 5 | 完整 selftest 必跑集全 PASS + preflight 全绿 | selftest.ps1 -Full |

## 5. 架构四问（新功能必答，WORKFLOW §六规则 3）

| 问 | 答 |
|---|---|
| 放哪一层？ | 表现层 ui/qml（ScrollArea/AppScrollBar 是视图组件，零业务逻辑） |
| 依赖谁？ | QtQuick/QtQuick.Controls（ScrollBar）+ ThemeTokens；不依赖 C++ 业务 |
| 被谁依赖？ | 四页 QML（ChatPage/TodoPage/FeaturesPage/SettingsPage）实例化 |
| 如何整体删除？ | 删 ScrollArea/AppScrollBar + qrc/qmldir/PET_QML 登记 + 四页改回各自容器（但 R9 门禁会拦，故删除须同步撤门禁） |

## 6. 范围外

- 不做超长列表虚拟化（当前几十条量级，Flickable+Column 立即创建可接受）。
- 不改输入框内部滚动（TextArea/TextInput 自带，非页面级滚动容器）。
- 不引入新 Qt 模块（只用已部署的 QtQuick.Controls ScrollBar）。

## 7. 依赖

- D-88（取消竞争不调和竞争）、T-970（聊天右键置底菜单）、UI-DESIGN-SPEC §9.5（滚动条样式）。

## 8. 风险

- Flickable+Column 立即创建全部 delegate：超长列表（上千条）性能下降。当前量级无虞，将来再议虚拟化。
- 聊天置底语义改动须保留 D-88 手动置底菜单与"读历史不打扰"，避免回归"乱动滚动条"。
- 本环境滚轮注入整体失效（交接文档 4.7），验证用 IPC 读几何 + 截图，不注入滚轮。

## 9. 优先级与理由

P1：用户明确报"反复出现、很烦躁"，且要求统一可复用而非局部修补；滚动是四页共用基础体验。

---

## 变更记录

| 日期 | 变更 | 说明 |
|---|---|---|
| 2026-12-17 | 创建 | 初版（D-90） |
