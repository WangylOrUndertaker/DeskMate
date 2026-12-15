历史截图（T-292 归档）—— 不是当前界面，不要拿来判断现状
============================================================

这里放的是 T-286/T-288 形态改造**之前**的截图。之所以没有直接删除，
是因为 `docs/dev/TASKS.md` / `docs/DIRECTIVES.md` / `docs/test/DELIVERY.md`
里把它们当作「当次验收的真图」引用着；删掉文件而留着引用，会变成静默死链
（`check-doc-sync.py` 的链接校验只覆盖 7 份核心文档，台账不在内）。

**为什么它们不能留在上一级目录**：那些文档的作者/读者会把
`docs/design/screenshots/` 当成「当前界面长什么样」的锚点。
一张写着「灵宠设置」、画着皮肤三色小圆点的窗口图放在那里，
就是在说「现在的设置页长这样」——而实际上：
  * 「灵宠」这个产品名在 T-287 已改为 DeskMate
  * 皮肤/尺寸在 T-288 已随宠物整体删除
  * `SettingsPanel.qml` 仍在 qml.qrc 里，但**已无任何实例化点**，
    现在跑起来看到的是主窗里的 `pages/SettingsPage.qml`

| 文件 | 当时是什么 | 现在对应什么 |
|---|---|---|
| T-250-chat-empty.png | 独立对话窗 ChatPanel 空白态 | 主窗 → 对话页（`T-286-shell-chat.png`） |
| T-250-chat-with-messages.png | 独立对话窗有消息态 | 同上 |
| T-250-settings-panel.png | 独立设置窗（含皮肤三色） | 主窗 → 设置页（`T-286-shell-settings.png`），皮肤已删 |
| T-257-settings-hints.png | 设置页提示浮层 | 设置页分组卡片（`T-286-shell-settings.png`） |
| T-257-settings-hints-bottom.png | 同上，滚到底部 | 同上 |
| T-277-manual-default.png | FeatureManual 功能手册页 | 主窗 → 功能页（`T-286-shell-features.png`） |
| T-277-manual-reminder.png | 手册「时间提醒」分类 | 同上。⚠ 与 default 的 MD5 完全相同，即当初**没真正切到这个分类**就拍了 |
| T-277-manual-web.png | 手册「网络查询」分类 | 同上 |
| T-277-manual-feishu.png | 手册「飞书办公」分类 | 同上。图内品牌名为「灵宠」（T-287 之前） |
| T-277-manual-ai.png | 手册「对话 AI」分类 | 同上 |
| T-280-bubble-near-pet.png | 提醒气泡贴在宠物头上 | 主窗顶部提醒横幅（`T-288-reminder.png`） |
| T-280-pet-only.png | 宠物本体（85×85） | **无对应物**：宠物已于 T-288 删除 |
| T-282-menu-beside-pet.png | 右键菜单浮在宠物旁边 | 系统托盘菜单（无法截图，见 DELIVERY） |

当前界面截图 = 本目录上一级的 `T-286-shell*.png` 与 `T-288-reminder.png`，
由 `tools/test/capture_shell.py` / `capture_reminder.py` 从真实进程截取，可重新生成。