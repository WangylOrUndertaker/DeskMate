#ifndef PETENGINE_H
#define PETENGINE_H

#include <QObject>
#include <QJsonObject>
#include <QWindow>
#include <QPoint>
#include <functional>

#include "core/EmotionStateMachine.h"
#include "interfaces/INotificationSink.h"

namespace SpiritPet {

class CapabilityBus;
class ExtensionManager;
class SettingsStore;
class PetWindow;
class PetModel;
class PetAnimationController;
class SystemIntegrationWin;

// 宠物引擎（内核粘合层，需求单 11 章架构）。
//
// 职责：把状态机、动画控制器、能力总线、窗口行为粘合起来。
// 本类不包含任何 WorkBuddy 专用代码——任务数据一律经由 CapabilityBus 获取，
// 保证“删除 WorkBuddy 扩展后本体照常运行”（测试指南 H2）。
//
// 同时实现 INotificationSink：托盘图标由本类持有，系统通知以它为载体，
// 因此内核是通知出口的天然实现者（接口在 interfaces/，内核不依赖 integration/）。
//
// 设置面板相关：openSettings() 发出 openSettingsRequested 信号，
// 由 main.cpp 创建/显示 SettingsPanel 窗口；设置值的读写全部经由 SettingsStore。
class PetEngine : public QObject, public INotificationSink
{
    Q_OBJECT
    Q_PROPERTY(QString baseMoodName READ baseMoodName NOTIFY moodNamesChanged)
    Q_PROPERTY(QString overlayMoodName READ overlayMoodName NOTIFY moodNamesChanged)
    Q_PROPERTY(QString currentAnimation READ currentAnimation NOTIFY animationsChanged)
    Q_PROPERTY(QString overlayAnimation READ overlayAnimation NOTIFY animationsChanged)
    // 叠加动画重触发计数（T-908）：同一叠加态持续期内再次触发时 +1，QML 据此重播动画
    Q_PROPERTY(int overlayRetriggerCount READ overlayRetriggerCount NOTIFY animationsChanged)
    Q_PROPERTY(bool hasRunningTasks READ hasRunningTasks NOTIFY taskStateChanged)
    Q_PROPERTY(bool hasErroredTasks READ hasErroredTasks NOTIFY taskStateChanged)
    Q_PROPERTY(int runningCount READ runningCount NOTIFY taskStateChanged)
    Q_PROPERTY(int totalPercent READ totalPercent NOTIFY taskStateChanged)
    Q_PROPERTY(QString topTaskName READ topTaskName NOTIFY taskStateChanged)
    Q_PROPERTY(QString topTaskDetail READ topTaskDetail NOTIFY taskStateChanged)
    Q_PROPERTY(int topTaskPercent READ topTaskPercent NOTIFY taskStateChanged)
    Q_PROPERTY(QString topTaskEta READ topTaskEta NOTIFY taskStateChanged)
    Q_PROPERTY(bool clickThrough READ isClickThrough NOTIFY clickThroughChanged)
    // 到点提醒气泡（REQ-204）：非空时显示；提醒被清除后恢复为空
    Q_PROPERTY(QString reminderTitle READ reminderTitle NOTIFY reminderChanged)
    Q_PROPERTY(QString reminderBody READ reminderBody NOTIFY reminderChanged)
public:
    explicit PetEngine(CapabilityBus *bus,
                       ExtensionManager *extensions,
                       SettingsStore *settings,
                       QObject *parent = nullptr);
    ~PetEngine() override;

    // 注入宠物模型（皮肤/尺寸设置的应用对象）
    void setModel(PetModel *model);

    // QML 根窗口就绪后接入系统能力（置顶/任务栏隐藏/交互信号）
    void attachWindow(QWindow *window);

    // T-280：挂上气泡窗（BubbleWindow.qml 独立窗口）。
    // 气泡不再与宠物同窗，它的位置依赖宠物窗位置 + 屏幕可用区 + 自身尺寸，
    // 由本类统一摆放（铁律 4：QML 零业务逻辑）。窗口显示/隐藏与位置全在这里决定。
    void attachBubbleWindow(QWindow *bubbleWindow);

    // ---- QML 可读属性 ----
    QString baseMoodName() const;
    QString overlayMoodName() const;
    QString currentAnimation() const;
    QString overlayAnimation() const;
    int overlayRetriggerCount() const;
    bool hasRunningTasks() const { return m_hasRunning; }
    bool hasErroredTasks() const { return m_hasErrored; }
    int runningCount() const { return m_runningCount; }
    int totalPercent() const { return m_totalPercent; }
    QString topTaskName() const { return m_topTaskName; }
    QString topTaskDetail() const { return m_topTaskDetail; }
    int topTaskPercent() const { return m_topTaskPercent; }
    QString topTaskEta() const { return m_topTaskEta; }
    bool isClickThrough() const { return m_clickThrough; }
    QString reminderTitle() const { return m_reminderTitle; }
    QString reminderBody() const { return m_reminderBody; }

    // ---- QML 可调用方法 ----
    Q_INVOKABLE void simulateClickInteraction(); // 点击互动（QML 按下左键时转发）
    Q_INVOKABLE void triggerConfusedOverlay();   // 触发"困惑"叠加态（扩展经情绪回调调用，如 AI 回复出错）
    // T-236：cyclePetSize() 已删除。用户要求"大小切换砍掉，固定最小的尺寸再小一点"。
    // 鼠标穿透（仅供 selftest/E2E 验证窗口样式与通知抑制路径，不再暴露给右键菜单——T-910：
    // 穿透后鼠标点不到宠物，没有任何解除入口，用户会"再也选不中宠物"）
    Q_INVOKABLE void setClickThrough(bool on);
    Q_INVOKABLE void openSettings();            // 打开设置面板
    // 打开功能手册（T-277）。与 openSettings 同模式：只发信号，窗口由 app 层创建。
    // 单独一个入口而不是让 QML 直接调组合根，是因为右键菜单已经只认识 petEngine，
    // 为此改动菜单的依赖方向得不偿失。
    Q_INVOKABLE void openFeatures();
    Q_INVOKABLE void requestQuit();             // 退出宠物
    // 把宠物挪回主屏中央并持久化（T-908 "找回宠物"）。
    // 为什么必须有：窗口一旦跑到屏幕外（旧版本保存过越界位置、拔掉副屏、改分辨率），
    // 用户连右键菜单都点不到，只能去改配置文件——那等于没有自救手段。
    // 现在设置页里有按钮可调，命令通道也有 reset-position 供排查。
    Q_INVOKABLE void resetPositionToCenter();
    Q_INVOKABLE void dismissReminder();         // 收起当前提醒气泡（用户点击"知道了"）
    // 把当前提醒对应的**待办标记为完成**并收起气泡（T-281）。
    //
    // 与 dismissReminder 的区别是语义：dismiss 只说"这条提示别挡路了"，
    // complete 说的是"这件事我做完了"。用户点气泡上的"完成"要的是后者——
    // 如果只 dismiss，待办仍在列表里躺着，用户会以为自己点错了。
    //
    // 实现上引擎不认识待办：它只把 m_reminderId（postReminder 时带的来源 id）
    // 交给注入的回调，由能力层自己决定怎么处置。内核不 referencing features/todo，
    // 保持架构 R5（扩展可整体删除）。
    Q_INVOKABLE void completeReminder();

    // ---- 右键菜单（T-282）----
    // 菜单从 Popup 改成独立顶层窗口：Popup 的可用空间被父窗口夹死（宠物窗仅 85×85），
    // 5 项菜单装不下、被裁成 2 项（用户截图就是这个），而且必然盖住宠物本身。
    // 改为独立窗口后尺寸不受父窗口约束，位置由 layoutMenuWindow 避开宠物。
    void attachMenuWindow(QWindow *menuWindow);
    // 右键时调用：摆好位置再显示（顺序反了会看到菜单在 (0,0) 闪一帧）。
    Q_INVOKABLE void toggleMenuWindow();
    // 收起菜单。QML 侧与 C++ 侧（点别处）都走这里，收敛成一个出口。
    Q_INVOKABLE void dismissMenuWindow();
    bool isMenuVisible() const;
    // 应用级事件过滤器：菜单开着时，**点在菜单外面**的任何一次点击都要把菜单收起。
    // 为什么不用"失焦即关"：失焦只在窗口之间切换焦点时才发生。用户点桌面空白处、
    // 点宠物本体、点另一个同样置顶的无边框窗口时，焦点未必转移，菜单就会赖着不走
    // （用户原话：「菜单不要常驻，比如我点击其他地方你就消失就好」）。
    // 点在哪由坐标判定，比焦点可靠。声明放进头文件是因为 moc 需要它。
    bool eventFilter(QObject *watched, QEvent *event) override;
    // 菜单窗的几何快照（供命令通道 open-menu 回传、供自测断言）：
    // {visible, x, y, width, height, overlapsPet, insideScreen, itemCount}
    QJsonObject menuGeometryJson() const;

    // 自测用：直接取菜单窗指针，供 E28 比较它与宠物窗的 hwnd 是否不同。
    // 为什么不在 menuGeometryJson 里直接带上 hwnd：那是给命令通道用的对外契约，
    // 而 hwnd 是实现细节（换平台就没有了）。仅自测需要的诊断留在自测接口里。
    // 宠物窗的指针用已有的 window()。
    QWindow *menuWindowForTest() const { return m_menuWindow; }

    // ---- 拖拽（T-906）----
    // 位移计算在 C++ 用真实屏幕坐标，与窗口位置完全解耦。
    // QML 只在鼠标按下/移动/松开时转发，不参与任何位移计算（铁律 4：QML 零业务逻辑）。
    // 旧版在 QML 用 mouse.x/y（窗口局部坐标）算 delta，窗口一动参考系就漂移，
    // 导致"拖拽不跟手"（实测窗口只能追上光标位移的约 10%）。
    //
    // 光标来源可注入：默认读 QCursor::pos()；selftest 可注入确定性的位置序列，
    // 使算法可在沙箱内被验证（沙箱对 QCursor::setPos 的行为不稳定）。
    Q_INVOKABLE void beginDrag();               // 鼠标按下：记录光标与窗口起点
    Q_INVOKABLE void moveDrag();                // 鼠标移动：按屏幕坐标差移动窗口
    Q_INVOKABLE void endDrag();                 // 鼠标松开：持久化位置
    bool isDragging() const { return m_dragging; }
    // 注入光标位置提供器（selftest 用；传空恢复默认 QCursor::pos）
    void setCursorPositionProvider(std::function<QPoint()> provider);

    // 注入"完成待办"的处理者（T-281）：入参是 postReminder 时带来的来源 id。
    // 由组合根把 TodoExtension::complete 挂进来。引擎不 include features/todo，
    // 因此这条依赖方向是 组合根 → 引擎，而不是 引擎 → 扩展（架构 R5）。
    // 不注入时 completeReminder 退化为 dismissReminder（只收气泡不碰数据），
    // 保证没有待办扩展时点"完成"不会崩。
    void setReminderCompleteHandler(std::function<void(const QString &)> handler);

    // 退出前清理（供 main.cpp 在 aboutToQuit 时调用）：移除托盘图标并释放资源。
    // 必须在 QML 窗口销毁前调用，详见 main.cpp 中的析构顺序说明。
    void releaseTrayIcon();

    // ---- INotificationSink（T-105）----
    // 发送系统通知。抑制规则（任一命中即返回 false 且不产生任何视觉/声音）：
    //   ① 穿透模式开启（仅供自动化测试，UI 已无入口，T-910）；② 用户关闭"任务完成系统通知"开关。
    // 能力层/集成层通过 INotificationSink* 调用，不依赖 PetEngine。
    bool notify(const QString &title, const QString &body) override;
    // 供 selftest 断言：最近一次 notify 是否被抑制
    bool lastNotificationSuppressed() const { return m_lastNotificationSuppressed; }

    // ---- E2E 测试支撑（经本地命令通道调用，见 SingleInstanceGuard 命令协议）----
    // 返回运行状态 JSON：窗口几何/可见性/皮肤/尺寸/穿透/全屏隐藏/情绪/任务摘要/动画
    QJsonObject statusJson() const;
    // 在 GUI 线程内 grabWindow 并保存到 path；返回是否成功
    bool snapshotTo(const QString &path);

signals:
    void moodNamesChanged();
    void animationsChanged();
    void taskStateChanged();
    void clickThroughChanged();
    void notificationPosted(const QString &title, const QString &body);
    void reminderChanged();
    void openSettingsRequested();
    void openFeaturesRequested();   // T-277：功能手册页
    void quitRequested();

private slots:
    void onBusTasksChanged();
    void onReminderPosted(const QString &id, const QString &title, const QString &body);
    void onReminderCleared(const QString &id);

private:
    void refreshTaskState();
    void applyAutoStart();                      // 把设置中的自启标记写入注册表
    void showSystemNotification(const QString &title, const QString &body);
    void ensureTrayIcon();                      // 创建托盘图标（通知载体）

    bool m_lastNotificationSuppressed = false;

    CapabilityBus *m_bus = nullptr;
    ExtensionManager *m_extensions = nullptr;
    SettingsStore *m_settings = nullptr;

    EmotionStateMachine *m_state = nullptr;
    PetAnimationController *m_anim = nullptr;
    QWindow *m_window = nullptr;
    // T-280：气泡独立窗口。nullptr 表示未接入（气泡功能停用，宠物本体照常工作）。
    QWindow *m_bubbleWindow = nullptr;
    QWindow *m_menuWindow = nullptr;    // T-282：右键菜单独立窗
    PetModel *m_model = nullptr;
    SystemIntegrationWin *m_sys = nullptr;

    // Win32 NOTIFYICONDATAW 的不透明存储（完整类型定义在 .cpp 中，避免 windows.h 污染头文件）
    void *m_trayIconData = nullptr;
    bool m_trayIconCreated = false;

    bool m_clickThrough = false;
    bool m_hasRunning = false;
    bool m_hasErrored = false;
    int m_runningCount = 0;
    int m_totalPercent = 0;
    QString m_topTaskName;
    QString m_topTaskDetail;
    int m_topTaskPercent = 0;
    QString m_topTaskEta;

    // 任务完成通知：记录上一个运行中的任务名用于检测"完成"时刻
    QString m_lastRunningTaskName;

    // 到点提醒（REQ-204）：当前正在显示的提醒；空字符串表示无
    QString m_reminderId;
    QString m_reminderTitle;
    QString m_reminderBody;

    // 拖拽状态（T-906）
    bool m_dragging = false;
    QPoint m_dragPressCursor;     // 按下时光标屏幕坐标
    QPoint m_dragPressWindow;     // 按下时窗口屏幕坐标
    std::function<QPoint()> m_cursorProvider;   // 为空时用 QCursor::pos()
    std::function<void(const QString &)> m_reminderCompleteHandler;  // 为空时"完成"= 只收气泡

    // 屏幕边界约束（T-907 → T-908）：把窗口位置约束到**整窗完整落在屏幕可用区内**。
    // 旧版只保证"左上角附近有 kMinVisiblePx 可见"，宠物会被拖成屏幕边缘的一条缝，
    // 用户两次报"宠物找不到了"。用户要求"一定不能超过屏幕范围"，故改为整窗约束。
    // 实现只有一份，在 platform/WindowDragHelper::clampToScreen（原先两处各写一套且常量不同）。
    QPoint clampToScreen(const QPoint &pos) const;

    // T-280：把气泡窗摆到宠物旁边。
    // 规则（用户诉求是"别离太远"，故优先贴近）：
    //   ① 默认贴在宠物**正下方**，水平居中，间距 kBubbleGap；
    //   ② 下方放不下（会超出屏幕可用区底部）则翻到**正上方**；
    //   ③ 都放不下（宠物占满屏高，极端情况）则压在可行区内、保证完整可见；
    //   ④ 水平方向夹紧到屏幕可用区内。
    // 每次宠物移动 / 气泡尺寸变化都要重算，所以单独一个方法而不是内联。
    void layoutBubbleWindow();

    // 气泡与宠物之间的间距（像素）。用户截图里的问题是"离得很远"，
    // 这里取 4：气泡尾巴有 6px 向上凸出（ReminderBubble 的 rotation 小方块），
    // 4px 间距 + 6px 尾巴 = 视觉上尾巴尖几乎贴到宠物，但不重叠。
    static constexpr int kBubbleGap = 4;

    // ---- T-282：右键菜单窗的摆放 ----
    // 与气泡不同，**菜单不能贴边**——它比宠物大得多（约 168×160 vs 85×85），
    // 贴任何一边都会盖住宠物。用户明确要求"不要遮挡宠物"。
    //
    // 规则：按 右 → 左 → 下 → 上 的顺序，取第一个"与宠物矩形完全不重叠且完整落在
    // 屏幕可用区内"的方位。四个方位都不行（极端窄屏）才退回"右下方靠近但不重叠",
    // 仍不行则允许重叠——宁可挡住宠物也要让菜单完整可见，因为看不见的菜单等于没有。
    void layoutMenuWindow();
    // 菜单与宠物之间的间距：菜单太贴近宠物会让两者在视觉上粘成一团，
    // 8px 足够区分"这是两个东西"，又不至于远到看不出是从宠物上弹出的。
    static constexpr int kMenuGap = 8;
};

} // namespace SpiritPet

#endif // PETENGINE_H
