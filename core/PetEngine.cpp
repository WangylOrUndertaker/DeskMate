#include "PetEngine.h"

#include "platform/AutoStart.h"
#include "platform/WindowDragHelper.h"
#include "CapabilityBus.h"
#include "ExtensionManager.h"
#include "SettingsStore.h"
#include "EmotionStateMachine.h"
#include "platform/SystemIntegrationWin.h"
#include "platform/FullscreenDetector.h"

#include "features/pet/PetModel.h"
#include "features/pet/PetAnimationController.h"

#include <QQuickWindow>
#include <QImage>
#include <QCursor>
#include <QScreen>
#include <QGuiApplication>

#include <windows.h>
#include <shellapi.h>

namespace SpiritPet {

// T-236：大小档位（small/medium/large）已按用户要求删除，尺寸固定为唯一值。
// 保留 petSize 字段的读写只为兼容旧配置文件（读到 "medium"/"large" 也按固定尺寸显示），
// 不再有任何切换入口。

PetEngine::PetEngine(CapabilityBus *bus,
                     ExtensionManager *extensions,
                     SettingsStore *settings,
                     QObject *parent)
    : QObject(parent)
    , m_bus(bus)
    , m_extensions(extensions)
    , m_settings(settings)
{
    // 情绪状态机 + 动画翻译器
    m_state = new EmotionStateMachine(this);
    m_anim = new PetAnimationController(m_state, this);

    connect(m_state, &EmotionStateMachine::moodChanged,
            this, &PetEngine::moodNamesChanged);
    connect(m_anim, &PetAnimationController::currentAnimationChanged,
            this, &PetEngine::animationsChanged);
    connect(m_anim, &PetAnimationController::overlayAnimationChanged,
            this, &PetEngine::animationsChanged);

    // 任务数据一律从总线获取（内核不感知具体扩展）
    if (m_bus) {
        connect(m_bus, &CapabilityBus::tasksChanged,
                this, &PetEngine::onBusTasksChanged);
        // 到点提醒（REQ-204）：总线只转发信号，内核据此显示气泡
        connect(m_bus, &CapabilityBus::reminderPosted,
                this, &PetEngine::onReminderPosted);
        connect(m_bus, &CapabilityBus::reminderCleared,
                this, &PetEngine::onReminderCleared);
    }

    // 设置变化 -> 应用到模型（皮肤/尺寸在设置面板改动后即时生效）
    if (m_settings) {
        connect(m_settings, &SettingsStore::settingsChanged, this, [this]() {
            if (m_model) {
                m_model->setSkin(m_settings->skin());
                m_model->setSize(m_settings->petSize());
            }
            if (m_fullscreen)
                m_fullscreen->setEnabled(m_settings->hideOnFullscreen());
            applyAutoStart();
        });
        // 启动时同步一次自启注册表（首次运行/配置被手动改动后保持一致）
        applyAutoStart();
    }
}

void PetEngine::setModel(PetModel *model)
{
    m_model = model;
    // 注入时立即应用当前设置
    if (m_settings && m_model) {
        m_model->setSkin(m_settings->skin());
        m_model->setSize(m_settings->petSize());
    }
}

void PetEngine::attachWindow(QWindow *window)
{
    if (!window)
        return;

    m_window = window;

    // 系统集成：置顶 + 任务栏隐藏
    m_sys = new SystemIntegrationWin(this);
    m_sys->attach(window);
    m_sys->setAlwaysOnTop(true);
    m_sys->hideFromTaskbar(true);

    // 恢复上次位置（需求单 7.3）。
    // 必须经 clampToScreen：换显示器 / 改分辨率后，保存的位置可能在屏幕外，
    // 不约束就会"程序在运行但看不到宠物"（T-907 实际发生）。
    if (m_settings && m_settings->hasPetPosition()) {
        const QPointF saved = m_settings->petPosition();
        window->setPosition(clampToScreen(QPoint(static_cast<int>(saved.x()), static_cast<int>(saved.y()))));
    }

    // 全屏检测：按设置决定是否启用
    m_fullscreen = new FullscreenDetector(this);
    connect(m_fullscreen, &FullscreenDetector::fullscreenChanged,
            this, &PetEngine::onFullscreenChanged);
    if (m_settings)
        m_fullscreen->setEnabled(m_settings->hideOnFullscreen());

    // 初始皮肤与尺寸由设置驱动
    if (m_settings && m_model) {
        m_model->setSkin(m_settings->skin());
        m_model->setSize(m_settings->petSize());
    }

    // 交互信号：窗口激活时视为用户互动（重置困倦计时）
    connect(window, &QWindow::activeChanged, this, [this]() {
        if (m_state)
            m_state->onUserInteraction();
    });

    window->show();
}

QString PetEngine::baseMoodName() const
{
    switch (m_state->baseMood()) {
    case BaseMood::Idle:    return QStringLiteral("idle");
    case BaseMood::Working: return QStringLiteral("working");
    case BaseMood::Sleepy:  return QStringLiteral("sleepy");
    case BaseMood::Sleep:   return QStringLiteral("sleep");
    }
    return QStringLiteral("idle");
}

QString PetEngine::overlayMoodName() const
{
    switch (m_state->overlayMood()) {
    case OverlayMood::None:      return QString();
    case OverlayMood::Dragged:   return QStringLiteral("dragged");
    case OverlayMood::Confused:  return QStringLiteral("confused");
    case OverlayMood::Celebrate: return QStringLiteral("celebrate");
    case OverlayMood::Happy:     return QStringLiteral("happy");
    }
    return QString();
}

QString PetEngine::currentAnimation() const
{
    return m_anim ? m_anim->currentAnimation() : QString();
}

QString PetEngine::overlayAnimation() const
{
    return m_anim ? m_anim->overlayAnimation() : QString();
}

int PetEngine::overlayRetriggerCount() const
{
    return m_anim ? m_anim->overlayRetriggerCount() : 0;
}

void PetEngine::triggerConfusedOverlay()
{
    if (m_state) {
        m_state->onUserInteraction();
        m_state->triggerConfused();
    }
}

void PetEngine::simulateClickInteraction()
{
    if (m_state) {
        m_state->onUserInteraction();
        m_state->triggerHappy();
    }
    if (m_settings)
        m_settings->incrementInteractionCount();
}

void PetEngine::setClickThrough(bool on)
{
    if (m_clickThrough == on)
        return;
    m_clickThrough = on;
    if (m_sys)
        m_sys->setClickThrough(on);
    emit clickThroughChanged();
}

void PetEngine::openSettings()
{
    // 具体窗口的创建/显示由 main.cpp 响应此信号完成
    emit openSettingsRequested();
}

void PetEngine::openFeatures()
{
    // 与 openSettings 同模式：具体窗口的创建/显示由 main.cpp 响应此信号完成。
    emit openFeaturesRequested();
}

void PetEngine::requestQuit()
{
    if (m_settings)
        m_settings->save();
    emit quitRequested();
}

void PetEngine::onBusTasksChanged()
{
    refreshTaskState();
}

void PetEngine::refreshTaskState()
{
    QList<TaskInfo> tasks = m_bus ? m_bus->allTasks() : QList<TaskInfo>();

    bool hasRunning = false;
    bool hasErrored = false;
    int runningCount = 0;
    int percentSum = 0;
    int percentCount = 0;
    QString topName, topDetail, topEta;
    int topPercent = 0;

    for (const TaskInfo &t : tasks) {
        if (t.status == TaskStatus::Running) {
            hasRunning = true;
            ++runningCount;
            percentSum += t.percent;
            ++percentCount;
            if (topName.isEmpty()) {
                topName = t.name;
                topDetail = t.detail;
                topEta = t.eta;
                topPercent = t.percent;
            }
        } else if (t.status == TaskStatus::Error) {
            hasErrored = true;
        }
    }

    const int totalPercent = percentCount > 0 ? percentSum / percentCount : 0;

    m_hasRunning = hasRunning;
    m_hasErrored = hasErrored;
    m_runningCount = runningCount;
    m_totalPercent = totalPercent;
    m_topTaskName = topName;
    m_topTaskDetail = topDetail;
    m_topTaskPercent = topPercent;
    m_topTaskEta = topEta;

    // 驱动情绪状态机
    if (m_state)
        m_state->onTasksChanged(hasRunning, hasErrored);

    // 任务完成检测：上一次有运行任务、这次没有了 -> 弹系统通知
    // 经 notify() 走统一抑制规则（勿扰 / 用户开关），任务完成不再自行判断开关
    if (!m_lastRunningTaskName.isEmpty() && !hasRunning) {
        notify(QStringLiteral("任务完成"), m_lastRunningTaskName + QStringLiteral(" 已完成"));
        // 完成的瞬间触发庆祝动画叠加态（通知被抑制时动画仍播放——动画不属于"打扰"）
        if (m_state)
            m_state->triggerCelebrate();
    }
    m_lastRunningTaskName = hasRunning ? topName : QString();

    emit taskStateChanged();
}

void PetEngine::onReminderPosted(const QString &id, const QString &title, const QString &body)
{
    m_reminderId = id;
    m_reminderTitle = title;
    m_reminderBody = body;
    // 提醒出现时宠物做"困惑/注意"表情，引导用户视线（不属"打扰"，不受勿扰抑制）
    if (m_state)
        m_state->triggerConfused();
    emit reminderChanged();
}

void PetEngine::onReminderCleared(const QString &id)
{
    if (!id.isEmpty() && id != m_reminderId)
        return;
    m_reminderId.clear();
    m_reminderTitle.clear();
    m_reminderBody.clear();
    emit reminderChanged();
}

void PetEngine::dismissReminder()
{
    onReminderCleared(QString());
}

// ---- 拖拽（T-906）----
// 用真实屏幕坐标：无论窗口当前在哪、上一帧是否追上，光标位移都是确定的，
// 窗口位置 = 按下时窗口位置 + 光标总位移，严格跟手。

static QPoint currentCursorPos(const std::function<QPoint()> &provider)
{
    return provider ? provider() : QCursor::pos();
}

void PetEngine::setCursorPositionProvider(std::function<QPoint()> provider)
{
    m_cursorProvider = std::move(provider);
}

QPoint PetEngine::clampToScreen(const QPoint &pos) const
{
    // 委托给 WindowDragHelper 这一份实现（T-908）。
    //
    // 为什么不再各写一套：原先 PetEngine 和 WindowDragHelper 各有一份 clampToScreen，
    // 连"至少保留多少像素"的常量都不一样（80 / 60），且两份都只保证"左上角附近可见"，
    // 于是宠物能被拖成屏幕边缘的一条缝——用户两次报"宠物找不到了"。
    // 现在只有一份实现，语义统一为「整窗完整在屏幕内」。
    if (!m_window)
        return pos;
    return SpiritPet::WindowDragHelper::clampToScreen(pos, m_window->size());
}

void PetEngine::beginDrag()
{
    m_dragPressCursor = currentCursorPos(m_cursorProvider);
    m_dragPressWindow = m_window ? m_window->position() : QPoint();
    m_dragging = false;
}

void PetEngine::moveDrag()
{
    if (!m_window)
        return;
    const QPoint delta = currentCursorPos(m_cursorProvider) - m_dragPressCursor;
    // 位移超过 4px 才视为拖拽（与单击互动区分）
    if (!m_dragging && (qAbs(delta.x()) + qAbs(delta.y())) > 4) {
        m_dragging = true;
        // 进入 Dragged 叠加态（最高优先级，持续到松手）——QML 据此播放"被拎起"动画。
        // 旧版状态机槽 onDragStarted 无任何调用方，拖拽动画从未真正触发（T-904 自检时发现）
        if (m_state)
            m_state->onDragStarted();
    }
    if (m_dragging)
        m_window->setPosition(clampToScreen(m_dragPressWindow + delta));
}

void PetEngine::endDrag()
{
    if (m_dragging) {
        if (m_settings && m_window)
            m_settings->setPetPosition(QPointF(m_window->position()));
        if (m_state)
            m_state->onDragFinished();
    }
    m_dragging = false;
}

void PetEngine::resetPositionToCenter()
{
    if (!m_window)
        return;
    QScreen *screen = QGuiApplication::primaryScreen();
    if (!screen)
        return;
    const QRect avail = screen->availableGeometry();
    const QSize win = m_window->size();
    // 居中摆放后再过一遍 clamp：万一窗口比屏幕还大，clamp 会保证左上角可见。
    const QPoint centered(avail.left() + (avail.width() - win.width()) / 2,
                          avail.top() + (avail.height() - win.height()) / 2);
    m_window->setPosition(SpiritPet::WindowDragHelper::clampToScreen(centered, win));
    if (m_settings)
        m_settings->setPetPosition(QPointF(m_window->position()));
}

bool PetEngine::notify(const QString &title, const QString &body)
{
    const bool suppressed = m_clickThrough
        || (m_settings && !m_settings->taskNotification());
    m_lastNotificationSuppressed = suppressed;
    if (suppressed)
        return false;
    showSystemNotification(title, body);
    return true;
}

void PetEngine::onFullscreenChanged(bool fullscreen)
{
    m_lastFullscreenDetected = fullscreen;
    if (!m_window)
        return;

    // 全屏时隐藏，退出全屏恢复（需求单 7.2）
    if (fullscreen) {
        m_window->hide();
    } else {
        m_window->show();
        // 恢复后重新应用置顶（部分全屏应用会改变 Z 序）
        if (m_sys)
            m_sys->setAlwaysOnTop(true);
    }
}

void PetEngine::applyAutoStart()
{
    if (!m_settings)
        return;
    // 过渡期迁移：历史版本（SpiritPetSpiritPet）注册过自启但设置文件里没有记录时，
    // 视为用户已开启自启，同步到设置文件，避免改名后“开机自启莫名失效”
    if (!m_settings->autoStart() && AutoStart::isEnabledOrLegacy()) {
        m_settings->setAutoStart(true);
        return;   // setAutoStart 会触发 settingsChanged -> 再次进入本函数写入新值名
    }
    // 设置面板的开机自启开关 -> 注册表 HKCU\...\Run（无需管理员权限）
    // setEnabled 内部会顺带删除历史遗留值名（幂等）
    AutoStart::setEnabled(m_settings->autoStart());
}

void PetEngine::ensureTrayIcon()
{
    if (m_trayIconCreated || !m_window)
        return;

    auto *icon = new NOTIFYICONDATAW();
    icon->cbSize = sizeof(NOTIFYICONDATAW);
    icon->hWnd = reinterpret_cast<HWND>(m_window->winId());
    icon->uID = 1;
    icon->uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    // 托盘图标：加载 exe 内嵌的品牌图标（ui/assets/app.rc），失败则退回系统默认图标
    HICON appIcon = static_cast<HICON>(
        LoadImageW(GetModuleHandle(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, 0, 0,
                   LR_DEFAULTSIZE | LR_SHARED));
    icon->hIcon = appIcon ? appIcon : LoadIcon(nullptr, IDI_APPLICATION);
    icon->uCallbackMessage = WM_APP + 1;
    wcscpy_s(icon->szTip, L"灵宠");
    Shell_NotifyIconW(NIM_ADD, icon);
    m_trayIconData = icon;
    m_trayIconCreated = true;
}

void PetEngine::releaseTrayIcon()
{
    if (!m_trayIconCreated)
        return;
    // 必须在窗口销毁前移除托盘图标：Explorer 持有 hWnd 回调，窗口先销毁会留下悬空注册
    auto *icon = static_cast<NOTIFYICONDATAW *>(m_trayIconData);
    if (icon) {
        Shell_NotifyIconW(NIM_DELETE, icon);
        delete icon;
        m_trayIconData = nullptr;
    }
    m_trayIconCreated = false;
}

PetEngine::~PetEngine()
{
    releaseTrayIcon();
}

// ---- E2E 测试支撑 ----

QJsonObject PetEngine::statusJson() const
{
    QJsonObject root;
    root["app"] = QStringLiteral("SpiritPet");
    root["version"] = QStringLiteral("0.2.0");

    QJsonObject win;
    if (m_window) {
        const QRect g = m_window->geometry();
        QJsonObject geo;
        geo["x"] = g.x();
        geo["y"] = g.y();
        geo["width"] = g.width();
        geo["height"] = g.height();
        win["geometry"] = geo;
        win["visible"] = m_window->isVisible();
        // 原生句柄（十进制），供测试脚本用 Win32 API 断言窗口样式
        win["hwnd"] = static_cast<qint64>(m_window->winId());
        win["frameMargins"] = QJsonObject{
            {"left", m_window->frameMargins().left()},
            {"top", m_window->frameMargins().top()},
        };
    } else {
        win["attached"] = false;
    }
    root["window"] = win;

    QJsonObject st;
    if (m_settings) {
        st["skin"] = m_settings->skin();
        st["petSize"] = m_settings->petSize();
        st["autoStart"] = m_settings->autoStart();
        st["hideOnFullscreen"] = m_settings->hideOnFullscreen();
        st["taskNotification"] = m_settings->taskNotification();
        st["onboardingDone"] = m_settings->onboardingDone();
    }
    if (m_model) {
        st["modelSkin"] = m_model->skinId();
        st["modelSize"] = m_model->sizeId();
    }
    root["settings"] = st;

    QJsonObject state;
    state["baseMood"] = baseMoodName();
    state["overlayMood"] = overlayMoodName();
        state["currentAnimation"] = currentAnimation();
        state["overlayAnimation"] = overlayAnimation();
        state["overlayRetriggerCount"] = overlayRetriggerCount();
        state["clickThrough"] = m_clickThrough;
    state["hasRunningTasks"] = m_hasRunning;
    state["hasErroredTasks"] = m_hasErrored;
    state["runningCount"] = m_runningCount;
    state["totalPercent"] = m_totalPercent;
    state["topTaskName"] = m_topTaskName;
    state["topTaskPercent"] = m_topTaskPercent;
    // 到点提醒（REQ-204）：供 E9 断言与 E2E 读取
    state["reminder"] = m_reminderTitle;
    state["reminderBody"] = m_reminderBody;
    root["state"] = state;

    // 全屏检测器当前是否检测到前台全屏（由 FullscreenDetector 持有；引擎只记录最近一次信号值）
    root["fullscreenDetected"] = m_lastFullscreenDetected;

    return root;
}

bool PetEngine::snapshotTo(const QString &path)
{
    auto *quick = qobject_cast<QQuickWindow *>(m_window);
    if (!quick || path.isEmpty())
        return false;
    const QImage img = quick->grabWindow();
    return img.save(path);
}

void PetEngine::showSystemNotification(const QString &title, const QString &body)
{
    ensureTrayIcon();
    if (!m_trayIconCreated)
        return;

    auto *icon = static_cast<NOTIFYICONDATAW *>(m_trayIconData);
    NOTIFYICONDATAW notify = *icon;
    notify.uFlags = NIF_INFO;
    const std::wstring wTitle = title.toStdWString();
    const std::wstring wBody = body.toStdWString();
    wcsncpy_s(notify.szInfoTitle, wTitle.c_str(), _TRUNCATE);
    wcsncpy_s(notify.szInfo, wBody.c_str(), _TRUNCATE);
    notify.dwInfoFlags = NIIF_INFO;
    Shell_NotifyIconW(NIM_MODIFY, &notify);
}

} // namespace SpiritPet
