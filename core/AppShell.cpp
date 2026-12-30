#include "AppShell.h"
#include "interfaces/TextCatalog.h"
#include "interfaces/TextBridge.h"

#include "CapabilityBus.h"
#include "SettingsStore.h"
// T-926：**不要**在这里 include features/*。core 层不允许依赖 features
// （check-deps.py 会判违规）。待办的自然语言解析由组合根 core/AppCore.cpp
// 通过 setTodoSource 的回调注入，本文件只调用 m_todoParse。

#include <QWindow>
#include <QQuickItem>
#include <QQuickWindow>
#include <QGuiApplication>
#include <QIcon>
#include <QCoreApplication>
#include <QJsonArray>
#include <QRect>
#include <QDir>
#include <QDesktopServices>
#include <QUrl>
#include "platform/DataPaths.h"   // D-123：关于页打开日志目录（core→platform 允许）

#include <windows.h>
#include <shellapi.h>

namespace DeskMate {

namespace {
// 导航页标识。与 QML 里 page 值一一对应（改这里必须同步改 MainWindow.qml）。
const char *const kPageChat     = "chat";
const char *const kPageTodo     = "todo";
const char *const kPageFeatures = "features";
const char *const kPageSettings = "settings";

// 默认页 = 对话。理由：这是使用频率最高的入口，
// 用户点托盘打开窗口，最常见的意图是「跟它说句话」。
const char *const kDefaultPage = kPageChat;

// 托盘回调消息号。必须 >= WM_APP：WM_APP 之前的号段归系统，
// 占用会和系统消息撞车（PetEngine 用的也是 WM_APP+1，两者窗口不同，
// 各自独立接收，不冲突）。
constexpr UINT kTrayCallbackMsg = WM_APP + 1;

// 托盘菜单项 id。用连续小整数：菜单是一次性创建的，不需要持久化 id。
constexpr UINT kMenuShow = 40001;
constexpr UINT kMenuHide = 40002;
constexpr UINT kMenuQuit = 40003;

// 窗口/任务栏用的 QIcon。做成匿名命名空间的自由函数而不是成员：
// 返回类型 QIcon 是 QtGui 的类，写成成员就得在 AppShell.h 里 include <QIcon>
// 或前向声明（而前向声明的返回类型在调用点仍需完整定义，等于绕一圈又绕回来）。
QIcon appIconForWindow()
{
    // 走 qrc 里的 ico，而不是把 HICON 转 QIcon：
    // ① HICON → QIcon 需要 QtWinExtras（Qt5::WinExtras），本项目没链接它，
    //    为一处图标多引一个模块不值得；
    // ② QIcon 直接加载 .ico 会读**全部 10 档**并按 DPI 挑最合适的一档，
    //    比手工挑尺寸正确——任务栏在 125%/150% 缩放下要找 20/24/40 那些档。
    // 文件与 app.rc 里编进 exe 的是同一个 ui/assets/deskmate.ico。
    return QIcon(QStringLiteral(":/assets/deskmate.ico"));
}

} // namespace

AppShell::AppShell(QObject *parent)
    : QObject(parent)
    , m_currentPage(QString::fromLatin1(kDefaultPage))
{
}

AppShell::~AppShell()
{
    // 托盘图标必须在窗口销毁前移除：Explorer 持有窗口句柄做回调，
    // 窗口先销毁会留下悬空注册。
    removeTrayIcon();
}

void AppShell::attachWindow(QWindow *window)
{
    m_window = window;
    if (!m_window)
        return;

    // 主窗的窗口类型**只在 QML 里声明**（MainWindow.qml 的 flags 属性）。
    //
    // ⚠ 这里曾经有三行 setFlag(Qt::Tool, false) / setFlag(Qt::WindowStaysOnTopHint, false)
    // / setFlag(Qt::FramelessWindowHint, false)，**它们是有害的**（T-917 实测）：
    // 本函数在 engine.load() 之后调用，此时原生窗口已创建；Qt 对
    // QWindow::setFlag 的处理是「标记 flags 变化 → 销毁旧原生窗口 → 重建」。
    // 实测后果是进程里出现**两个 DeskMate 窗口**：
    //   hwnd=A exstyle=0x0    可见=0   ← 重建后的真窗口，但没被显示
    //   hwnd=B exstyle=0x80   可见=1   ← 残留的旧窗口，带 WS_EX_TOOLWINDOW
    // 于是任务栏里什么都没有（Tool 窗口不进任务栏），而界面上看着一切正常。
    //
    // 结论：**窗口显示之后不要再改 flags**。要改就改 QML 声明。

    // 窗口图标 = 任务栏图标 = 左上角标题栏图标（T-917）。
    //
    // 这三处**全都由 QWindow::setIcon 决定**：Qt 把 QIcon 交给平台层，
    // Windows 后端转成 WM_SETICON 的 ICON_BIG / ICON_SMALL 两个尺寸。
    // 不调用它时窗口**不会**自动沿用 exe 的文件图标——任务栏会显示
    // 一个通用默认图标，而 exe 在资源管理器里看着是对的，很容易以为没问题。
    //
    // 数据源与托盘共用同一份内嵌资源（ui/assets/app.rc），见 appIconForWindow()。
    m_window->setIcon(appIconForWindow());

    // 图标与 flags 都就位后再显示（QML 里是 visible: false）。
    // 这样不会出现"先按默认图标显示一帧、再换成品牌图标"的闪烁。
    m_window->show();
}

void AppShell::setBus(CapabilityBus *bus)
{
    if (m_bus == bus)
        return;
    m_bus = bus;
    if (!m_bus)
        return;
    // 到点提醒：总线只转发信号，表现层（这里）据此显示气泡。
    // 与 PetEngine 当年订阅的是同一对信号，所以链路行为不变。
    connect(m_bus, &CapabilityBus::reminderPosted,
            this, &AppShell::onReminderPosted);
    connect(m_bus, &CapabilityBus::reminderCleared,
            this, &AppShell::onReminderCleared);
    // T-934：任务完成通知。这条订阅在 T-288 删宠物时丢了（当时只迁了
    // reminder 一对），导致 notificationPosted 全仓零订阅、通知永不触发。
    connect(m_bus, &CapabilityBus::notificationPosted,
            this, &AppShell::onNotificationPosted);
}

void AppShell::setSettings(SettingsStore *settings)
{
    // 只保存指针，不在这里读开关：开关随时可能被用户在设置页改动，
    // 缓存一份就会出现"改了开关但通知仍按旧值抑制"。
    m_settings = settings;
}

void AppShell::onReminderPosted(const QString &id, const QString &title, const QString &body)
{
    m_reminderId = id;
    m_reminderTitle = title;
    m_reminderBody = body;
    m_reminderVisible = true;
    emit reminderChanged();
}

void AppShell::onReminderCleared(const QString &id)
{
    // 空 id = "把当前这条收掉"（用户点知道了/完成）。
    // 非空 id 且不是当前这条 = 别的提醒被清了，与本条无关，忽略。
    if (!id.isEmpty() && id != m_reminderId)
        return;
    m_reminderId.clear();
    m_reminderTitle.clear();
    m_reminderBody.clear();
    m_reminderVisible = false;
    emit reminderChanged();
}

void AppShell::onNotificationPosted(const QString &extensionId, const QString &title, const QString &body)
{
    Q_UNUSED(extensionId);
    Q_UNUSED(title);
    // T-934：总线通知统一经 notify() 走抑制规则（开关关 → 静默）。
    // balloon 的标题用 body（任务名/待办标题）——「任务完成」是类别，
    // 用户真正要看到的是「哪件事完成了」。E25 据此断言触发的是哪条待办。
    notify(body, Text::Shell::kDoneTitle);
}

bool AppShell::notify(const QString &title, const QString &body)
{
    // 抑制规则：用户在设置里关了"任务通知" → 不出声、不出图，
    // 但仍记录"被抑制了"，否则自测无法区分"没发通知"和"发了但被压掉"。
    const bool suppressed = m_settings && !m_settings->taskNotification();
    m_lastNotificationSuppressed = suppressed;
    if (suppressed)
        return false;
    m_lastNotificationTitle = title;   // T-934：E25 断言「真的触发了」的判据
    showSystemNotification(title, body);
    return true;
}

void AppShell::showSystemNotification(const QString &title, const QString &body)
{
    // 与托盘图标同一载体：Shell_NotifyIconW 的 balloon 必须挂在一个
    // 已登记的托盘条目上（NIM_MODIFY 找不到条目就什么都不做）。
    if (!m_trayCreated)
        return;

    auto *icon = static_cast<NOTIFYICONDATAW *>(m_trayData);
    if (!icon)
        return;

    NOTIFYICONDATAW notify = *icon;
    notify.uFlags = NIF_INFO;
    const std::wstring wTitle = title.toStdWString();
    const std::wstring wBody = body.toStdWString();
    wcsncpy_s(notify.szInfoTitle, wTitle.c_str(), _TRUNCATE);
    wcsncpy_s(notify.szInfo, wBody.c_str(), _TRUNCATE);
    notify.dwInfoFlags = NIIF_INFO;
    Shell_NotifyIconW(NIM_MODIFY, &notify);
}

void *AppShell::loadAppHIcon()
{
    // 品牌图标资源（ui/assets/app.rc → deskmate.ico）。
    //
    // ⚠ 必须按名称 "IDI_APPICON" 加载，不能用 MAKEINTRESOURCEW(1)（T-287 实测踩到）：
    // app.rc 写的是 `IDI_APPICON ICON "deskmate.ico"`，而 app.rc 没有 #define
    // IDI_APPICON —— 于是 rc.exe 把 IDI_APPICON 当成**字符串名**编进资源表。
    // 实际资源表里：RT_ICON 的 ID 是 1..N（各尺寸位图，由 .ico 自动展开），
    // 而 **RT_GROUP_ICON 的 ID 是名称 "IDI_APPICON"**，不是数字 1。
    // LoadImage 找 IMAGE_ICON 时查的是 RT_GROUP_ICON，所以 MAKEINTRESOURCEW(1)
    // 永远失败 → 静默退回系统默认图标 → 界面上是个白方块，而所有相关断言
    // 照样通过（它们只查"图标对象存在"，不查"是不是品牌图"）。
    //
    // ⚠ 尺寸必须按**托盘**的实际大小取，不能用 LR_DEFAULTSIZE（T-917 修）：
    // LR_DEFAULTSIZE 取的是 SM_CXICON/SM_CYICON = **32×32**（这是窗口图标
    // 和大图标的度量），而托盘图标要的是 SM_CXSMICON/SM_CYSMICON = 16×16
    // （高 DPI 下 20/24）。传 32×32 的 HICON 给 Shell_NotifyIconW 时，
    // Explorer 会自己把它缩到 16px——**缩放必然发虚**，而且这个模糊
    // 在 125%/150% 缩放的机器上更明显。
    // ico 里有 10 档（16/20/24/32/40/48/64/96/128/256），按度量取是精确命中，
    // 不缩放。
    const int trayCx = GetSystemMetrics(SM_CXSMICON);
    const int trayCy = GetSystemMetrics(SM_CYSMICON);
    HICON h = static_cast<HICON>(
        LoadImageW(GetModuleHandle(nullptr), L"IDI_APPICON", IMAGE_ICON,
                   trayCx, trayCy, LR_SHARED));
    if (!h) {
        // 名称没命中时再退一步试数字 ID：将来若给 app.rc 补上 #define，
        // 资源会变成数字 ID，那时两条路径都能命中。两种情况都试，
        // 避免"改了 rc 之后静默退回默认图标"。
        h = static_cast<HICON>(
            LoadImageW(GetModuleHandle(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON,
                       trayCx, trayCy, LR_SHARED));
    }
    if (!h) {
        // 托盘尺寸取不到时再退到系统度量：宁可模糊也不要白方块。
        h = static_cast<HICON>(
            LoadImageW(GetModuleHandle(nullptr), L"IDI_APPICON", IMAGE_ICON,
                       0, 0, LR_DEFAULTSIZE | LR_SHARED));
    }
    return h;
}

void AppShell::setupTray()
{
    if (m_trayCreated || !m_window)
        return;

    m_window->winId();   // 确保原生窗口已创建

    auto *icon = new NOTIFYICONDATAW();
    icon->cbSize = sizeof(NOTIFYICONDATAW);
    icon->hWnd = reinterpret_cast<HWND>(m_window->winId());
    icon->uID = 1;
    icon->uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    icon->uCallbackMessage = kTrayCallbackMsg;

    // 托盘图标：加载 exe 内嵌的品牌图标（ui/assets/app.rc）。
    //
    // ⚠ 这里**必须按名称加载，不能用 MAKEINTRESOURCEW(1)**（T-287 实测踩到）：
    // app.rc 写的是 `IDI_APPICON ICON "deskmate.ico"`，而 app.rc 没有 #define
    // IDI_APPICON —— 于是 rc.exe 把 IDI_APPICON 当成**字符串名**编进资源表。
    // 实际资源表里：RT_ICON 的 ID 是 1..7（各尺寸位图，由 .ico 自动展开），
    // 而 **RT_GROUP_ICON 的 ID 是名称 "IDI_APPICON"**，不是数字 1。
    // LoadImage 找 IMAGE_ICON 时查的是 RT_GROUP_ICON，所以 MAKEINTRESOURCEW(1)
    // 永远失败 → 静默退回系统默认图标 → 托盘里是个白方块，而
    // isTrayCreated() 依然返回 true（NIM_ADD 用的是回退图标，照样成功）。
    // 这个 bug 之前一直存在，是 T-287 新加的"内嵌图标可加载"断言才暴露出来的。
    const HICON appIcon = static_cast<HICON>(loadAppHIcon());
    icon->hIcon = appIcon ? appIcon : LoadIcon(nullptr, IDI_APPLICATION);

    wcscpy_s(icon->szTip, L"DeskMate");

    if (!Shell_NotifyIconW(NIM_ADD, icon)) {
        delete icon;
        return;
    }

    m_trayData = icon;
    m_trayCreated = true;

    // 注册原生事件过滤器：托盘图标的点击是以 Windows 消息形式
    // 投递到窗口的（kTrayCallbackMsg），Qt 不认识它，必须自己接。
    // 用 QAbstractNativeEventFilter 而不是子类化 WNDPROC：
    // 后者要替换窗口过程并处理还原，与 Qt 抢同一个窗口容易出错。
    if (auto *app = QCoreApplication::instance())
        app->installNativeEventFilter(this);
}

void AppShell::removeTrayIcon()
{
    if (!m_trayCreated)
        return;

    if (auto *app = QCoreApplication::instance())
        app->removeNativeEventFilter(this);

    auto *icon = static_cast<NOTIFYICONDATAW *>(m_trayData);
    if (icon) {
        Shell_NotifyIconW(NIM_DELETE, icon);
        delete icon;
        m_trayData = nullptr;
    }
    m_trayCreated = false;
}

bool AppShell::nativeEventFilter(const QByteArray &eventType, void *message, long *result)
{
    Q_UNUSED(eventType)
    Q_UNUSED(result)
    auto *msg = static_cast<MSG *>(message);
    if (!msg || msg->message != kTrayCallbackMsg)
        return false;

    // lParam 的低位是鼠标消息类型（与窗口消息同一套常量）。
    switch (LOWORD(msg->lParam)) {
    case WM_LBUTTONUP:
        onTrayLeftClick();
        break;
    case WM_RBUTTONUP:
        onTrayRightClick();
        break;
    default:
        break;
    }
    // 返回 true = 消息已被处理，不再往 Qt 里传。
    // 这个号段本来就是我们自己定的，Qt 侧没人认识，拦下是对的。
    return true;
}

void AppShell::onTrayLeftClick()
{
    toggleWindow();
}

void AppShell::onTrayRightClick()
{
    showTrayMenu();
}

void AppShell::showTrayMenu()
{
    if (!m_trayCreated || !m_window)
        return;

    HMENU menu = CreatePopupMenu();
    if (!menu)
        return;

    AppendMenuW(menu, MF_STRING, kMenuShow, TextBridge::t("#000418").toStdWString().c_str());
    AppendMenuW(menu, MF_STRING, kMenuHide, TextBridge::t("#000419").toStdWString().c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kMenuQuit, TextBridge::t("#000420").toStdWString().c_str());

    const HWND hwnd = reinterpret_cast<HWND>(m_window->winId());

    // 这两行是托盘右键菜单的经典必备操作，缺一个菜单就关不掉：
    //   SetForegroundWindow —— 让本窗口成为前台，菜单才会收到「点别处」的
    //                          取消消息；否则菜单会"粘"在屏幕上。
    //   PostMessage(WM_NULL) —— 菜单关闭后补一条空消息，把焦点状态还给系统。
    SetForegroundWindow(hwnd);

    POINT pt;
    GetCursorPos(&pt);

    // TPM_RETURNCMD：让 TrackPopupMenu 直接返回被选中的 id，
    // 而不是依赖 WM_COMMAND（我们的窗口没有 Qt 的菜单分发）。
    const UINT cmd = static_cast<UINT>(
        TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY,
                       pt.x, pt.y, 0, hwnd, nullptr));

    DestroyMenu(menu);
    PostMessage(hwnd, WM_NULL, 0, 0);

    switch (cmd) {
    case kMenuShow: showWindow(); break;
    case kMenuHide: hideWindow(); break;
    case kMenuQuit: requestQuit(); break;
    default: break;
    }
}

void AppShell::setCurrentPage(const QString &page)
{
    if (m_currentPage == page)
        return;

    // 白名单校验（T-288 步骤 3，E9 的判据）。
    //
    // 改之前这里是**裸赋值**：任何字符串都被接受。后果不是崩溃，是
    //「内容区一片空白」——MainWindow.qml 用 Loader 按页名拼 source，
    // 拼出 qrc:/qml/pages/__no_such_page__.qml 后 Loader 静默失败，
    // 而 status 里 page 字段照旧有值、shell 段照旧完整。
    // 触发途径不止一条：--page 命令行参数、命令通道、以及将来任何
    // 新增的调用点。
    //
    // 校验放在这里而不是 QML：QML 那边只能看到"加载失败了"，看不到
    //"这个页名本来就不该被设进来"。拦截要在入口。
    //
    // 用 pages() 而不是另写一份字符串清单：两份清单必然会在加页时走散，
    // 那时症状是"新页能显示但切不过去"或反之，都很难联想到这里。
    if (!pages().contains(page)) {
        qWarning().noquote() << "[DeskMate][shell] 忽略非法页名：" << page;
        return;
    }

    m_currentPage = page;
    emit currentPageChanged();
}

// T-999（D-116）：D-109 的 setChatBottomSettled 已删除（置底改为每次打开对话页触发）。

void AppShell::showWindow()
{
    if (!m_window)
        return;
    m_window->setVisible(true);
    // 只 setVisible 不够：窗口可能出现在其他窗口后面，
    // 用户会以为「点了托盘没反应」。必须显式请求激活。
    m_window->requestActivate();
    SetForegroundWindow(reinterpret_cast<HWND>(m_window->winId()));
}

void AppShell::hideWindow()
{
    if (m_window)
        m_window->setVisible(false);
}

void AppShell::toggleWindow()
{
    if (!m_window)
        return;
    if (m_window->isVisible())
        hideWindow();
    else
        showWindow();
}

void AppShell::hideToTray()
{
    hideWindow();
}

void AppShell::requestQuit()
{
    emit quitRequested();
}

bool AppShell::isWindowVisible() const
{
    return m_window && m_window->isVisible();
}

bool AppShell::isTrayCreated() const
{
    return m_trayCreated;
}

QString AppShell::trayTip() const
{
    auto *icon = static_cast<NOTIFYICONDATAW *>(m_trayData);
    if (!icon)
        return QString();
    return QString::fromWCharArray(icon->szTip);
}

int AppShell::trayIconWidth() const
{
    // 从 NOTIFYICONDATAW 里存的 HICON 反查实际像素宽度。
    // 为什么用 GetIconInfo 而不是"记一个成员变量"：
    // 记变量只能证明"我想要多大"，GetIconInfo 读的是**系统里那枚图标
    // 实际有多大**——两者不一致时（比如 LoadImage 静默挑错档位），
    // 只有后者能发现。
    auto *icon = static_cast<NOTIFYICONDATAW *>(m_trayData);
    if (!icon || !icon->hIcon)
        return 0;
    ICONINFO info{};
    if (!GetIconInfo(icon->hIcon, &info))
        return 0;
    BITMAP bmp{};
    int w = 0;
    if (info.hbmColor && GetObjectW(info.hbmColor, sizeof(bmp), &bmp))
        w = static_cast<int>(bmp.bmWidth);
    else if (info.hbmMask && GetObjectW(info.hbmMask, sizeof(bmp), &bmp))
        w = static_cast<int>(bmp.bmWidth);
    // 这两个位图是 GetIconInfo 新建的，必须自己删，否则每次调用漏两个 GDI 对象
    if (info.hbmColor)
        DeleteObject(info.hbmColor);
    if (info.hbmMask)
        DeleteObject(info.hbmMask);
    return w;
}

QStringList AppShell::pages() const
{
    return {QString::fromLatin1(kPageChat),
            QString::fromLatin1(kPageTodo),
            QString::fromLatin1(kPageFeatures),
            QString::fromLatin1(kPageSettings)};
}

void AppShell::setTodoSource(std::function<QVariantList()> listFn,
                             std::function<QString(const QString &, const QDateTime &)> addFn,
                             std::function<bool(const QString &)> completeFn,
                             std::function<bool(const QString &)> removeFn,
                             std::function<bool(const QString &, QString *, QDateTime *, QString *)> parseFn)
{
    m_todoList = std::move(listFn);
    m_todoAdd = std::move(addFn);
    m_todoComplete = std::move(completeFn);
    m_todoRemove = std::move(removeFn);
    m_todoParse = std::move(parseFn);
}

QVariantList AppShell::todos() const
{
    return m_todoList ? m_todoList() : QVariantList();
}

QString AppShell::addTodo(const QString &title, const QDateTime &dueAt)
{
    const QString id = m_todoAdd ? m_todoAdd(title, dueAt) : QString();
    if (!id.isEmpty()) {
        ++m_todosRevision;
        emit todosChanged();
    }
    return id;
}

QString AppShell::addTodoFromText(const QString &text)
{
    // T-925/T-926：待办页输入框的"说人话"入口。
    // **解析逻辑通过 m_todoParse 回调注入**（组合根在 core/AppCore.cpp 里接
    // features/todo 的实现）。这里不 include 任何 features 头文件——
    // core 依赖 features 会被 check-deps.py 判违规，而且方向本来也是错的：
    // "怎么说一句话算待办"是待办自己的能力，不是外壳的。
    const QString raw = text.trimmed();
    if (raw.isEmpty())
        return Text::Todo::kInputEmpty;

    if (!m_todoParse || !m_todoAdd)
        return Text::Todo::kNotWired;

    QString title;
    QDateTime dueAt;
    QString hint;
    // 返回 true 表示可以建；false 时 hint 是给用户的提示。
    // T-970：**无时间也是可建状态**——适配层对 NeedTime 已返回 true
    // 并留空 dueAt（见 app/TodoAdapter.cpp）。这里只处理"真的不能建"。
    if (!m_todoParse(raw, &title, &dueAt, &hint))
        return hint.isEmpty() ? Text::Todo::kParseFallback : hint;

    // title 兜底：解析器没抽到标题就用原文（不去掉任何字，宁可标题长一点，
    // 也不能因为"抽干了"而建出一条空待办）。
    if (title.trimmed().isEmpty())
        title = raw;

    // dueAt 无效 = 无期限，合法（用户：「没有时间就不管它」）。
    return addTodo(title.trimmed(), dueAt).isEmpty() ? Text::Todo::kSaveFailed
                                                     : QString();
}

bool AppShell::completeTodo(const QString &id)
{
    const bool ok = m_todoComplete ? m_todoComplete(id) : false;
    if (ok) {
        ++m_todosRevision;
        emit todosChanged();
    }
    return ok;
}

bool AppShell::removeTodo(const QString &id)
{
    const bool ok = m_todoRemove ? m_todoRemove(id) : false;
    if (ok) {
        ++m_todosRevision;
        emit todosChanged();
    }
    return ok;
}

// ---- T-288：从 PetEngine 迁入的业务能力 -------------------------

void AppShell::openSettings()
{
    // 先让主窗可见再发信号：用户从托盘菜单点「设置」时，主窗可能正缩在托盘里。
    // 只发信号不开窗，表现就是"点了没反应"。
    showWindow();
    setCurrentPage(QStringLiteral("settings"));
    emit openSettingsRequested();
}

void AppShell::openFeatures()
{
    showWindow();
    setCurrentPage(QStringLiteral("features"));
    emit openFeaturesRequested();
}

void AppShell::openChat()
{
    showWindow();
    setCurrentPage(QStringLiteral("chat"));
    emit openChatRequested();
}

void AppShell::openTodo()
{
    // T-970：与 openChat/openSettings/openFeatures 同构。
    // 待办页原来没有这个入口，自动化测试只能点导航（不稳定），
    // 导致"在错页面上验收"——见 AppShell.h 的说明。
    showWindow();
    setCurrentPage(QStringLiteral("todo"));
    emit openTodoRequested();
}

void AppShell::dismissReminder()
{
    if (!m_reminderVisible)
        return;
    m_reminderVisible = false;
    m_reminderTitle.clear();
    m_reminderBody.clear();
    m_reminderId.clear();
    emit reminderChanged();
}

void AppShell::completeReminder()
{
    // 「完成」要真的处理待办，不是只收气泡。
    // 这是 T-281 的判据：用户点「完成」后待办必须从列表消失；
    // 点「稍后」只是收气泡、数据不动。两者不能混。
    const QString id = m_reminderId;
    if (id.isEmpty()) {
        dismissReminder();
        return;
    }
    if (m_reminderComplete)
        m_reminderComplete(id);
    dismissReminder();
    // 待办被处理了，列表要刷新（QML 靠 todosChanged 重拉）
    ++m_todosRevision;
    emit todosChanged();
}

void AppShell::setReminderCompleteHandler(std::function<void(const QString &)> handler)
{
    m_reminderComplete = std::move(handler);
}

QJsonObject AppShell::statusJson() const
{
    QJsonObject root;
    root[QStringLiteral("app")] = QStringLiteral("DeskMate");
    root[QStringLiteral("version")] = QStringLiteral("0.4.0");

    // 窗口事实：几何 / 可见 / 原生句柄。
    // hwnd 供测试脚本用 Win32 API 断言窗口样式（E1/E2 原本靠它查 WS_EX_TOPMOST 等）。
    QJsonObject win;
    if (m_window) {
        const QRect g = m_window->geometry();
        QJsonObject geo;
        geo[QStringLiteral("x")] = g.x();
        geo[QStringLiteral("y")] = g.y();
        geo[QStringLiteral("width")] = g.width();
        geo[QStringLiteral("height")] = g.height();
        win[QStringLiteral("geometry")] = geo;
        win[QStringLiteral("visible")] = m_window->isVisible();
        win[QStringLiteral("hwnd")] = static_cast<qint64>(m_window->winId());
    } else {
        win[QStringLiteral("attached")] = false;
    }
    root[QStringLiteral("window")] = win;

    // 外壳自己的事实：当前页、托盘是否在、托盘提示文本。
    QJsonObject shell;
    shell[QStringLiteral("page")] = m_currentPage;
    shell[QStringLiteral("trayCreated")] = m_trayCreated;
    shell[QStringLiteral("trayTip")] = trayTip();
    shell[QStringLiteral("pages")] = QJsonArray::fromStringList(pages());
    root[QStringLiteral("shell")] = shell;

    // 提醒状态。字段名沿用宠物时代的 title/body/id 三件套，
    // 是为了让既有测试脚本（verify_todo_chain.py 等）不改判据就能继续用。
    QJsonObject rem;
    rem[QStringLiteral("visible")] = m_reminderVisible;
    if (m_reminderVisible) {
        rem[QStringLiteral("title")] = m_reminderTitle;
        rem[QStringLiteral("body")] = m_reminderBody;
        rem[QStringLiteral("id")] = m_reminderId;
    }
    root[QStringLiteral("reminder")] = rem;

    return root;
}

QJsonObject AppShell::reminderLayoutJson() const
{
    // 从 QML 根对象按 objectName 找那两个矩形，读它们的实际几何。
    //
    // 为什么不去问 QQuickItem 的布局系统「算出来应该是多少」：
    // 那等于在这里重写一遍 QML 的 anchors 规则，两套算出不同结果时
    // 无法判断谁错。这里读的是**渲染真正用的**那组数字（x/y/width/height），
    // 与截图里看到的完全一致。
    QJsonObject out;
    // ⚠ contentItem() 是 QQuickWindow 的成员，不是 QWindow 的。
    // 直接写 m_window->contentItem() 编译不过。
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    auto *rootItem = quickWin ? quickWin->contentItem() : nullptr;
    if (!rootItem) {
        out[QStringLiteral("available")] = false;
        return out;
    }

    // 搜索起点：直接在 **window 对象**上 findChildren，不走视觉树。
    //
    // 实测（T-288 三次踩坑）：
    //   · QWindow::contentItem() → QQuickRootItem，递归下来 **0 个 objectName**
    //   · 退一层取它的 childItems()[0] → QQuickRectangle，仍然 0 个
    // 视觉子项的挂载方式与 QObject 父子链不是一回事，靠视觉树找名字不可靠。
    // 而 QML 里每个 `objectName: "xxx"` 就是一个 QObject 属性，
    // 直接在 window 上按 QObject 树递归找，才和 QML 的声明方式对齐。
    //
    // 为什么不改成给 QML 项加 id 再用 rootObject->property("id")：
    // id 不是 QObject 属性，property() 读不到（QML id 只在 QML 作用域内可见）。
    // objectName 才是 C++/QML 之间唯一稳定的"这个控件叫什么"的约定。
    // 用 QObject* 作搜索范围：QQuickWindow 不是 QQuickItem，
    // 但它是这些 QML 项的 QObject 祖先，findChildren 只要求 QObject。
    QObject *scope = quickWin;
    if (!scope) {
        out[QStringLiteral("available")] = false;
        return out;
    }

    // 坐标参考系统一用 contentItem()（窗口可视区的原点）。
    // 三个矩形都换算到这里，数字之间才有可比性——直接比各自局部坐标
    // 会把「横幅在内容区坐标系里 x=8」误判成「横幅压在导航上」。
    QQuickItem *coordRoot = rootItem;
    auto findRect = [scope, coordRoot](const QString &name) -> QRectF {
        // findChildren 默认递归，页面里嵌的项同样能找（以后加新控件不用改这里）。
        const QList<QQuickItem *> hits = scope->findChildren<QQuickItem *>();
        for (QQuickItem *it : hits) {
            if (it->objectName() == name) {
                const QPointF tl = it->mapToItem(coordRoot, QPointF(0, 0));
                return QRectF(tl, QSizeF(it->width(), it->height()));
            }
        }
        return QRectF();
    };

    const QRectF banner = findRect(QStringLiteral("reminderBanner"));
    const QRectF content = findRect(QStringLiteral("contentArea"));
    const QRectF nav = findRect(QStringLiteral("navPane"));

    auto toJson = [](const QRectF &r) {
        QJsonObject o;
        o[QStringLiteral("x")] = r.x();
        o[QStringLiteral("y")] = r.y();
        o[QStringLiteral("width")] = r.width();
        o[QStringLiteral("height")] = r.height();
        return o;
    };

    out[QStringLiteral("available")] = !banner.isEmpty() && !content.isEmpty();
    out[QStringLiteral("banner")] = toJson(banner);
    out[QStringLiteral("content")] = toJson(content);
    out[QStringLiteral("nav")] = toJson(nav);

    // ⚠ 三个判据在"读不到几何"时必须返回 false，不能因为 banner 为空就 true。
    //
    // 这不是风格问题，是**假判据**：最早写成 `banner.isEmpty() || 条件`，
    // 结果 QML 根对象还没建好时 available=false、三个判据却全报 true，
    // 探针显示「不压导航 ✅、不重叠 ✅、未裁切 ✅」——三项全绿，而实际上
    // 一个字都没读到。这正是 E14 那次"永不满足的等待条件仍然 PASS"的同类问题：
    // 判据必须能失败，否则它不构成证据。
    const bool have = !banner.isEmpty() && !content.isEmpty();
    out[QStringLiteral("clearsNav")] =
        have && banner.left() >= nav.right();
    // 不与内容区重叠：横幅底边 <= 内容区顶边
    out[QStringLiteral("aboveContent")] =
        have && (content.isEmpty() || banner.bottom() <= content.top() + 0.5);
    // 横幅没有被压扁（高度不足则说明被裁掉了按钮行）
    out[QStringLiteral("notClipped")] = have && banner.height() >= 60.0;

    return out;
}

QJsonObject AppShell::scrollStateJson() const
{
    // D-90：读当前页 ScrollArea 的滚动几何。ScrollArea 暴露了只读属性
    // contentY/contentHeight/viewportHeight/atBottom/scrollable，这里按 objectName
    // 找到当前页那个 ScrollArea，读这些属性。规则仍在 QML，这里只读结果。
    QJsonObject out;
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    QObject *scope = quickWin;
    if (!scope) {
        out[QStringLiteral("available")] = false;
        return out;
    }

    // 当前页 → ScrollArea 的 objectName。
    const QString page = currentPage();
    QString target;
    if (page == QStringLiteral("chat")) target = QStringLiteral("msgList");
    else if (page == QStringLiteral("todo")) target = QStringLiteral("todoList");
    else if (page == QStringLiteral("features")) target = QStringLiteral("featureEntryList");
    else if (page == QStringLiteral("settings")) target = QStringLiteral("settingsScroll");

    out[QStringLiteral("page")] = page;
    if (target.isEmpty()) {
        out[QStringLiteral("available")] = false;
        return out;
    }

    // T-999：Loader 切页重建时旧页可能还没销毁（同 setChatInputForTest 先例），
    // findChildren 顺序不保证当前页在前 → 优先取可见的那个 ScrollArea。
    QQuickItem *area = nullptr;
    QQuickItem *fallback = nullptr;
    const QList<QQuickItem *> hits = scope->findChildren<QQuickItem *>();
    for (QQuickItem *it : hits) {
        if (it->objectName() == target) {
            if (it->isVisible()) { area = it; break; }
            if (!fallback) fallback = it;
        }
    }
    if (!area) area = fallback;
    if (!area) {
        out[QStringLiteral("available")] = false;
        return out;
    }

    // ScrollArea 的只读属性（QML property real/bool）。
    out[QStringLiteral("available")] = true;
    out[QStringLiteral("contentY")] = area->property("contentY").toDouble();
    out[QStringLiteral("contentHeight")] = area->property("contentHeight").toDouble();
    out[QStringLiteral("viewportHeight")] = area->property("viewportHeight").toDouble();
    out[QStringLiteral("atBottom")] = area->property("atBottom").toBool();
    out[QStringLiteral("scrollable")] = area->property("scrollable").toBool();
    // T-999（D-116）：滚动条可见性诊断——AppScrollBar 的 thumbOpacity（0=不可见），
    // 以及是否已滚到接近顶部（分页加载更早历史的触发条件）。
    out[QStringLiteral("thumbOpacity")] = area->property("thumbOpacity").toDouble();
    out[QStringLiteral("nearTop")] = area->property("nearTop").toBool();
    return out;
}

bool AppShell::scrollToForTest(double y)
{
    // D-90：测试用，把当前页 ScrollArea 滚到指定 contentY（模拟用户滚动）。
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) return false;
    const QString page = currentPage();
    QString target;
    if (page == QStringLiteral("chat")) target = QStringLiteral("msgList");
    else if (page == QStringLiteral("todo")) target = QStringLiteral("todoList");
    else if (page == QStringLiteral("features")) target = QStringLiteral("featureEntryList");
    else if (page == QStringLiteral("settings")) target = QStringLiteral("settingsScroll");
    if (target.isEmpty()) return false;
    // T-999：优先操作当前可见页的 ScrollArea，避免命中尚未销毁的旧页实例。
    QQuickItem *hit = nullptr;
    QQuickItem *fallback = nullptr;
    const QList<QQuickItem *> hits = quickWin->findChildren<QQuickItem *>();
    for (QQuickItem *it : hits) {
        if (it->objectName() == target) {
            if (it->isVisible()) { hit = it; break; }
            if (!fallback) fallback = it;
        }
    }
    if (!hit) hit = fallback;
    if (hit) {
        // 调 QML 的 scrollToForTest(y)（夹到合法范围）。
        QMetaObject::invokeMethod(hit, "scrollToForTest", Q_ARG(QVariant, y));
        return true;
    }
    return false;
}

bool AppShell::setChatInputForTest(const QString &text)
{
    // D-92：测试用，往对话页输入框写文本（触发 onTextChanged → /技能菜单）。
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) return false;
    const QList<QQuickItem *> hits = quickWin->findChildren<QQuickItem *>();
    // T-996：Loader 切页重建时旧 ChatPage 可能还没销毁（deleteLater 等事件循环），
    // 遍历顺序不保证当前页在前 → 优先取可见的那一个 chatInput。
    QQuickItem *fallback = nullptr;
    for (QQuickItem *it : hits) {
        if (it->objectName() == QStringLiteral("chatInput")) {
            if (it->isVisible()) {
                it->setProperty("text", text);
                return true;
            }
            if (!fallback) fallback = it;
        }
    }
    if (fallback) {
        fallback->setProperty("text", text);
        return true;
    }
    return false;
}

QJsonObject AppShell::skillMenuStateJson() const
{
    // D-92：读对话页 /技能菜单状态。规则仍在 QML，这里只读结果。
    QJsonObject out;
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) {
        out[QStringLiteral("available")] = false;
        return out;
    }
    out[QStringLiteral("available")] = true;
    out[QStringLiteral("page")] = currentPage();
    // ChatPage 根 Item 没有 objectName，但其 property 可读：遍历找含 skillMenuOpen 的项。
    // 注意：Loader 切页重建时旧的 ChatPage 可能还没被销毁（仍挂在窗口对象树下），
    // 且遍历顺序不保证当前页在前 → 优先取 visible 的那一项（当前生效的 ChatPage）。
    const QList<QQuickItem *> hits = quickWin->findChildren<QQuickItem *>();
    QQuickItem *chatPage = nullptr;
    QQuickItem *chatPageFallback = nullptr;
    for (QQuickItem *it : hits) {
        const QVariant open = it->property("skillMenuOpen");
        if (open.isValid()) {
            if (it->isVisible()) { chatPage = it; break; }
            if (!chatPageFallback) chatPageFallback = it;
        }
    }
    if (!chatPage) chatPage = chatPageFallback;
    if (chatPage) {
        out[QStringLiteral("pageVisible")] = chatPage->isVisible();
        out[QStringLiteral("pageCandidates")] = [&hits]() {
            int n = 0;
            for (QQuickItem *it : hits)
                if (it->property("skillMenuOpen").isValid()) ++n;
            return n;
        }();
        out[QStringLiteral("skillMenuOpen")] = chatPage->property("skillMenuOpen").toBool();
        out[QStringLiteral("skillCount")] = chatPage->property("skillList").toList().size();
        // T-996：固定高度规则（行高/最大行数/可见行数/列表高/菜单高）。
        // 规则仍在 QML，这里只读结果；断言"条数再多也不超过最大行数"。
        out[QStringLiteral("skillRowH")] = chatPage->property("skillRowH").toInt();
        out[QStringLiteral("skillMaxRows")] = chatPage->property("skillMaxRows").toInt();
        out[QStringLiteral("skillVisibleRows")] = chatPage->property("skillVisibleRows").toInt();
        out[QStringLiteral("skillListH")] = chatPage->property("skillListH").toDouble();
        out[QStringLiteral("skillMenuH")] = chatPage->property("skillMenuH").toDouble();
    }
    QQuickItem *inputFallback = nullptr;
    for (QQuickItem *it : hits) {
        if (it->objectName() == QStringLiteral("chatInput")) {
            if (it->isVisible()) {
                out[QStringLiteral("inputText")] = it->property("text").toString();
                inputFallback = nullptr;
                break;
            }
            if (!inputFallback) inputFallback = it;
        }
    }
    if (inputFallback && !out.contains(QStringLiteral("inputText")))
        out[QStringLiteral("inputText")] = inputFallback->property("text").toString();
    // T-996：菜单弹层实际渲染高度（objectName=skillMenuPopup 设在 Popup 上——
    // Popup 是 QObject 不是 QQuickItem，按 QObject 递归找；visible 时才是最终值）。
    // 同 chatPage：Loader 切页时旧 ChatPage 的 Popup 可能尚未销毁 → 优先取 visible 的。
    const QList<QObject *> objs = quickWin->findChildren<QObject *>();
    QObject *popup = nullptr;
    QObject *popupFallback = nullptr;
    for (QObject *o : objs) {
        if (o->objectName() == QStringLiteral("skillMenuPopup")) {
            if (o->property("visible").toBool()) { popup = o; break; }
            if (!popupFallback) popupFallback = o;
        }
    }
    if (!popup) popup = popupFallback;
    if (popup) {
        out[QStringLiteral("popupHeight")] = popup->property("height").toDouble();
        out[QStringLiteral("popupWidth")] = popup->property("width").toDouble();
        out[QStringLiteral("popupVisible")] = popup->property("visible").toBool();
    }
    // T-996：菜单内滚动区（objectName=skillMenuScroll，共享 ScrollArea，D-90/R9）。
    QObject *scroll = nullptr;
    QObject *scrollFallback = nullptr;
    for (QObject *o : objs) {
        if (o->objectName() == QStringLiteral("skillMenuScroll")) {
            QQuickItem *qi = qobject_cast<QQuickItem *>(o);
            if (qi && qi->isVisible()) { scroll = o; break; }
            if (!scrollFallback) scrollFallback = o;
        }
    }
    if (!scroll) scroll = scrollFallback;
    if (scroll) {
        out[QStringLiteral("scrollAvailable")] = true;
        out[QStringLiteral("scrollContentY")] = scroll->property("contentY").toDouble();
        out[QStringLiteral("scrollContentHeight")] = scroll->property("contentHeight").toDouble();
        out[QStringLiteral("scrollViewportHeight")] = scroll->property("viewportHeight").toDouble();
        out[QStringLiteral("scrollScrollable")] = scroll->property("scrollable").toBool();
    }
    return out;
}

bool AppShell::skillScrollToForTest(double y)
{
    // T-996：测试用，把 /技能菜单滚动区（objectName=skillMenuScroll）滚到指定 contentY。
    // 复用 ScrollArea.scrollToForTest(y)（夹到合法范围）；菜单未弹出/控件未创建时返回 false。
    // 注：Popup 的 contentItem 在 popupItem 下（是 QObject 子树，未必在 QQuickItem 直系），
    // 所以按 QObject 递归找（QQuickItem 也是 QObject，invokeMethod 同样可用）。
    // 同 chatPage：可能有旧页残留的同名项 → 优先取可见的 QQuickItem。
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) return false;
    const QList<QObject *> objs = quickWin->findChildren<QObject *>();
    QObject *fallback = nullptr;
    for (QObject *o : objs) {
        if (o->objectName() == QStringLiteral("skillMenuScroll")) {
            QQuickItem *qi = qobject_cast<QQuickItem *>(o);
            if (qi && qi->isVisible()) {
                QMetaObject::invokeMethod(o, "scrollToForTest", Q_ARG(QVariant, y));
                return true;
            }
            if (!fallback) fallback = o;
        }
    }
    if (fallback) {
        QMetaObject::invokeMethod(fallback, "scrollToForTest", Q_ARG(QVariant, y));
        return true;
    }
    return false;
}

bool AppShell::pickSkillForTest(int idx)
{
    // D-95 Ph3：测试用，调对话页 pickSkill(idx)（插入命令 chip）。
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) return false;
    const QList<QQuickItem *> hits = quickWin->findChildren<QQuickItem *>();
    // T-916：四页常驻（keepAlive）后对话页隐藏时仍在对象树里 → 优先当前可见的实例。
    QQuickItem *fallback = nullptr;
    for (QQuickItem *it : hits) {
        const QVariant open = it->property("skillMenuOpen");
        if (open.isValid()) {
            if (it->isVisible()) {
                QMetaObject::invokeMethod(it, "pickSkill", Q_ARG(QVariant, idx));
                return true;
            }
            if (!fallback) fallback = it;
        }
    }
    if (fallback) {
        QMetaObject::invokeMethod(fallback, "pickSkill", Q_ARG(QVariant, idx));
        return true;
    }
    return false;
}

QJsonObject AppShell::chipStateJson() const
{
    // D-95 Ph3：读对话页 chip 状态。规则仍在 QML，这里只读结果。
    QJsonObject out;
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) {
        out[QStringLiteral("available")] = false;
        return out;
    }
    out[QStringLiteral("available")] = true;
    const QList<QQuickItem *> hits = quickWin->findChildren<QQuickItem *>();
    // T-916：四页常驻后对话页隐藏时对象仍在树里 → 三项读数都优先当前可见实例。
    auto pickVisible = [&hits](const QString &objectName) -> QQuickItem * {
        QQuickItem *fb = nullptr;
        for (QQuickItem *it : hits) {
            if (it->objectName() != objectName) continue;
            if (it->isVisible()) return it;
            if (!fb) fb = it;
        }
        return fb;
    };
    QQuickItem *chipPage = nullptr, *chatFallback = nullptr;
    for (QQuickItem *it : hits) {
        const QVariant cmd = it->property("chipCommand");
        if (cmd.isValid()) {
            if (it->isVisible()) { chipPage = it; break; }
            if (!chatFallback) chatFallback = it;
        }
    }
    if (!chipPage) chipPage = chatFallback;
    if (chipPage) {
        const QVariant cmd = chipPage->property("chipCommand");
        out[QStringLiteral("chipCommand")] = cmd.toString();
        out[QStringLiteral("chipToolName")] = chipPage->property("chipToolName").toString();
        out[QStringLiteral("chipMissing")] = chipPage->property("chipMissing").toBool();
        out[QStringLiteral("chipVisible")] = !cmd.toString().isEmpty();
    }
    if (QQuickItem *inp = pickVisible(QStringLiteral("chatInput")))
        out[QStringLiteral("inputText")] = inp->property("text").toString();
    // chip 原子对象可见性（objectName=commandChip）
    if (QQuickItem *chipItem = pickVisible(QStringLiteral("commandChip")))
        out[QStringLiteral("chipItemVisible")] = chipItem->property("visible").toBool();
    return out;
}

namespace {
// T-916：找对话页根对象（含 skillMenuOpen 的那项；优先 visible）。
QQuickItem *findChatPageItem(QQuickWindow *win)
{
    QQuickItem *fallback = nullptr;
    const QList<QQuickItem *> hits = win->findChildren<QQuickItem *>();
    for (QQuickItem *it : hits) {
        if (it->property("skillMenuOpen").isValid()) {
            if (it->isVisible()) return it;
            if (!fallback) fallback = it;
        }
    }
    return fallback;
}
// T-1000（D-119）：沿视觉树（childItems）按 objectName 递归找项。
// Repeater 的 delegate 只挂在视觉树上（QObject 父不是 window），findChildren 找不到。
QQuickItem *findVisualByObjectName(QQuickItem *root, const QString &name)
{
    if (!root) return nullptr;
    if (root->objectName() == name) return root;
    const QList<QQuickItem *> kids = root->childItems();
    for (QQuickItem *c : kids) {
        if (QQuickItem *hit = findVisualByObjectName(c, name))
            return hit;
    }
    return nullptr;
}

// T-1024（D-134）：沿视觉树收集所有同名项（历史消息折叠卡片的步骤列表有多个实例）。
QList<QQuickItem *> findVisualsByObjectName(QQuickItem *root, const QString &name)
{
    QList<QQuickItem *> out;
    if (!root) return out;
    if (root->objectName() == name) out.append(root);
    const QList<QQuickItem *> kids = root->childItems();
    for (QQuickItem *c : kids)
        out += findVisualsByObjectName(c, name);
    return out;
}

// T-916：在 QObject 子树里按 objectName 找对象；preferVisible=true 时优先可见实例。
QObject *findByObjectName(QQuickWindow *win, const QString &name, bool preferVisible)
{
    QObject *fallback = nullptr;
    const QList<QObject *> objs = win->findChildren<QObject *>();
    for (QObject *o : objs) {
        if (o->objectName() != name) continue;
        if (!preferVisible) return o;
        QQuickItem *qi = qobject_cast<QQuickItem *>(o);
        if (qi && qi->isVisible()) return o;
        if (!fallback) fallback = o;
    }
    return fallback;
}
} // namespace

QJsonObject AppShell::chatUxStateJson() const
{
    // T-916（D-117）：对话页体验诊断快照（只读结果，规则仍在 QML）。
    QJsonObject out;
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) {
        out[QStringLiteral("available")] = false;
        return out;
    }
    out[QStringLiteral("available")] = true;
    out[QStringLiteral("page")] = currentPage();

    // ── 分页加载提示（olderHint）：是否常驻 / 此刻是否显示 ──
    QQuickItem *chatPage = findChatPageItem(quickWin);
    QObject *olderHint = findByObjectName(quickWin, QStringLiteral("olderHint"), true);
    out[QStringLiteral("olderHintFound")] = olderHint != nullptr;
    if (olderHint) {
        QQuickItem *qi = qobject_cast<QQuickItem *>(olderHint);
        out[QStringLiteral("olderHintVisible")] = qi ? qi->isVisible() : olderHint->property("visible").toBool();
        out[QStringLiteral("olderHintOpacity")] = olderHint->property("opacity").toDouble();
    }
    if (chatPage) {
        out[QStringLiteral("hasMoreOlder")] = chatPage->property("canLoadOlder").toBool();
        out[QStringLiteral("loadingOlder")] = chatPage->property("loadingOlder").toBool();
        out[QStringLiteral("initialBottomDone")] = chatPage->property("_initialBottomDone").toBool();
    }
    // 滚动位置 / nearTop（当前页是对话页时）
    QQuickItem *msgList = qobject_cast<QQuickItem *>(
        findByObjectName(quickWin, QStringLiteral("msgList"), true));
    if (msgList) {
        out[QStringLiteral("nearTop")] = msgList->property("nearTop").toBool();
        out[QStringLiteral("contentY")] = msgList->property("contentY").toDouble();
        out[QStringLiteral("contentHeight")] = msgList->property("contentHeight").toDouble();
        out[QStringLiteral("viewportHeight")] = msgList->property("viewportHeight").toDouble();
    }

    // ── 更多菜单（chatMoreMenu）/ 「更多」按钮（chatMoreBtn）──
    QObject *moreMenu = findByObjectName(quickWin, QStringLiteral("chatMoreMenu"), false);
    if (moreMenu) {
        out[QStringLiteral("moreMenuVisible")] = moreMenu->property("visible").toBool();
        out[QStringLiteral("moreMenuWidth")] = moreMenu->property("width").toDouble();
        out[QStringLiteral("moreMenuHeight")] = moreMenu->property("height").toDouble();
    }
    out[QStringLiteral("moreSearchItemFound")] =
        findChatPageItem(quickWin)
        && findByObjectName(quickWin, QStringLiteral("moreSearchItem"), false) != nullptr;
    QQuickItem *moreBtn = qobject_cast<QQuickItem *>(
        findByObjectName(quickWin, QStringLiteral("chatMoreBtn"), true));
    out[QStringLiteral("moreBtnFound")] = moreBtn != nullptr;
    if (moreBtn) {
        out[QStringLiteral("moreBtnVisible")] = moreBtn->isVisible();
        out[QStringLiteral("moreBtnWidth")] = moreBtn->width();
        out[QStringLiteral("moreBtnHeight")] = moreBtn->height();
        // T-916（D-117）：按钮图标必须是三点「more」（U+E918），不是放大镜。
        // IconGlyph 的 name/glyph/ready 都是 QML 属性，直接读运行期值（不读源码文本）。
        for (QQuickItem *child : moreBtn->childItems()) {
            if (!child->property("glyph").isValid())
                continue;
            out[QStringLiteral("moreBtnIconName")] = child->property("name").toString();
            out[QStringLiteral("moreBtnGlyph")] = child->property("glyph").toString();
            out[QStringLiteral("moreBtnGlyphReady")] = child->property("ready").toBool();
            break;
        }
    }
    // T-916（D-117）：更多菜单「搜索」项的文案与图标（文案=搜索，图标保持 search 不变）。
    QObject *moreItemIcon = findByObjectName(quickWin, QStringLiteral("moreSearchItemIcon"), false);
    if (moreItemIcon) {
        out[QStringLiteral("moreSearchItemIconName")] = moreItemIcon->property("name").toString();
        out[QStringLiteral("moreSearchItemIconGlyph")] = moreItemIcon->property("glyph").toString();
        out[QStringLiteral("moreSearchItemIconReady")] = moreItemIcon->property("ready").toBool();
    }
    QObject *moreItemText = findByObjectName(quickWin, QStringLiteral("moreSearchItemText"), false);
    if (moreItemText)
        out[QStringLiteral("moreSearchItemText")] = moreItemText->property("text").toString();
    // T-914（D-118）：更多菜单「会话列表」项
    QObject *moreSessItem = findByObjectName(quickWin, QStringLiteral("moreSessionsItem"), false);
    out[QStringLiteral("moreSessionItemFound")] = moreSessItem != nullptr;
    QObject *moreSessText = findByObjectName(quickWin, QStringLiteral("moreSessionsItemText"), false);
    if (moreSessText)
        out[QStringLiteral("moreSessionItemText")] = moreSessText->property("text").toString();

    // ── T-914（D-118）：会话面板（chatSessionPanel）──
    QObject *sessPanel = findByObjectName(quickWin, QStringLiteral("chatSessionPanel"), false);
    out[QStringLiteral("sessionPanelFound")] = sessPanel != nullptr;
    if (sessPanel) {
        out[QStringLiteral("sessionPanelVisible")] = sessPanel->property("visible").toBool();
        out[QStringLiteral("sessionPanelWidth")] = sessPanel->property("width").toDouble();
        out[QStringLiteral("sessionPanelHeight")] = sessPanel->property("height").toDouble();
        out[QStringLiteral("sessionPanelX")] = sessPanel->property("x").toDouble();
        out[QStringLiteral("sessionListCount")] = sessPanel->property("listCount").toInt();
        out[QStringLiteral("sessionListEmpty")] = sessPanel->property("emptyState").toBool();
        out[QStringLiteral("sessionEmptyText")] = sessPanel->property("emptyText").toString();
        out[QStringLiteral("sessionSearching")] = sessPanel->property("searching").toBool();
        out[QStringLiteral("sessionKeyword")] = sessPanel->property("keywordText").toString();
        out[QStringLiteral("sessionRenameOpen")] = sessPanel->property("renameOpen").toBool();
        out[QStringLiteral("sessionRenameText")] = sessPanel->property("renameText").toString();
        out[QStringLiteral("sessionRenameTargetId")] = sessPanel->property("renameTargetId").toString();
        out[QStringLiteral("sessionDeleteTargetId")] = sessPanel->property("deleteTargetId").toString();
        out[QStringLiteral("sessionDeleteTargetTitle")] = sessPanel->property("deleteTargetTitle").toString();
        out[QStringLiteral("sessionDeleteTargetCount")] = sessPanel->property("deleteTargetCount").toInt();
        out[QStringLiteral("sessionDeleteConfirmVisible")] =
            sessPanel->property("deleteConfirmVisible").toBool();
        out[QStringLiteral("sessionActiveId")] = sessPanel->property("activeId").toString();
        out[QStringLiteral("sessionActiveTitle")] = sessPanel->property("activeTitleText").toString();
        // 列表项快照（只含元数据：标题/条数/是否当前/摘要；不含正文）
        const QVariantList shown = sessPanel->property("searching").toBool()
            ? sessPanel->property("searchResults").toList()
            : sessPanel->property("items").toList();
        QJsonArray listArr;
        for (const QVariant &v : shown) {
            const QVariantMap m = v.toMap();
            QJsonObject o;
            o[QStringLiteral("id")] = m.value(QStringLiteral("id")).toString();
            o[QStringLiteral("title")] = m.value(QStringLiteral("title")).toString();
            o[QStringLiteral("count")] = m.value(QStringLiteral("count")).toInt();
            o[QStringLiteral("active")] = m.value(QStringLiteral("active")).toBool();
            o[QStringLiteral("updatedLabel")] = m.value(QStringLiteral("updatedLabel")).toString();
            o[QStringLiteral("titleMatch")] = m.value(QStringLiteral("titleMatch")).toBool();
            o[QStringLiteral("matchCount")] = m.value(QStringLiteral("matchCount")).toInt();
            o[QStringLiteral("firstIndex")] = m.value(QStringLiteral("firstIndex")).toInt();
            o[QStringLiteral("snippet")] = m.value(QStringLiteral("snippet")).toString();
            listArr.append(o);
        }
        out[QStringLiteral("sessionListItems")] = listArr;
    }

    // ── 搜索弹窗（chatSearchDialog）──
    QObject *dlg = findByObjectName(quickWin, QStringLiteral("chatSearchDialog"), false);
    out[QStringLiteral("searchDialogFound")] = dlg != nullptr;
    if (dlg) {
        out[QStringLiteral("searchDialogVisible")] = dlg->property("visible").toBool();
        out[QStringLiteral("searchDialogWidth")] = dlg->property("width").toDouble();
        out[QStringLiteral("searchDialogHeight")] = dlg->property("height").toDouble();
        out[QStringLiteral("searchResultCount")] = dlg->property("resultCount").toInt();
        out[QStringLiteral("searchDateInvalid")] = dlg->property("dateInvalid").toBool();
        out[QStringLiteral("searchSearched")] = dlg->property("searched").toBool();
        out[QStringLiteral("searchKeyword")] = dlg->property("keywordText").toString();
        out[QStringLiteral("searchFrom")] = dlg->property("fromText").toString();
        out[QStringLiteral("searchTo")] = dlg->property("toText").toString();
    }
    QQuickItem *resScroll = qobject_cast<QQuickItem *>(
        findByObjectName(quickWin, QStringLiteral("chatSearchResults"), false));
    if (resScroll) {
        out[QStringLiteral("searchResultsScrollable")] = resScroll->property("scrollable").toBool();
        out[QStringLiteral("searchResultsContentHeight")] = resScroll->property("contentHeight").toDouble();
    }

    // ── 定位高亮（对话页根属性 highlightIndex）──
    if (chatPage) {
        out[QStringLiteral("highlightIndex")] = chatPage->property("highlightIndex").toInt();
        out[QStringLiteral("highlightRow")] = chatPage->property("highlightRow").toInt();
    }

    // ── 工具上限提示条 / 输入框草稿（keepAlive 切页保留草稿）──
    QObject *limitBar = findByObjectName(quickWin, QStringLiteral("toolLimitBar"), true);
    out[QStringLiteral("toolLimitBarFound")] = limitBar != nullptr;
    if (limitBar) {
        QQuickItem *qi = qobject_cast<QQuickItem *>(limitBar);
        out[QStringLiteral("toolLimitBarVisible")] =
            qi ? qi->isVisible() : limitBar->property("visible").toBool();
    }
    QObject *limitText = findByObjectName(quickWin, QStringLiteral("toolLimitText"), true);
    if (limitText)
        out[QStringLiteral("toolLimitText")] = limitText->property("text").toString();
    // ── T-1039（D-143）：错误条文本（主提示 + 建议）只读快照 ──
    QObject *errBarText = findByObjectName(quickWin, QStringLiteral("errorBarText"), false);
    out[QStringLiteral("errorBarTextFound")] = errBarText != nullptr;
    if (errBarText) {
        out[QStringLiteral("errorBarText")] = errBarText->property("text").toString();
        // 错误条容器（Text 的视觉父项）的可见性由 text.length > 0 绑定决定。
        QQuickItem *errBar = qobject_cast<QQuickItem *>(errBarText->parent());
        out[QStringLiteral("errorBarVisible")] =
            errBar ? errBar->isVisible() : errBarText->property("visible").toBool();
    }
    QObject *chatInput = findByObjectName(quickWin, QStringLiteral("chatInput"), true);
    if (chatInput)
        out[QStringLiteral("inputText")] = chatInput->property("text").toString();
    // ── T-1000（D-119）：待发附件/图片、拖放态、输入区高度 ──
    if (chatPage) {
        const QVariantList pImgs = chatPage->property("pendingImages").toList();
        const QVariantList pFiles = chatPage->property("pendingFiles").toList();
        QStringList imgPaths;
        for (const QVariant &v : pImgs)
            imgPaths << v.toString();
        QJsonArray imgArr;
        for (const QString &s : imgPaths)
            imgArr.append(s);
        QJsonArray fileArr;
        for (const QVariant &v : pFiles) {
            const QVariantMap m = v.toMap();
            QJsonObject o;
            o[QStringLiteral("path")] = m.value(QStringLiteral("path")).toString();
            o[QStringLiteral("name")] = m.value(QStringLiteral("name")).toString();
            o[QStringLiteral("kind")] = m.value(QStringLiteral("kind")).toString();
            o[QStringLiteral("size")] = m.value(QStringLiteral("size")).toDouble();
            o[QStringLiteral("isDir")] = m.value(QStringLiteral("isDir")).toBool();
            fileArr.append(o);
        }
        out[QStringLiteral("pendingImageCount")] = pImgs.size();
        out[QStringLiteral("pendingImagePaths")] = imgArr;
        out[QStringLiteral("pendingFileCount")] = pFiles.size();
        out[QStringLiteral("pendingFiles")] = fileArr;
        out[QStringLiteral("pendingHasFiles")] = chatPage->property("hasPending").toBool();
        out[QStringLiteral("maxImages")] = chatPage->property("maxImages").toInt();
        out[QStringLiteral("maxAttachFiles")] = chatPage->property("maxAttachFiles").toInt();
        out[QStringLiteral("dropActive")] = chatPage->property("dropActive").toBool();
        out[QStringLiteral("pasteHint")] = chatPage->property("pasteHint").toString();
        out[QStringLiteral("inputAreaHeight")] = chatPage->property("inputAreaH").toDouble();
        out[QStringLiteral("pendingStripVisible")] =
            chatPage->property("pendingImages").toList().size() > 0;
    }
    QObject *inputAreaItem = findByObjectName(quickWin, QStringLiteral("chatInputArea"), true);
    out[QStringLiteral("inputAreaFound")] = inputAreaItem != nullptr;
    if (inputAreaItem) {
        QQuickItem *qi = qobject_cast<QQuickItem *>(inputAreaItem);
        out[QStringLiteral("inputAreaActualHeight")] = qi ? qi->height() : inputAreaItem->property("height").toDouble();
    }
    QObject *dropAreaItem = findByObjectName(quickWin, QStringLiteral("chatDropArea"), false);
    out[QStringLiteral("dropAreaFound")] = dropAreaItem != nullptr;
    if (dropAreaItem) {
        QQuickItem *qi = qobject_cast<QQuickItem *>(dropAreaItem);
        out[QStringLiteral("dropAreaWidth")] = qi ? qi->width() : dropAreaItem->property("width").toDouble();
        out[QStringLiteral("dropAreaHeight")] = qi ? qi->height() : dropAreaItem->property("height").toDouble();
    }
    // T-1000（D-119）：气泡附件 chip 由 Repeater delegate 生成，delegate 只挂在视觉树上
    //（QObject 父节点不是 window）→ 必须沿 childItems() 递归找，findChildren<QObject*> 找不到。
    out[QStringLiteral("bubbleFilesFound")] =
        findVisualByObjectName(quickWin->contentItem(), QStringLiteral("bubbleFiles_0")) != nullptr;

    // 诊断：对话页实例数（keepAlive 后切页不应重建 → 恒为 1）
    {
        int n = 0;
        for (QQuickItem *it : quickWin->findChildren<QQuickItem *>())
            if (it->property("skillMenuOpen").isValid())
                ++n;
        out[QStringLiteral("chatPageInstances")] = n;
    }

    // ── T-1022（D-132）：流式区限高可滚 / 「思考中」面板 / 输入区在窗口内 ──
    // 只读结果：高度上限与收起逻辑仍在 QML，这里只读几何与显隐供断言核对。
    out[QStringLiteral("windowHeight")] = quickWin->height();
    if (chatPage) {
        out[QStringLiteral("streamMaxH")] = chatPage->property("streamMaxH").toDouble();
        out[QStringLiteral("pageHeight")] = chatPage->property("height").toDouble();
    }
    QQuickItem *streamRowItem = qobject_cast<QQuickItem *>(
        findByObjectName(quickWin, QStringLiteral("streamRow"), true));
    out[QStringLiteral("streamRowFound")] = streamRowItem != nullptr;
    if (streamRowItem) {
        out[QStringLiteral("streamRowVisible")] = streamRowItem->isVisible();
        out[QStringLiteral("streamRowHeight")] = streamRowItem->height();
        out[QStringLiteral("streamRowHasThinking")] = streamRowItem->property("hasThinking").toBool();
        out[QStringLiteral("streamRowHasAnswer")] = streamRowItem->property("hasAnswer").toBool();
    }
    QObject *streamScrollObj = findByObjectName(quickWin, QStringLiteral("streamingScroll"), true);
    out[QStringLiteral("streamScrollFound")] = streamScrollObj != nullptr;
    if (streamScrollObj) {
        out[QStringLiteral("streamScrollable")] = streamScrollObj->property("scrollable").toBool();
        out[QStringLiteral("streamScrollContentH")] = streamScrollObj->property("contentHeight").toDouble();
        out[QStringLiteral("streamScrollViewportH")] = streamScrollObj->property("viewportHeight").toDouble();
    }
    QObject *thinkPanel = findByObjectName(quickWin, QStringLiteral("streamThinkPanel"), true);
    out[QStringLiteral("streamThinkFound")] = thinkPanel != nullptr;
    if (thinkPanel) {
        QQuickItem *tqi = qobject_cast<QQuickItem *>(thinkPanel);
        out[QStringLiteral("streamThinkVisible")] =
            tqi ? tqi->isVisible() : thinkPanel->property("visible").toBool();
        out[QStringLiteral("streamThinkHeight")] = thinkPanel->property("height").toDouble();
        out[QStringLiteral("streamThinkCollapsed")] = thinkPanel->property("collapsed").toBool();
    }
    // T-1024（D-134）：步骤时间线诊断（流式 + 历史卡片；只读结果，规则仍在 QML）。
    QObject *stepList = findByObjectName(quickWin, QStringLiteral("streamStepList"), true);
    out[QStringLiteral("streamStepListFound")] = stepList != nullptr;
    if (stepList) {
        out[QStringLiteral("streamStepCount")] = stepList->property("stepCount").toInt();
        out[QStringLiteral("streamStepsGroupCollapsed")] = stepList->property("groupCollapsed").toBool();
        QQuickItem *sli = qobject_cast<QQuickItem *>(stepList);
        out[QStringLiteral("streamStepListVisible")] = sli ? sli->isVisible()
                                                           : stepList->property("visible").toBool();
        out[QStringLiteral("streamStepListHeight")] = sli ? sli->height() : 0.0;
    }
    QObject *stepRows = findByObjectName(quickWin, QStringLiteral("streamStepRows"), true);
    out[QStringLiteral("streamStepRowsFound")] = stepRows != nullptr;
    if (stepRows) {
        out[QStringLiteral("streamStepRowsVisible")] = stepRows->property("visible").toBool();
        out[QStringLiteral("streamStepRowCount")] = stepRows->property("rowCount").toInt();
    }
    if (chatPage) {
        out[QStringLiteral("streamStepsUserToggled")] =
            chatPage->property("streamStepsUserToggled").toBool();
        QVariant cnt;
        if (QMetaObject::invokeMethod(chatPage, "streamExpandedStepCount", Qt::DirectConnection,
                                      Q_RETURN_ARG(QVariant, cnt)))
            out[QStringLiteral("streamStepExpandedCount")] = cnt.toInt();
    }
    // 历史卡片步骤列表：metaStepList 在每条 assistant 消息的折叠卡片内（Repeater 内视觉树）。
    {
        const QList<QQuickItem *> metas =
            findVisualsByObjectName(quickWin->contentItem(), QStringLiteral("metaStepList"));
        out[QStringLiteral("histStepListCount")] = metas.size();
        QQuickItem *firstVis = nullptr;
        for (QQuickItem *m : metas) {
            if (m->isVisible()) { firstVis = m; break; }
        }
        out[QStringLiteral("histStepVisible")] = firstVis != nullptr;
        // stepCount 是只读绑定（= steps.length），卡片折叠时也取第一个存在的列表。
        QQuickItem *firstAny = !metas.isEmpty() ? metas.first() : nullptr;
        if (firstAny) {
            out[QStringLiteral("histStepCount")] = firstAny->property("stepCount").toInt();
            out[QStringLiteral("histStepHeight")] = firstAny->height();
        }
    }
    QObject *streamAnswerText = findByObjectName(quickWin, QStringLiteral("streamingText"), true);
    out[QStringLiteral("streamAnswerFound")] = streamAnswerText != nullptr;
    if (streamAnswerText)
        out[QStringLiteral("streamAnswerLen")] =
            streamAnswerText->property("text").toString().size();
    if (QQuickItem *iai = qobject_cast<QQuickItem *>(
            findByObjectName(quickWin, QStringLiteral("chatInputArea"), true))) {
        const QPointF tl = iai->mapToScene(QPointF(0, 0));
        out[QStringLiteral("inputAreaTop")] = tl.y();
        out[QStringLiteral("inputAreaBottom")] = tl.y() + iai->height();
        out[QStringLiteral("inputAreaInWindow")] =
            iai->isVisible() && tl.y() >= 0 && tl.y() + iai->height() <= quickWin->height() + 1.0;
    }
    return out;
}

// T-1022（D-132）：测试用——设置流式「思考中」面板收起/展开（等价点面板标题行）。
bool AppShell::chatStreamThinkForTest(bool collapsed)
{
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) return false;
    QQuickItem *chatPage = findChatPageItem(quickWin);
    if (!chatPage) return false;
    chatPage->setProperty("streamThinkCollapsed", collapsed);
    return true;
}

// T-1024（D-134）：测试用——设置流式步骤组展开/收起（等价点组标题行）。
bool AppShell::chatStreamStepsForTest(bool open)
{
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) return false;
    QQuickItem *chatPage = findChatPageItem(quickWin);
    if (!chatPage) return false;
    return QMetaObject::invokeMethod(chatPage, "setStreamStepsUserOpen", Qt::DirectConnection,
                                     Q_ARG(QVariant, QVariant(open)));
}

// T-916（D-117）：测试用——打开/关闭「更多」菜单（等价点 chatMoreBtn / 点空白收起）。
bool AppShell::chatMoreOpenForTest(bool open)
{
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) return false;
    if (open) {
        QQuickItem *chatPage = findChatPageItem(quickWin);
        if (!chatPage) return false;
        return QMetaObject::invokeMethod(chatPage, "openMoreMenu", Qt::DirectConnection);
    }
    QObject *menu = findByObjectName(quickWin, QStringLiteral("chatMoreMenu"), false);
    if (!menu) return false;
    return QMetaObject::invokeMethod(menu, "close", Qt::DirectConnection);
}

bool AppShell::chatSearchOpenForTest(bool open)
{
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) return false;
    QObject *dlg = findByObjectName(quickWin, QStringLiteral("chatSearchDialog"), false);
    if (!dlg) return false;
    if (open)
        return QMetaObject::invokeMethod(dlg, "openDialog", Qt::DirectConnection);
    return QMetaObject::invokeMethod(dlg, "close", Qt::DirectConnection);
}

bool AppShell::chatSearchForTest(const QString &keyword, const QString &fromDate,
                                 const QString &toDate)
{
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) return false;
    QObject *dlg = findByObjectName(quickWin, QStringLiteral("chatSearchDialog"), false);
    if (!dlg) return false;
    return QMetaObject::invokeMethod(dlg, "searchForTest", Qt::DirectConnection,
                                     Q_ARG(QVariant, keyword), Q_ARG(QVariant, fromDate),
                                     Q_ARG(QVariant, toDate));
}

bool AppShell::chatSearchPickForTest(int resultIndex)
{
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) return false;
    QObject *dlg = findByObjectName(quickWin, QStringLiteral("chatSearchDialog"), false);
    if (!dlg) return false;
    return QMetaObject::invokeMethod(dlg, "activateResult", Qt::DirectConnection,
                                     Q_ARG(QVariant, resultIndex));
}

// ---- D-123 / T-1013：设置页改版诊断与测试驱动 ----
// 模式同 chatUxStateJson：规则仍在 QML，这里只读结果/等价驱动用户操作。
QJsonObject AppShell::settingsUxStateJson() const
{
    QJsonObject out;
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) {
        out[QStringLiteral("available")] = false;
        return out;
    }
    out[QStringLiteral("available")] = true;
    QObject *page = findByObjectName(quickWin, QStringLiteral("settingsPage"), false);
    if (!page) {
        out[QStringLiteral("pageFound")] = false;
        return out;
    }
    out[QStringLiteral("pageFound")] = true;
    out[QStringLiteral("category")] = page->property("currentCategory").toString();
    out[QStringLiteral("searchText")] = page->property("searchText").toString();
    out[QStringLiteral("matchCount")] = page->property("searchMatchCount").toInt();
    out[QStringLiteral("iconRail")] = page->property("iconRail").toBool();
    out[QStringLiteral("navWidth")] = page->property("navWidthActual").toInt();
    out[QStringLiteral("editKind")] = page->property("editKind").toString();
    out[QStringLiteral("editOpen")] = page->property("editOpen").toBool();
    out[QStringLiteral("editDraftDirty")] = page->property("editDraftDirty").toBool();
    out[QStringLiteral("rowCount")] = page->property("visibleRowCount").toInt();
    out[QStringLiteral("cardGridPresent")] = page->property("cardGridPresent").toBool();
    return out;
}

bool AppShell::settingsNavForTest(const QString &category)
{
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) return false;
    QObject *page = findByObjectName(quickWin, QStringLiteral("settingsPage"), false);
    if (!page) return false;
    return QMetaObject::invokeMethod(page, "selectCategoryForTest", Qt::DirectConnection,
                                     Q_ARG(QVariant, category));
}

QJsonObject AppShell::settingsItemRect(const QString &key) const
{
    QJsonObject out;
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) { out[QStringLiteral("ok")] = false; return out; }
    QObject *page = findByObjectName(quickWin, QStringLiteral("settingsPage"), false);
    QQuickItem *root = qobject_cast<QQuickItem *>(page);
    QQuickItem *item = root ? findVisualByObjectName(root, QStringLiteral("settingsNavItem_") + key) : nullptr;
    if (!page || !item) {
        out[QStringLiteral("ok")] = false;
        return out;
    }
    const QPointF p = item->mapToItem(quickWin->contentItem(), QPointF(0, 0));
    QJsonObject rect;
    rect[QStringLiteral("x")] = p.x();
    rect[QStringLiteral("y")] = p.y();
    rect[QStringLiteral("w")] = item->width();
    rect[QStringLiteral("h")] = item->height();
    out[QStringLiteral("ok")] = true;
    out[QStringLiteral("rect")] = rect;
    out[QStringLiteral("visible")] = item->isVisible();
    return out;
}

bool AppShell::settingsSearchForTest(const QString &keyword)
{
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) return false;
    QObject *page = findByObjectName(quickWin, QStringLiteral("settingsPage"), false);
    if (!page) return false;
    return QMetaObject::invokeMethod(page, "searchForTest", Qt::DirectConnection,
                                     Q_ARG(QVariant, keyword));
}

bool AppShell::settingsOpenEditForTest(const QString &kind)
{
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) return false;
    QObject *page = findByObjectName(quickWin, QStringLiteral("settingsPage"), false);
    if (!page) return false;
    return QMetaObject::invokeMethod(page, "openEditForTest", Qt::DirectConnection,
                                     Q_ARG(QVariant, kind));
}

bool AppShell::settingsEditDraftForTest(const QString &field, const QString &value)
{
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) return false;
    QObject *dlg = findByObjectName(quickWin, QStringLiteral("settingsEditDialog"), false);
    if (!dlg) return false;
    return QMetaObject::invokeMethod(dlg, "setDraftForTest", Qt::DirectConnection,
                                     Q_ARG(QVariant, field), Q_ARG(QVariant, value));
}

bool AppShell::settingsEditSaveForTest()
{
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) return false;
    QObject *dlg = findByObjectName(quickWin, QStringLiteral("settingsEditDialog"), false);
    if (!dlg) return false;
    return QMetaObject::invokeMethod(dlg, "saveForTest", Qt::DirectConnection);
}

bool AppShell::settingsEditCancelForTest()
{
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) return false;
    QObject *dlg = findByObjectName(quickWin, QStringLiteral("settingsEditDialog"), false);
    if (!dlg) return false;
    return QMetaObject::invokeMethod(dlg, "cancelForTest", Qt::DirectConnection);
}

bool AppShell::settingsEditTestConnForTest()
{
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) return false;
    QObject *dlg = findByObjectName(quickWin, QStringLiteral("settingsEditDialog"), false);
    if (!dlg) return false;
    return QMetaObject::invokeMethod(dlg, "testConnForTest", Qt::DirectConnection);
}

QJsonObject AppShell::settingsEditDialogRect() const
{
    QJsonObject out;
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) { out[QStringLiteral("ok")] = false; return out; }
    QObject *dlg = findByObjectName(quickWin, QStringLiteral("settingsEditDialog"), false);
    if (!dlg) { out[QStringLiteral("ok")] = false; return out; }
    out[QStringLiteral("ok")] = true;
    out[QStringLiteral("opened")] = dlg->property("opened").toBool();
    out[QStringLiteral("kind")] = dlg->property("kind").toString();
    out[QStringLiteral("width")] = dlg->property("width").toDouble();
    out[QStringLiteral("height")] = dlg->property("height").toDouble();
    out[QStringLiteral("maxH")] = dlg->property("maxH").toDouble();
    out[QStringLiteral("sceneH")] = dlg->property("sceneH").toDouble();
    out[QStringLiteral("bodyViewportH")] = dlg->property("bodyViewportH").toDouble();
    out[QStringLiteral("bodyContentH")] = dlg->property("bodyContentH").toDouble();
    out[QStringLiteral("bodyScrollable")] = dlg->property("bodyScrollable").toBool();
    out[QStringLiteral("chromeH")] = dlg->property("chromeH").toDouble();
    out[QStringLiteral("shellH")] = dlg->property("shellH").toDouble();
    out[QStringLiteral("dialogPadding")] = dlg->property("dialogPadding").toDouble();
    QQuickItem *scroll = findVisualByObjectName(quickWin->contentItem(),
                                                QStringLiteral("settingsEditBodyScroll"));
    out[QStringLiteral("scrollFound")] = scroll != nullptr;
    out[QStringLiteral("scrollH")] = scroll ? scroll->height() : 0.0;
    return out;
}

void AppShell::openLogsDir()
{
    // 平台行为收在 core（QML 零 IO，R8）：资源管理器打开日志目录。
    const QString dir = DataPaths::logsDir();
    QDir().mkpath(dir);
    QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
}

// ---- T-914（D-118）：会话面板测试钩子 ----
bool AppShell::chatSessionsOpenForTest(bool open)
{
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) return false;
    QObject *panel = findByObjectName(quickWin, QStringLiteral("chatSessionPanel"), false);
    if (!panel) return false;
    if (open)
        return QMetaObject::invokeMethod(panel, "openPanel", Qt::DirectConnection);
    return QMetaObject::invokeMethod(panel, "close", Qt::DirectConnection);
}

bool AppShell::chatSessionPickForTest(int rowIndex)
{
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) return false;
    QObject *panel = findByObjectName(quickWin, QStringLiteral("chatSessionPanel"), false);
    if (!panel) return false;
    return QMetaObject::invokeMethod(panel, "activateRow", Qt::DirectConnection,
                                     Q_ARG(QVariant, rowIndex));
}

bool AppShell::chatSessionNewForTest()
{
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) return false;
    QObject *panel = findByObjectName(quickWin, QStringLiteral("chatSessionPanel"), false);
    if (!panel) return false;
    QVariant ret;
    const bool ok = QMetaObject::invokeMethod(panel, "createNewSession", Qt::DirectConnection,
                                              Q_RETURN_ARG(QVariant, ret));
    return ok && !ret.toString().isEmpty();
}

bool AppShell::chatSessionSearchForTest(const QString &keyword)
{
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) return false;
    QObject *panel = findByObjectName(quickWin, QStringLiteral("chatSessionPanel"), false);
    if (!panel) return false;
    return QMetaObject::invokeMethod(panel, "searchForTest", Qt::DirectConnection,
                                     Q_ARG(QVariant, keyword));
}

bool AppShell::chatSessionRenameForTest(int rowIndex, const QString &newTitle)
{
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) return false;
    QObject *panel = findByObjectName(quickWin, QStringLiteral("chatSessionPanel"), false);
    if (!panel) return false;
    const QVariantList items = panel->property("items").toList();
    if (rowIndex < 0 || rowIndex >= items.size())
        return false;
    const QVariantMap m = items.at(rowIndex).toMap();
    const bool opened = QMetaObject::invokeMethod(panel, "openRename", Qt::DirectConnection,
                                                  Q_ARG(QVariant, m.value(QStringLiteral("id")).toString()),
                                                  Q_ARG(QVariant, m.value(QStringLiteral("title")).toString()));
    if (!opened)
        return false;
    QObject *field = findByObjectName(quickWin, QStringLiteral("chatSessionRenameField"), false);
    if (field)
        field->setProperty("text", newTitle);
    return QMetaObject::invokeMethod(panel, "commitRename", Qt::DirectConnection);
}

bool AppShell::chatSessionDeleteAskForTest(int rowIndex)
{
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) return false;
    QObject *panel = findByObjectName(quickWin, QStringLiteral("chatSessionPanel"), false);
    if (!panel) return false;
    const QVariantList items = panel->property("items").toList();
    if (rowIndex < 0 || rowIndex >= items.size())
        return false;
    const QVariantMap m = items.at(rowIndex).toMap();
    return QMetaObject::invokeMethod(panel, "askDelete", Qt::DirectConnection,
                                     Q_ARG(QVariant, m.value(QStringLiteral("id")).toString()),
                                     Q_ARG(QVariant, m.value(QStringLiteral("title")).toString()),
                                     Q_ARG(QVariant, m.value(QStringLiteral("count")).toInt()));
}

bool AppShell::chatSessionDeleteDoForTest(bool confirm)
{
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) return false;
    QObject *panel = findByObjectName(quickWin, QStringLiteral("chatSessionPanel"), false);
    if (!panel) return false;
    QObject *confirmDlg = findByObjectName(quickWin, QStringLiteral("chatSessionDeleteConfirm"), false);
    if (confirm) {
        if (confirmDlg)
            QMetaObject::invokeMethod(confirmDlg, "accept", Qt::DirectConnection);
        else
            return QMetaObject::invokeMethod(panel, "confirmDelete", Qt::DirectConnection);
        return true;
    }
    if (confirmDlg)
        QMetaObject::invokeMethod(confirmDlg, "reject", Qt::DirectConnection);
    return true;
}

// ---- T-1000（D-119）：对话附件拖放/待发区测试钩子 ----
bool AppShell::chatDropForTest(const QStringList &urlsOrPaths)
{
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) return false;
    QQuickItem *chatPage = findChatPageItem(quickWin);
    if (!chatPage) return false;
    QVariantList params;
    for (const QString &s : urlsOrPaths)
        params.append(QVariant(s));
    return QMetaObject::invokeMethod(chatPage, "dropUrls", Qt::DirectConnection,
                                     Q_ARG(QVariant, QVariant(params)));
}

bool AppShell::chatPasteImageForTest()
{
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) return false;
    QQuickItem *chatPage = findChatPageItem(quickWin);
    if (!chatPage) return false;
    return QMetaObject::invokeMethod(chatPage, "pasteImage", Qt::DirectConnection);
}

bool AppShell::chatRemovePendingImageForTest(int index)
{
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) return false;
    QQuickItem *chatPage = findChatPageItem(quickWin);
    if (!chatPage) return false;
    return QMetaObject::invokeMethod(chatPage, "removeImage", Qt::DirectConnection,
                                     Q_ARG(QVariant, index));
}

bool AppShell::chatRemovePendingFileForTest(int index)
{
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) return false;
    QQuickItem *chatPage = findChatPageItem(quickWin);
    if (!chatPage) return false;
    return QMetaObject::invokeMethod(chatPage, "removeFile", Qt::DirectConnection,
                                     Q_ARG(QVariant, index));
}

bool AppShell::chatSendForTest()
{
    auto *quickWin = qobject_cast<QQuickWindow *>(m_window);
    if (!quickWin) return false;
    QQuickItem *chatPage = findChatPageItem(quickWin);
    if (!chatPage) return false;
    return QMetaObject::invokeMethod(chatPage, "send", Qt::DirectConnection);
}

} // namespace DeskMate