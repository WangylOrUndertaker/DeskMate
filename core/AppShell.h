#ifndef APPSHELL_H
#define APPSHELL_H

#include <QObject>
#include <QAbstractNativeEventFilter>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QDateTime>

#include <functional>

class QWindow;

namespace DeskMate {

// 应用外壳：主窗口 + 托盘 + 导航状态。
//
// ── 为什么单独一个类，而不是塞进 PetEngine ────────────────────────
// T-286 起产品形态从「桌面宠物」改为「常驻主窗 + 托盘」。宠物那套
// （动画帧时钟、情绪状态机、窗口拖拽、点击穿透）与「一个正经的
// 桌面应用窗口」没有交集。把两者放进同一个类只会让
// 「这行代码到底为谁服务」变得不可判断（T-280/T-283 已经因此踩过两次）。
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
// 改为直接用 `Shell_NotifyIconW`（与 PetEngine::ensureTrayIcon 同一套做法，
// 那套已经在生产里跑了几轮）。代价是要自己处理窗口消息回调，
// 但换来的是零新增依赖。
class AppShell : public QObject, public QAbstractNativeEventFilter
{
    Q_OBJECT

    // 当前导航页（QML 侧据此决定显示哪个内容区）
    // 取值是对外承诺的字符串常量，不要用裸数字——加减页面时数字会错位。
    Q_PROPERTY(QString currentPage READ currentPage WRITE setCurrentPage NOTIFY currentPageChanged)

    // 待办列表变化计数：Q_INVOKABLE 不是可绑定属性，QML 靠监听
    // todosChanged 信号重新拉取。这里额外暴露一个计数器是为了让
    // 「列表变了」这件事在 QML 侧可绑定（比监听信号更好写）。
    Q_PROPERTY(int todosRevision READ todosRevision NOTIFY todosChanged)

public:
    explicit AppShell(QObject *parent = nullptr);
    ~AppShell() override;

    // 绑定 QML 根窗口。必须在窗口创建后调用一次。
    void attachWindow(QWindow *window);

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

    // ---- 供自测断言读取的实况（避免断言去猜 QML 内部状态）----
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
                       std::function<bool(const QString &)> removeFn);

    Q_INVOKABLE QVariantList todos() const;
    Q_INVOKABLE QString addTodo(const QString &title, const QDateTime &dueAt);
    Q_INVOKABLE bool completeTodo(const QString &id);
    Q_INVOKABLE bool removeTodo(const QString &id);

signals:
    void currentPageChanged();
    void quitRequested();
    void todosChanged();

protected:
    // QAbstractNativeEventFilter：托盘图标的点击是以 Windows 消息
    // 投递到窗口的（kTrayCallbackMsg），Qt 不认识它，必须自己接。
    bool nativeEventFilter(const QByteArray &eventType, void *message, long *result) override;

private:
    void onTrayLeftClick();
    void onTrayRightClick();
    void showTrayMenu();
    void removeTrayIcon();

    QWindow *m_window = nullptr;
    QString m_currentPage;

    // 托盘状态（Win32 原生，故意不用 QSystemTrayIcon，理由见类注释）
    void *m_trayData = nullptr;   // NOTIFYICONDATAW*
    bool m_trayCreated = false;

    int m_todosRevision = 0;

    std::function<QVariantList()> m_todoList;
    std::function<QString(const QString &, const QDateTime &)> m_todoAdd;
    std::function<bool(const QString &)> m_todoComplete;
    std::function<bool(const QString &)> m_todoRemove;
};

} // namespace DeskMate

#endif // APPSHELL_H