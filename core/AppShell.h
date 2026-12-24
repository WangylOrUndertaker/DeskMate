#ifndef APPSHELL_H
#define APPSHELL_H

#include <QObject>
#include <QAbstractNativeEventFilter>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QDateTime>
#include <QJsonObject>

#include <functional>

class QWindow;

namespace DeskMate {

class CapabilityBus;
class SettingsStore;

// 应用外壳：主窗口 + 托盘 + 导航状态。
//
// ── 为什么单独一个类，而不是塞进承载窗口的那个类 ──────────────────
// T-286 起产品形态从「桌面宠物」改为「常驻主窗 + 托盘」。宠物那套
// （动画帧时钟、情绪状态机、窗口拖拽、点击穿透）与「一个正经的
// 桌面应用窗口」没有交集。把两者放进同一个类只会让
// 「这行代码到底为谁服务」变得不可判断（T-280/T-283 已经因此踩过两次）。
// ——当时那个承载窗口的类是 PetEngine，T-288 已整文件删除；
//   保留这段判断依据是因为它对新代码同样成立：**窗口外观与业务能力要分家**。
//
// 因此本类只管外壳：窗口显隐、托盘交互、导航页码。
// **零业务逻辑**（铁律 4）：页面内容全部由各功能扩展提供，
// 本类不认识待办、对话、飞书中的任何一个。
//
// ── 托盘为什么用 Win32 而不是 QSystemTrayIcon（重要）──────────────
// `QSystemTrayIcon` 属于 **Qt Widgets** 模块。本项目只链接
// Core/Gui/Quick/QuickControls2/Qml/Network/Sql，**刻意不链接 Widgets**：
// 它会让安装包 +5.5MB，且项目已弃用（见 check-ui-spec.py 的
// FORBIDDEN_IMPORTS，QtQuick.Dialogs 被禁也是同一个原因）。
//   → 引入 QSystemTrayIcon 会直接编译失败，或被迫把 Widgets 拖进来。
//
// 改为直接用 `Shell_NotifyIconW`（宠物时代的 PetEngine 就是这么做的，
// 那套已在生产里跑了几轮；T-288 后该方法迁到本类）。代价是要自己处理
// 窗口消息回调，但换来的是零新增依赖。
class AppShell : public QObject, public QAbstractNativeEventFilter
{
    Q_OBJECT

    // 当前导航页（QML 侧据此决定显示哪个内容区）
    // 取值是对外承诺的字符串常量，不要用裸数字——加减页面时数字会错位。
    Q_PROPERTY(QString currentPage READ currentPage WRITE setCurrentPage NOTIFY currentPageChanged)

    // T-999（D-116）：原 D-109 的会话级 chatBottomSettled 标志已删除——
    // 用户拍板「每次进入/打开对话页都触发一轮首屏置底」，置底改成页内
    // 每次重建都触发（Loader 重建 ChatPage 即重新置底，切页往返/重开都成立）。

    // 待办列表变化计数：Q_INVOKABLE 不是可绑定属性，QML 靠监听
    // todosChanged 信号重新拉取。这里额外暴露一个计数器是为了让
    // 「列表变了」这件事在 QML 侧可绑定（比监听信号更好写）。
    Q_PROPERTY(int todosRevision READ todosRevision NOTIFY todosChanged)

public:
    explicit AppShell(QObject *parent = nullptr);
    ~AppShell() override;

    // 绑定 QML 根窗口。必须在窗口创建后调用一次。
    void attachWindow(QWindow *window);
    // 主窗指针（未 attach 时为 nullptr）。供 --selftest 断言核对窗口级属性
    // （图标、WS_EX_TOOLWINDOW 这类只能从原生句柄读的东西）。
    // 不给访问器的话，测试只能反向"猜"窗口——那正是 E4 当年只查资源、
    // 漏掉"窗口到底用没用"的原因。
    QWindow *window() const { return m_window; }

    // T-288：接入能力总线。到点提醒走的是 bus→表现层 的信号
    // （CapabilityBus::reminderPosted），原来由 PetEngine 订阅。
    // 删宠物后改由外壳订阅——**提醒是业务，不是宠物行为**：
    // 到点了必须弹出来，跟宿主长什么样无关。
    //
    // 传裸指针而不是在构造里 new：总线归 AppCore（组合根）所有，
    // 外壳只是订阅方（架构 R3：不自行 new 内核/集成层对象）。
    void setBus(CapabilityBus *bus);

    // T-288：接入设置存储，用于读取「勿扰 / 任务通知」开关。
    // 通知被抑制时 notify() 返回 false，不产生任何视觉与声音。
    void setSettings(SettingsStore *settings);

    // 创建托盘图标。窗口必须先 attach。
    void setupTray();

    QString currentPage() const { return m_currentPage; }
    void setCurrentPage(const QString &page);

    int todosRevision() const { return m_todosRevision; }

    // 主窗显隐。show 时顺带激活窗口——只 setVisible(true) 不激活的话，
    // 窗口会出现在别的窗口后面，用户以为「点了托盘没反应」。
    Q_INVOKABLE void showWindow();
    Q_INVOKABLE void hideWindow();
    Q_INVOKABLE void toggleWindow();

    // 隐藏到托盘（关闭按钮走这里，不是退出）。
    // 用户决策：常驻主窗 + 托盘常驻，关窗口 = 最小化到托盘，不退出。
    Q_INVOKABLE void hideToTray();

    // 真正退出（托盘菜单项 / 导航底部退出按钮）
    Q_INVOKABLE void requestQuit();

    // ---- T-288：从 PetEngine 迁入的业务能力 -------------------------
    //
    // 为什么迁到这里：PetEngine 原本同时管"宠物窗行为"（置顶/穿透/拖拽/弹跳）
    // 和"通用业务"（打开设置页、打开功能手册、待办提醒、通知出口、状态快照）。
    // 删宠物后前者整体消失，后者一项都不能丢——主窗一样需要"能打开设置、
    // 能弹提醒、能被命令通道查询"。
    //
    // 迁入的原则：**只搬能力，不搬窗口知识**。这些方法只发信号/写数据，
    // 具体窗口怎么创建仍由 app/main.cpp 决定（内核不认识 QML，架构 R1）。
    Q_INVOKABLE void openSettings();
    Q_INVOKABLE void openFeatures();
    Q_INVOKABLE void openChat();
    // T-970：待办页此前**没有**切页入口（只有 chat/settings/features 三个
    // open*），自动化测试只能靠点导航，而 PostMessage 点击在本环境时成时不成
    // （实测同一坐标两次结果相反）。后果很具体：测试脚本以为进了待办页、
    // 实际还在对话页，于是在**错的页面**上验收，得出全绿的假结论。
    // 补一个入口，让这页也能被确定性验证。
    Q_INVOKABLE void openTodo();

    // 待办提醒气泡（原 PetEngine 的 ReminderBubble 链路）。
    // 提醒是**业务**不是宠物：到点了必须弹出来，不管宿主长什么样。
    Q_PROPERTY(QString reminderTitle READ reminderTitle NOTIFY reminderChanged)
    Q_PROPERTY(QString reminderBody READ reminderBody NOTIFY reminderChanged)
    Q_PROPERTY(QString reminderId READ reminderId NOTIFY reminderChanged)
    Q_PROPERTY(bool reminderVisible READ reminderVisible NOTIFY reminderChanged)
    QString reminderTitle() const { return m_reminderTitle; }
    QString reminderBody() const { return m_reminderBody; }
    QString reminderId() const { return m_reminderId; }
    bool reminderVisible() const { return m_reminderVisible; }
    Q_INVOKABLE void dismissReminder();
    Q_INVOKABLE void completeReminder();
    // 由 app 层注入"完成待办"的真实实现（外壳不知道待办怎么算完成）
    void setReminderCompleteHandler(std::function<void(const QString &)> handler);

    // ---- 状态快照（命令通道 status 与被测脚本共用）------------------
    // 只报**宿主无关**的事实：窗口几何、设置项、任务进度。
    // 原来还报 bubble/skin/petSize，那些随宠物一起删除。
    QJsonObject statusJson() const;

    // ---- 提醒横幅的布局契约（T-288）----------------------------------
    // 为什么布局结果要由 C++ 报出来：横幅的三个真故障（跑到窗口最左盖住导航、
    // 被内容区压住只剩半个、压住第一条消息）都**不影响任何数据**——
    // reminderVisible 照旧 true、title/body 照旧正确。
    // 只有真图能看出来，而真图不能进 CI 断言。
    //
    // 因此 C++ 从 QML 根对象上读回实际几何（by objectName），
    // 把"摆在哪"变成可断言的数字。QML 侧的定位规则改坏了，这里立刻变红。
    // 注意：这不是把布局逻辑搬到 C++——**规则仍在 QML**，这里只读取结果。
    QJsonObject reminderLayoutJson() const;

    // ---- 滚动状态诊断（D-90 / T-973）----------------------------------
    // 读当前页 ScrollArea 的实际滚动几何（contentY/contentHeight/视口/是否贴底），
    // 供验证脚本断言"置底后最后一条可见""静置不漂移"。规则仍在 QML，这里只读结果。
    // 按 objectName 找：msgList（对话）/ todoList（待办）/ featureEntryList（功能）/
    // settingsScroll（设置）。不在可滚动页或找不到时 available=false。
    QJsonObject scrollStateJson() const;

    // 测试用：把当前页 ScrollArea 滚到指定 contentY（模拟用户滚动）。
    // 仅供 verify_scroll_reply.py 复现"回复后滚动是否被程序抢占"。返回是否成功。
    bool scrollToForTest(double y);

    // ---- /技能菜单诊断（D-92 / T-975）----------------------------------
    // 测试用：往对话页输入框（objectName=chatInput）写文本，触发 onTextChanged
    // （输入 "/" 会弹技能菜单）。仅供 verify_plugin_tools.py 复现真实输入路径。
    bool setChatInputForTest(const QString &text);
    // D-95 Ph3：测试用，调对话页 pickSkill(idx) 插入命令 chip。
    bool pickSkillForTest(int idx);
    // D-95 Ph3：读对话页 chip 状态（chipCommand/chipMissing/输入框文本）。
    QJsonObject chipStateJson() const;
    // 读对话页 /技能菜单状态（skillMenuOpen/skillList 长度/输入框文本），
    // 供断言"输入 / 真的弹出了菜单"。规则仍在 QML，这里只读结果。
    // T-996 追加：固定高度/滚动只读快照（skillRowH/skillMaxRows/skillVisibleRows/
    // skillListH/skillMenuH + popupHeight/popupWidth + scrollAvailable/scrollContentY/
    // scrollContentHeight/scrollViewportHeight/scrollScrollable）。
    QJsonObject skillMenuStateJson() const;
    // T-996：测试用，把 /技能菜单滚动区滚到指定 contentY（复用 ScrollArea.scrollToForTest）。
    // 供 verify_markdown_render.py / E64 断言"长菜单能滚动、能滚到底"。返回是否成功。
    bool skillScrollToForTest(double y);

    // ---- T-916（D-117）：对话页体验诊断（更多菜单 / 搜索弹窗 / 分页提示 / 定位高亮）----
    // 只读快照：分页提示条是否可见、更多菜单弹出态、搜索弹窗打开态与结果/错误、
    // 定位高亮行与滚动位置。规则仍在 QML，这里只读结果（优先当前可见页实例——
    // 四页常驻后旧/隐藏页对象仍在对象树里）。
    QJsonObject chatUxStateJson() const;

    // ---- D-123 / T-1013：设置页改版诊断与测试驱动 ----
    // 只读快照：分类/搜索/子窗口/行式结构。规则仍在 QML，这里只读结果。
    QJsonObject settingsUxStateJson() const;
    // 测试用：设置页分类切换/搜索/开子窗口/草稿/保存/取消（等价用户操作）。
    bool settingsNavForTest(const QString &category);
    // 读导航项相对设置页根的几何（供真实鼠标点击探针/截图核对）。
    QJsonObject settingsItemRect(const QString &key) const;
    bool settingsSearchForTest(const QString &keyword);
    bool settingsOpenEditForTest(const QString &kind);
    bool settingsEditDraftForTest(const QString &field, const QString &value);
    bool settingsEditSaveForTest();
    bool settingsEditCancelForTest();
    bool settingsEditTestConnForTest();
    QJsonObject settingsEditDialogRect() const;
    // 关于页「打开日志目录」：资源管理器定位（平台行为收在 core，QML 零 IO）。
    Q_INVOKABLE void openLogsDir();
    // 测试用：往搜索弹窗输入框写关键字并触发搜索（等价用户输入后点「搜索」）。
    bool chatSearchForTest(const QString &keyword, const QString &fromDate, const QString &toDate);
    // 测试用：打开/关闭搜索弹窗（等价点「更多」→「搜索」/ 点「关闭」）。
    bool chatSearchOpenForTest(bool open);
    // 测试用：按结果下标触发定位（等价点结果行：关闭弹窗 → 对话页 revealFromSearch）。
    bool chatSearchPickForTest(int resultIndex);
    // 测试用：打开/关闭「更多」菜单（等价点 chatMoreBtn / 点空白收起；T-916）。
    bool chatMoreOpenForTest(bool open);
    // 测试用：流式「思考中」面板收起/展开（等价点面板标题行；T-1022/D-132）。
    bool chatStreamThinkForTest(bool collapsed);
    // T-1024（D-134）：测试用——设置流式步骤组展开/收起（等价点组标题行；置用户手点标记）。
    bool chatStreamStepsForTest(bool open);

    // ---- T-914（D-118）：多会话面板测试钩子 ----
    // 打开/关闭会话面板（等价点「更多」→「会话列表」/ 点空白收起）。
    bool chatSessionsOpenForTest(bool open);
    // 按当前显示列表下标点击一行（搜索态取搜索结果，否则取会话列表）。
    bool chatSessionPickForTest(int rowIndex);
    // 点「新建会话」。
    bool chatSessionNewForTest();
    // 往面板搜索框写关键词并立即搜索（空关键词回到会话列表）。
    bool chatSessionSearchForTest(const QString &keyword);
    // 对列表第 rowIndex 项执行重命名（打开重命名框 → 写新标题 → 保存）。
    bool chatSessionRenameForTest(int rowIndex, const QString &newTitle);
    // 对列表第 rowIndex 项发起删除（弹出确认框）。
    bool chatSessionDeleteAskForTest(int rowIndex);
    // 确认/取消删除确认框（accept → confirmed；reject → cancelled）。
    bool chatSessionDeleteDoForTest(bool confirm);

    // ---- T-1000（D-119）：对话附件拖放/待发区测试钩子 ----
    // 模拟把一组本地路径拖进对话页（等价系统拖放 drop.urls → ChatPage.dropUrls）。
    bool chatDropForTest(const QStringList &urlsOrPaths);
    // 模拟 Ctrl+V 贴图（等价 ChatPage.pasteImage，剪贴板需先放图）。
    bool chatPasteImageForTest();
    // 移除待发图片/附件（等价点预览条或 chip 上的 ×）。
    bool chatRemovePendingImageForTest(int index);
    bool chatRemovePendingFileForTest(int index);
    // 模拟点击发送（等价 page.send()），返回是否调用成功（无返回值语义，只表示已执行）。
    bool chatSendForTest();

    // ---- 任务完成通知出口（T-934 接通；原 T-288 半成品）--------------
    // 链路：扩展（待办完成 / WorkBuddy 任务完成）→ CapabilityBus::notify()
    //       → notificationPosted 信号 → 外壳订阅 → notify() 走抑制规则
    //       → Shell_NotifyIconW balloon。
    // T-288~T-933 期间这条链路断在两处：信号零订阅、notify() 零产品调用方。
    // T-934 把两处都接上（用户拍板「接通」，D-78）；INotificationSink 接口
    // 与 TodoExtension 的 sink 死参数同批删除——通知统一走总线，不再需要
    // 第二条注入路径。
    bool notify(const QString &title, const QString &body);

    // 最近一次 notify 是否被抑制（开关关闭）。供自测断言抑制规则生效。
    bool lastNotificationSuppressed() const { return m_lastNotificationSuppressed; }

    // 最近一次**放行**的通知标题（被抑制时不更新）。E25 用它断言
    // 「完成待办真的触发了通知」——只验 suppressed 标志验不到触发点。
    QString lastNotificationTitle() const { return m_lastNotificationTitle; }

public:
    Q_INVOKABLE bool isWindowVisible() const;
    Q_INVOKABLE bool isTrayCreated() const;
    Q_INVOKABLE QStringList pages() const;

    // 托盘提示文本，**从系统登记的状态读回**（Shell_NotifyIconW NIM_GETICON 之类
    // 只返回句柄，取文本要靠自己保存的条目，所以这里读的是我们登记时那份
    // NOTIFYICONDATAW 的 szTip）。
    //
    // 为什么需要它：改名（T-287）最容易漏的就是这类"用户能看到但没人断言"的字符串。
    // isTrayCreated() 只证明 NIM_ADD 返回成功，不证明提示里是新品牌名——
    // 而托盘提示恰恰是用户唯一能在图形界面里看到产品名的地方。
    Q_INVOKABLE QString trayTip() const;
    // 托盘图标的实际像素尺寸（T-917）。
    // 存在的理由：托盘图标**必须**按 SM_CXSMICON 取（16/20/24），
    // 用 LR_DEFAULTSIZE 会拿到 32×32 再被 Explorer 缩到 16——
    // 缩放必然发虚，而"图标存在"这类断言完全发现不了它。
    // 判据必须落在"尺寸对不对"上，不是"有没有"。
    Q_INVOKABLE int trayIconWidth() const;

    // ---- 待办的 QML 适配（T-286）------------------------------------
    // 为什么适配放在外壳而不是让 QML 直接读 TodoExtension：
    //   TodoExtension 只经命令通道（todo-add/list/remove）对外，没有
    //   Q_PROPERTY，QML 绑不上。两条路可选：① 给 TodoExtension 加
    //   Q_PROPERTY；② 在外壳加一层适配。
    //
    //   选 ②：TodoExtension 是**能力层**，它的接口形态应该由能力本身
    //   决定（add/remove/complete 是命令语义），不该为了某个界面长成
    //   列表模型。界面要什么形状由界面适配层负责——这样以后换成
    //   表格视图、或同时有两个视图，都不用再改能力层。
    //
    // **本层零判断**：不知道什么算"逾期"、不知道排序规则，
    // 那些都是待办自己的能力（TodoExtension::listJson 已排好序）。
    void setTodoSource(std::function<QVariantList()> listFn,
                       std::function<QString(const QString &, const QDateTime &)> addFn,
                       std::function<bool(const QString &)> completeFn,
                       std::function<bool(const QString &)> removeFn,
                       // T-926：自然语言→(事由, 时间) 的解析回调。
                       // **为什么用回调而不是直接 include features/todo/TodoIntent.h**：
                       // core 层不允许依赖 features（check-deps.py 会判违规，实测抓到过）。
                       // 解析规则属于待办自己的能力，由组合根注入才是正确的方向；
                       // core 这里只负责"把用户那句话递给解析器、拿回结果"，零判断。
                       std::function<bool(const QString &, QString *title, QDateTime *dueAt,
                                          QString *hint)> parseFn);

    Q_INVOKABLE QVariantList todos() const;
    Q_INVOKABLE QString addTodo(const QString &title, const QDateTime &dueAt);
    // T-925：让「待办页输入框」也能说人话，而不是固定 1 小时后。
    //   用户原话：「我在待办中说我1s后下班或者1分钟后下班，它显示都是一小时」。
    //   根因是 TodoPage.addFromInput() 里写死了 Date.now()+3600*1000，
    //   输入框里写的时间被整个忽略。解析能力本来就有（TodoIntent），
    //   只是没接到这条路上——所以这里暴露一个入口，走与对话完全相同的解析器，
    //   避免两处各写一套正则导致"对话里对、待办页不对"。
    //   返回 QString() 表示已建；非空为提示文案（解析不了时间/缺事由）。
    Q_INVOKABLE QString addTodoFromText(const QString &text);
    Q_INVOKABLE bool completeTodo(const QString &id);
    Q_INVOKABLE bool removeTodo(const QString &id);

signals:
    void currentPageChanged();
    void quitRequested();
    void todosChanged();
    // T-288：业务能力迁入后新增的三个"请求打开"信号
    void openSettingsRequested();
    void openFeaturesRequested();
    void openChatRequested();
    void openTodoRequested();
    void reminderChanged();

protected:
    // QAbstractNativeEventFilter：托盘图标的点击是以 Windows 消息
    // 投递到窗口的（kTrayCallbackMsg），Qt 不认识它，必须自己接。
    bool nativeEventFilter(const QByteArray &eventType, void *message, long *result) override;

private:
    void onTrayLeftClick();
    void onTrayRightClick();
    void showTrayMenu();
    void removeTrayIcon();

    // 总线转发：到点提醒 / 提醒被清除（原 PetEngine::onReminderPosted/Cleared）
    void onReminderPosted(const QString &id, const QString &title, const QString &body);
    void onReminderCleared(const QString &id);
    // T-934：任务完成通知（notificationPosted → notify，走抑制规则）
    void onNotificationPosted(const QString &extensionId, const QString &title, const QString &body);

    void showSystemNotification(const QString &title, const QString &body);

    // 品牌图标的**唯一取用处**（T-917）。
    // 窗口图标、任务栏图标、托盘图标必须来自同一份资源——三处各写一遍加载，
    // 迟早出现"换了 ico 但某处还是旧图"的情况，而那种不一致在界面上很难发现
    // （托盘和任务栏显示在不同位置，平时不会并排看）。
    // 返回 void* 而不是 HICON：本头文件不引入 <windows.h>（它会污染
    // min/max 等宏，与 STL 打架），实际类型由 .cpp 内部转换。
    static void *loadAppHIcon();

    QWindow *m_window = nullptr;
    QString m_currentPage;

    // T-288：订阅方指针（不持有所有权，总线与设置归 AppCore）
    CapabilityBus *m_bus = nullptr;
    SettingsStore *m_settings = nullptr;
    bool m_lastNotificationSuppressed = false;
    QString m_lastNotificationTitle;   // T-934：最近一次放行的通知标题（E25 判据）

    // 托盘状态（Win32 原生，故意不用 QSystemTrayIcon，理由见类注释）
    void *m_trayData = nullptr;   // NOTIFYICONDATAW*
    bool m_trayCreated = false;

    int m_todosRevision = 0;

    std::function<QVariantList()> m_todoList;
    std::function<QString(const QString &, const QDateTime &)> m_todoAdd;
    std::function<bool(const QString &)> m_todoComplete;
    std::function<bool(const QString &)> m_todoRemove;
    // T-926：自然语言解析（由组合根注入，core 不依赖 features）
    std::function<bool(const QString &, QString *, QDateTime *, QString *)> m_todoParse;

    // T-288 提醒状态（原 PetEngine）
    QString m_reminderTitle;
    QString m_reminderBody;
    QString m_reminderId;
    bool m_reminderVisible = false;
    std::function<void(const QString &)> m_reminderComplete;
};

} // namespace DeskMate

#endif // APPSHELL_H