#include "EmotionStateMachine.h"

#include <QMetaType>

Q_DECLARE_METATYPE(SpiritPet::BaseMood)
Q_DECLARE_METATYPE(SpiritPet::OverlayMood)

namespace SpiritPet {

// Sleepy -> Sleep 的间隔（需求单 6.1：打哈欠后蜷缩入睡）。
// 调试或验收时可临时改小该值，避免等待过久。
static constexpr int SLEEPY_TO_SLEEP_MS = 60 * 1000;

EmotionStateMachine::EmotionStateMachine(QObject *parent)
    : QObject(parent)
{
    // 注册元类型，保证信号在跨线程/队列连接下可正常传递
    qRegisterMetaType<BaseMood>("SpiritPet::BaseMood");
    qRegisterMetaType<OverlayMood>("SpiritPet::OverlayMood");

    m_overlayTimer.setSingleShot(true);
    m_idleTimer.setSingleShot(true);

    connect(&m_overlayTimer, &QTimer::timeout, this, &EmotionStateMachine::onOverlayTimeout);
    connect(&m_idleTimer, &QTimer::timeout, this, &EmotionStateMachine::onIdleTimeout);

    // 启动即开始困倦计时
    m_idleTimer.start(IDLE_TO_SLEEPY_MS);
}

// ---------------- 基础层驱动 ----------------

void EmotionStateMachine::onTasksChanged(bool hasRunningTasks, bool hasErroredTasks)
{
    // 任务出错优先以叠加态表达，不改变基础层
    if (hasErroredTasks)
        triggerConfused();

    if (hasRunningTasks) {
        // 有任务在跑：工作中（睡眠状态也会立即醒来）
        setBase(BaseMood::Working);
        m_idleTimer.stop();          // 工作期间不累计困倦
    } else {
        // 无任务：从工作/睡眠回到空闲，并重新开始困倦计时
        if (m_base != BaseMood::Idle)
            setBase(BaseMood::Idle);
        m_idleTimer.start(IDLE_TO_SLEEPY_MS);
    }
}

void EmotionStateMachine::onUserInteraction()
{
    // 任何互动都重置困倦计时；睡眠/困倦状态被唤醒
    if (m_base == BaseMood::Sleep || m_base == BaseMood::Sleepy)
        setBase(BaseMood::Idle);

    if (m_base == BaseMood::Idle)
        m_idleTimer.start(IDLE_TO_SLEEPY_MS);
    // Working 状态下互动不改变基础层，也不打断工作
}

void EmotionStateMachine::onDragStarted()
{
    // 被拖拽：最高优先级叠加态，持续时间由松手决定（duration=0 表示不自动结束）
    setOverlay(OverlayMood::Dragged, 0);
}

void EmotionStateMachine::onDragFinished()
{
    if (m_overlay == OverlayMood::Dragged)
        clearOverlay();
}

// ---------------- 叠加层触发 ----------------

void EmotionStateMachine::triggerHappy()
{
    setOverlay(OverlayMood::Happy, DURATION_HAPPY_MS);
}

void EmotionStateMachine::triggerCelebrate()
{
    setOverlay(OverlayMood::Celebrate, DURATION_CELEBRATE_MS);
}

void EmotionStateMachine::triggerConfused()
{
    setOverlay(OverlayMood::Confused, DURATION_CONFUSED_MS);
}

// ---------------- 内部槽 ----------------

void EmotionStateMachine::onIdleTimeout()
{
    switch (m_base) {
    case BaseMood::Idle:
        // 空闲超时 -> 困倦，再等待一段时间后入睡
        setBase(BaseMood::Sleepy);
        m_idleTimer.start(SLEEPY_TO_SLEEP_MS);
        break;
    case BaseMood::Sleepy:
        // 困倦超时 -> 入睡（有新任务或互动会立即唤醒，见 onTasksChanged/onUserInteraction）
        setBase(BaseMood::Sleep);
        m_idleTimer.stop();
        break;
    default:
        // Working / Sleep 不处理困倦计时
        break;
    }
}

void EmotionStateMachine::onOverlayTimeout()
{
    clearOverlay();
}

// ---------------- 内部实现 ----------------

void EmotionStateMachine::setBase(BaseMood next)
{
    if (m_base == next)
        return;
    m_base = next;
    emit moodChanged(m_base, m_overlay);
}

void EmotionStateMachine::setOverlay(OverlayMood next, int durationMs)
{
    if (next == OverlayMood::None) {
        clearOverlay();
        return;
    }

    // 高优先级叠加态不被低优先级打断（例如拖拽中不响应点击的 Happy）
    if (overlayPriority(m_overlay) > overlayPriority(next))
        return;

    if (m_overlay == next) {
        // 同一叠加态重复触发：刷新计时，并通知 UI 重播动画。
        // 旧版只刷新计时不发任何信号 → Happy 5 秒内再点一次完全没反应（T-908 用户报告）
        if (durationMs > 0)
            m_overlayTimer.start(durationMs);
        emit overlayRetriggered(next);
        return;
    }

    // 旧叠加态先收尾，让 UI 有机会清理（如收起气泡）
    if (m_overlay != OverlayMood::None)
        emit overlayFinished(m_overlay);

    m_overlay = next;
    if (durationMs > 0)
        m_overlayTimer.start(durationMs);
    else
        m_overlayTimer.stop();     // 0 表示由外部显式结束（如拖拽松手）

    emit moodChanged(m_base, m_overlay);
}

void EmotionStateMachine::clearOverlay()
{
    if (m_overlay == OverlayMood::None)
        return;

    const OverlayMood finished = m_overlay;
    m_overlay = OverlayMood::None;
    m_overlayTimer.stop();

    emit overlayFinished(finished);
    emit moodChanged(m_base, m_overlay);
}

int EmotionStateMachine::overlayPriority(OverlayMood m) const
{
    switch (m) {
    case OverlayMood::Dragged:   return 4;
    case OverlayMood::Confused:  return 3;
    case OverlayMood::Celebrate: return 2;
    case OverlayMood::Happy:     return 1;
    case OverlayMood::None:      return 0;
    }
    return 0;
}

} // namespace SpiritPet
