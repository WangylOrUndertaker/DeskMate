#include "PetEngine.h"

#include "platform/AutoStart.h"
#include "platform/WindowDragHelper.h"
#include "CapabilityBus.h"
#include "ExtensionManager.h"
#include "SettingsStore.h"
#include "EmotionStateMachine.h"
#include "platform/SystemIntegrationWin.h"

#include "features/pet/PetModel.h"
#include "features/pet/PetAnimationController.h"

#include <QQuickWindow>
#include <QQuickItem>
#include <QJsonArray>
#include <QImage>
#include <QCursor>
#include <QScreen>
#include <QGuiApplication>
#include <QCoreApplication>
#include <QMouseEvent>

#include <windows.h>
#include <shellapi.h>

namespace DeskMate {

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

    // T-280：宠物窗自己也可能被外部移动（复位、系统调整），气泡要跟着。
    // 拖拽路径已单独调用 layoutBubbleWindow()，这里再挂一次不会重复计算——
    // setPosition 设成相同值不触发 positionChanged。
    connect(window, &QWindow::xChanged, this, [this]() { layoutBubbleWindow(); });
    connect(window, &QWindow::yChanged, this, [this]() { layoutBubbleWindow(); });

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

void PetEngine::setReminderCompleteHandler(std::function<void(const QString &)> handler)
{
    m_reminderCompleteHandler = std::move(handler);
}

void PetEngine::completeReminder()
{
    // 先取 id 再收气泡：清空后 m_reminderId 就没了。
    const QString id = m_reminderId;
    if (!id.isEmpty() && m_reminderCompleteHandler)
        m_reminderCompleteHandler(id);
    // 回调里 TodoExtension::complete → remove → bus->clearReminder(id) 已经把气泡收掉了；
    // 这里再调一次是给"没有处理器"或"处理器没找到这条待办"兜底，
    // 保证按钮按下去一定有反应（不依赖能力层是否真的处理成功）。
    if (!m_reminderTitle.isEmpty())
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
    return DeskMate::WindowDragHelper::clampToScreen(pos, m_window->size());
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
    if (m_dragging) {
        m_window->setPosition(clampToScreen(m_dragPressWindow + delta));
        // T-280：气泡要跟着宠物走。拖拽期间每帧都摆——气泡窗是独立窗口，
        // 不跟着动就会出现"宠物被拖走了、气泡留在原地"。
        layoutBubbleWindow();
    }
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

void PetEngine::attachBubbleWindow(QWindow *bubbleWindow)
{
    if (!bubbleWindow)
        return;

    m_bubbleWindow = bubbleWindow;

    // 置顶 + 不进任务栏：与宠物窗同一套系统集成，否则气泡会被其他窗口盖住。
    // 注意 span：这里**不**复用 m_sys（那是宠物窗专属的单例，attach 会覆盖它）。
    auto *bubbleSys = new SystemIntegrationWin(this);
    bubbleSys->attach(bubbleWindow);
    bubbleSys->setAlwaysOnTop(true);
    bubbleSys->hideFromTaskbar(true);

    // 尺寸/可见性变化都要重摆：QML 侧窗口尺寸由当前显示的气泡 implicit 驱动，
    // 气泡内容一变（任务名变长、提醒切换）尺寸就变，位置必须跟着重算，
    // 否则会出现"气泡变宽后右边缘跑到屏幕外"。
    connect(bubbleWindow, &QWindow::widthChanged, this, [this]() { layoutBubbleWindow(); });
    connect(bubbleWindow, &QWindow::heightChanged, this, [this]() { layoutBubbleWindow(); });
    // QML 里 visible 由 activeBubble 决定；窗口真正显示/隐藏时也要重摆一次——
    // 隐藏期间尺寸可能是 0，直接算会得到错误位置，等它显示出来再摆。
    connect(bubbleWindow, &QWindow::visibleChanged, this, [this](bool visible) {
        if (visible)
            layoutBubbleWindow();
    });

    // 尺寸变化先于"可见"发生：QML 里 activeBubble 一变，宽高跟着变，
    // 但窗口此刻可能还是隐藏状态，widthChanged 照样会发。
    // 所以上面 widthChanged/heightChanged 已经覆盖了"从无到有"的显示时机，
    // 这里无需额外 show()。

    // 注意：这里**不**直接 show()。空态下窗口是 160×160 的透明方块，
    // 一 show 就会在桌面上闪一下。显示时机交给 layoutBubbleWindow()——
    // 它只在真的有气泡（尺寸 > 1）时才显示。
    //
    // 但有个陷阱：QWindow 在**从未 show 过**时不会真正确定尺寸，
    // widthChanged 也不会发。若起步就有气泡（刚启动就有任务在跑），
    // 没人触发第一次布局，气泡就一直不出现。所以这里只在"QML 已经算出
    // 非零尺寸"时补一次 show —— 那时窗口内容已经是气泡本身，不会闪。
    if (bubbleWindow->width() > 1 && bubbleWindow->height() > 1)
        bubbleWindow->show();
    layoutBubbleWindow();
}

void PetEngine::layoutBubbleWindow()
{
    if (!m_bubbleWindow || !m_window)
        return;

    const QSize bubble = m_bubbleWindow->size();
    // 气泡窗口尺寸为 0 或过小 = 当前没有气泡要显示。
    // 此时**必须把窗口藏起来**：Qt 不接受 0 尺寸窗口，会把 160×160 的默认尺寸
    // 显示出来——桌面上凭空多一块透明方块。QML 里 visible 绑了 activeBubble，
    // 但这里再兜一层：窗口显隐是"由谁来摆位置"的一部分，摆位置的人必须负责。
    if (bubble.width() <= 1 || bubble.height() <= 1) {
        if (m_bubbleWindow->isVisible())
            m_bubbleWindow->setVisible(false);
        return;
    }
    if (!m_bubbleWindow->isVisible())
        m_bubbleWindow->setVisible(true);

    const QPoint petPos = m_window->position();
    const QSize petSize = m_window->size();

    // 以宠物所在屏幕为准（不是主屏）：多显示器下把宠物拖到副屏，气泡要跟过去。
    QScreen *screen = QGuiApplication::screenAt(petPos + QPoint(petSize.width() / 2, petSize.height() / 2));
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    if (!screen)
        return;
    const QRect avail = screen->availableGeometry();

    // 水平：气泡中心对齐宠物中心。右下角"贴着宠物"比左上角对齐更自然，
    // 因为气泡尾巴在顶部正中，尾巴尖才会正对宠物。
    int x = petPos.x() + (petSize.width() - bubble.width()) / 2;

    // 垂直：优先下方（尾巴朝上，指向宠物）；下方放不下就翻到上方（尾巴朝下，
    // 这时视觉上仍是"贴着宠物"，只是方向反过来——旧版同窗时做不到这件事）。
    int y = petPos.y() + petSize.height() + kBubbleGap;
    bool abovePet = false;
    if (y + bubble.height() > avail.bottom() + 1) {
        const int above = petPos.y() - kBubbleGap - bubble.height();
        if (above >= avail.top()) {
            y = above;
            abovePet = true;
        } else {
            // 上下都放不下（宠物几乎占满屏高）：压在可行区内，保证完整可见，
            // 宁可盖住一点宠物也不让气泡跑到屏幕外。
            y = qBound(avail.top(), y, avail.bottom() + 1 - bubble.height());
            // 此时气泡确实在宠物上方（盖住了一部分），尾巴朝下才对着宠物
            abovePet = true;
        }
    }

    // 水平夹紧：宠物贴着屏幕左右边缘时，气泡会比宠物宽，必须夹回可行区。
    x = qBound(avail.left(), x, avail.right() + 1 - bubble.width());

    // T-281：把摆放结果告知 QML，让它决定尾巴朝哪边。
    // 尾巴方向是**摆放的结果**，不是可以独立取的参数——放上方就必须朝下，
    // 否则尾巴指着天空而气泡在宠物头顶，视觉上是断的。
    // 由摆放的人（这里）写，QML 只读，避免两处各算一遍必然不一致。
    m_bubbleWindow->setProperty("bubbleAbovePet", abovePet);

    m_bubbleWindow->setPosition(QPoint(x, y));
}

void PetEngine::attachMenuWindow(QWindow *menuWindow)
{
    if (!menuWindow)
        return;

    m_menuWindow = menuWindow;

    // 初始不显示。**必须排在 hideFromTaskbar 之前**：
    // hideFromTaskbar 需要 hide→show 一轮才能刷新任务栏，若它先跑，
    // 原生窗口会先被 SHOW 出来，随后这次 setVisible(false) 又因为
    // QWindow 内部 visible 仍是 false 而被判成"没变化"直接返回，
    // 结果就是**软件一启动菜单就显示在桌面上**（用户实测报告）。
    // 现在两边都做了防护：①顺序调换；②hideFromTaskbar 记住原可见性再恢复。
    // 双保险是刻意的——这个缺陷只在真机上肉眼可见，自测抓不到。
    menuWindow->setVisible(false);

    // 置顶 + 不进任务栏：与气泡窗同一套系统集成。
    // 不复用 m_sys（宠物窗专属单例，attach 会覆盖它），与 attachBubbleWindow 同理。
    auto *menuSys = new SystemIntegrationWin(this);
    menuSys->attach(menuWindow);
    menuSys->setAlwaysOnTop(true);
    menuSys->hideFromTaskbar(true);

    // 尺寸一变就重摆：将来菜单项增删导致高度变化时，位置必须跟着重算，
    // 否则加了两项之后右边缘或底部会跑到屏幕外。
    connect(menuWindow, &QWindow::heightChanged, this, [this]() { layoutMenuWindow(); });

    // 点别处就收起：装应用级过滤器，见 eventFilter 的说明。
    // 用 QCoreApplication::instance() 而不是 qApp 宏：qApp 在 qapplication.h 里定义，
    // 那是 Qt Widgets 的头文件，本项目只链接 Gui/Quick，引它会直接编译失败
    // （实测：fatal error C1083: 无法打开包括文件 "QApplication"）。
    if (auto *appObj = QCoreApplication::instance())
        appObj->installEventFilter(this);
}

void PetEngine::dismissMenuWindow()
{
    if (m_menuWindow && m_menuWindow->isVisible())
        m_menuWindow->setVisible(false);
}

bool PetEngine::eventFilter(QObject *watched, QEvent *event)
{
    // 菜单没开时立刻放行，不给正常路径增加任何开销与影响。
    if (!m_menuWindow || !m_menuWindow->isVisible())
        return QObject::eventFilter(watched, event);

    // 只对"按下"反应。用 Press 而不是 Release：
    // 菜单项自己的点击走 QML 的 onClicked（在 release 时触发），
    // 若这里也对 release 反应，会把"点了菜单项"误判成"点了别处"，
    // 导致菜单项还没执行就被收起来。
    if (event->type() != QEvent::MouseButtonPress)
        return QObject::eventFilter(watched, event);

    // 点在菜单外面才收。判定用全局坐标，因为事件可能来自任意窗口
    // （宠物窗、设置窗、对话窗、菜单窗本身）。
    // ⚠ Qt 5 用 globalPos()；globalPosition() 是 Qt 6 的 API，Qt 5.15 没有它
    //    （实测：error C2039: "globalPosition": 不是 "QMouseEvent" 的成员）。
    auto *me = static_cast<QMouseEvent *>(event);
    const QPoint gp = me->globalPos();

    // 菜单自己的点击不处理——包括点在菜单项之间的 padding 上。
    if (m_menuWindow->geometry().contains(gp))
        return QObject::eventFilter(watched, event);

    // 点在菜单外：收起。
    // **不 return true**：这次点击该给谁还得给谁——用户点宠物是要触发点击反应，
    // 点设置窗是要操作设置窗。我们只负责"顺带把菜单关掉"，不能把事件吃掉。
    m_menuWindow->setVisible(false);
    return QObject::eventFilter(watched, event);
}

bool PetEngine::isMenuVisible() const
{
    return m_menuWindow && m_menuWindow->isVisible();
}

void PetEngine::toggleMenuWindow()
{
    if (!m_menuWindow)
        return;
    if (m_menuWindow->isVisible()) {
        m_menuWindow->setVisible(false);
        return;
    }
    // 先摆位置再显示：反过来的话会看到菜单在 (0,0) 闪一帧再跳到正确位置。
    layoutMenuWindow();
    m_menuWindow->setVisible(true);
    // 请求激活：键盘用户能直接 Tab 进菜单。
    // （T-283 起不再依赖"失焦即关"——那个判据漏掉点桌面/点宠物的情况，
    //   收起改由 eventFilter 按坐标判定，见那里的长注释。）
    m_menuWindow->requestActivate();
}

QJsonObject PetEngine::menuGeometryJson() const
{
    QJsonObject o;
    if (!m_menuWindow || !m_window)
        return o;

    const QRect menu = m_menuWindow->geometry();
    const QRect pet = m_window->geometry();

    o["visible"] = m_menuWindow->isVisible();
    o["x"] = menu.x();
    o["y"] = menu.y();
    o["width"] = menu.width();
    o["height"] = menu.height();
    o["overlapsPet"] = menu.intersects(pet);

    // 是否完整落在屏幕可用区内：判据必须是**四条边都不越界**。
    // 只判左上角的话，"菜单右半边跑到屏幕外"这种典型缺陷会漏过。
    QScreen *screen = QGuiApplication::screenAt(menu.center());
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    if (screen) {
        const QRect avail = screen->availableGeometry();
        o["insideScreen"] = avail.contains(menu);
    } else {
        o["insideScreen"] = false;
    }

    // 菜单项数：用于断言"5 项都在"。裁切问题的本质就是"项数变少了"，
    // 因此必须有办法在不开图的情况下核对这个数。
    int rows = 0;
    if (auto *quick = qobject_cast<QQuickWindow *>(m_menuWindow)) {
        // 五个菜单项的 objectName 在 PetMenu.qml 里已声明，这里按名字数。
        for (const char *name : { "menuOpenChat", "menuOpenFeatures",
                                  "menuOpenSettings", "menuQuit" }) {
            if (quick->findChild<QQuickItem *>(QString::fromLatin1(name)))
                ++rows;
        }
    }
    o["itemCount"] = rows;

    return o;
}

void PetEngine::layoutMenuWindow()
{
    if (!m_menuWindow || !m_window)
        return;

    const QSize menu = m_menuWindow->size();
    // 尺寸还没算出来（首次显示前 QML 尚未完成布局）：先给个保守位置，等
    // heightChanged 触发时会再摆一次。不在此处 return 之外做任何假设。
    if (menu.width() <= 1 || menu.height() <= 1)
        return;

    const QPoint petPos = m_window->position();
    const QSize petSize = m_window->size();
    const QRect pet(petPos, petSize);

    // 以宠物所在屏幕为准（多显示器下宠物在副屏时，菜单要跟过去）
    QScreen *screen = QGuiApplication::screenAt(pet.center());
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    if (!screen)
        return;
    const QRect avail = screen->availableGeometry();

    // 四个候选方位，按"用户更可能往哪看"排序：右 → 左 → 下 → 上。
    // 右/左优先于下/上，因为菜单是竖排列表，横向展开更符合"从宠物旁边拉开"的直觉，
    // 也不会盖住宠物下方通常放气泡的区域。
    struct Candidate { QPoint pos; };
    const QVector<Candidate> candidates = {
        // 右侧：垂直居中于宠物，整体上不越出屏幕
        { QPoint(pet.right() + 1 + kMenuGap,
                 qBound(avail.top(), pet.center().y() - menu.height() / 2,
                        avail.bottom() + 1 - menu.height())) },
        // 左侧：同理，右边缘贴宠物左边界
        { QPoint(pet.left() - kMenuGap - menu.width(),
                 qBound(avail.top(), pet.center().y() - menu.height() / 2,
                        avail.bottom() + 1 - menu.height())) },
        // 下方：水平居中于宠物
        { QPoint(qBound(avail.left(), pet.center().x() - menu.width() / 2,
                        avail.right() + 1 - menu.width()),
                 pet.bottom() + 1 + kMenuGap) },
        // 上方
        { QPoint(qBound(avail.left(), pet.center().x() - menu.width() / 2,
                        avail.right() + 1 - menu.width()),
                 pet.top() - kMenuGap - menu.height()) },
    };

    for (const Candidate &c : candidates) {
        const QRect target(c.pos, menu);
        // 必须同时满足：完全在可用区内 + 与宠物矩形不相交。
        // **两条都要判**：只判"在屏幕内"会让菜单压在宠物身上（用户投诉的正是遮挡），
        // 只判"不重叠"会让菜单跑到屏幕外（看不见等于没有）。
        if (avail.contains(target) && !target.intersects(pet)) {
            m_menuWindow->setPosition(c.pos);
            return;
        }
    }

    // 四个方位都不行（屏太小 / 宠物太大）：退回"水平夹紧 + 尽量贴右"，
    // 允许与宠物重叠，但保证菜单**完整落在屏幕内**。
    // 取舍理由：看不见的菜单等于没有菜单，遮挡宠物至少还能用。
    const int x = qBound(avail.left(), pet.right() + 1 + kMenuGap,
                         avail.right() + 1 - menu.width());
    const int y = qBound(avail.top(), pet.center().y() - menu.height() / 2,
                         avail.bottom() + 1 - menu.height());
    m_menuWindow->setPosition(QPoint(x, y));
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
    m_window->setPosition(DeskMate::WindowDragHelper::clampToScreen(centered, win));
    if (m_settings)
        m_settings->setPetPosition(QPointF(m_window->position()));
    // T-280：宠物回到屏幕中央，气泡也要跟回来。
    layoutBubbleWindow();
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

void PetEngine::applyAutoStart()
{
    if (!m_settings)
        return;
    // 过渡期迁移：历史版本（SpiritPet / SpiritPetSpiritPet）注册过自启但设置文件里
    // 没有记录时，视为用户已开启自启，同步到设置文件，避免改名后"开机自启莫名失效"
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
    // 托盘图标：加载 exe 内嵌的品牌图标（ui/assets/app.rc），失败则退回系统默认图标。
    // ⚠ 必须用**名称** L"IDI_APPICON"，不能用 MAKEINTRESOURCEW(1)：
    // app.rc 里 IDI_APPICON 没有 #define，rc.exe 把它编成字符串名，
    // 资源表中 RT_GROUP_ICON 的 ID 是名称而非数字 1（T-287 实测，详见 AppShell.cpp）。
    HICON appIcon = static_cast<HICON>(
        LoadImageW(GetModuleHandle(nullptr), L"IDI_APPICON", IMAGE_ICON, 0, 0,
                   LR_DEFAULTSIZE | LR_SHARED));
    if (!appIcon) {
        appIcon = static_cast<HICON>(
            LoadImageW(GetModuleHandle(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, 0, 0,
                       LR_DEFAULTSIZE | LR_SHARED));
    }
    icon->hIcon = appIcon ? appIcon : LoadIcon(nullptr, IDI_APPLICATION);
    icon->uCallbackMessage = WM_APP + 1;
    wcscpy_s(icon->szTip, L"DeskMate");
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
    root["app"] = QStringLiteral("DeskMate");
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

    // T-280：气泡窗信息。它是**另一个顶层窗口**，必须能从外部区分出来——
    // 验收标准"气泡是独立顶层窗口"就是靠这条断言，而不是靠读 QML 结构。
    // 同时把间距算好放进来：用户报的"离得太远"要能用数字验证，不靠看图。
    QJsonObject bub;
    if (m_bubbleWindow) {
        const QRect bg = m_bubbleWindow->geometry();
        QJsonObject geo;
        geo["x"] = bg.x();
        geo["y"] = bg.y();
        geo["width"] = bg.width();
        geo["height"] = bg.height();
        bub["geometry"] = geo;
        bub["visible"] = m_bubbleWindow->isVisible();
        bub["hwnd"] = static_cast<qint64>(m_bubbleWindow->winId());
        // 与宠物窗的间距：气泡上边缘 - 宠物下边缘。
        // 气泡在下方时为正；翻到上方时为负。两者都表示"贴近"。
        if (m_window && bg.width() > 0 && bg.height() > 0) {
            const QRect pg = m_window->geometry();
            bub["gapToPet"] = (bg.top() >= pg.bottom()) ? (bg.top() - pg.bottom())
                                                        : (pg.top() - bg.bottom());
            // 是否与宠物窗重叠（应当为 false：气泡不该盖住宠物点击区）
            bub["overlapsPet"] = bg.intersects(pg);
        }
    } else {
        bub["attached"] = false;
    }
    root["bubble"] = bub;

    QJsonObject st;
    if (m_settings) {
        st["skin"] = m_settings->skin();
        st["petSize"] = m_settings->petSize();
        st["autoStart"] = m_settings->autoStart();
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

    // T-279：全屏检测整条链路已移除，statusJson 不再有对应的 detected 字段。
    // 不保留一个恒为 false 的字段——那会让外部脚本以为"检测还在、只是没全屏"。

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

} // namespace DeskMate
