#include "AppShell.h"

#include <QWindow>
#include <QGuiApplication>
#include <QIcon>
#include <QCoreApplication>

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

    // 主窗用普通系统标题栏（不是无边框）。
    // 宠物窗那种自绘标题栏 + 拖动热区是为「透明小窗」设计的，
    // 正经应用窗口交给系统画标题栏更符合预期：用户能双击最大化、
    // 能用 Win+方向键吸附、能用系统菜单。这些都是自绘要重写一遍的东西。
    m_window->setFlag(Qt::Tool, false);
    m_window->setFlag(Qt::WindowStaysOnTopHint, false);
    m_window->setFlag(Qt::FramelessWindowHint, false);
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
    HICON appIcon = static_cast<HICON>(
        LoadImageW(GetModuleHandle(nullptr), L"IDI_APPICON", IMAGE_ICON, 0, 0,
                   LR_DEFAULTSIZE | LR_SHARED));
    if (!appIcon) {
        // 名称没命中时再退一步试数字 ID：将来若给 app.rc 补上 #define，资源会变成
        // 数字 ID，那时两条路径都能命中。两种情况都试，避免又静默退回默认图标。
        appIcon = static_cast<HICON>(
            LoadImageW(GetModuleHandle(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, 0, 0,
                       LR_DEFAULTSIZE | LR_SHARED));
    }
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

    AppendMenuW(menu, MF_STRING, kMenuShow, L"打开 DeskMate");
    AppendMenuW(menu, MF_STRING, kMenuHide, L"隐藏到托盘");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kMenuQuit, L"退出");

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
    m_currentPage = page;
    emit currentPageChanged();
}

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
                             std::function<bool(const QString &)> removeFn)
{
    m_todoList = std::move(listFn);
    m_todoAdd = std::move(addFn);
    m_todoComplete = std::move(completeFn);
    m_todoRemove = std::move(removeFn);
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

} // namespace DeskMate