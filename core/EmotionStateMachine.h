#ifndef EMOTIONSTATEMACHINE_H
#define EMOTIONSTATEMACHINE_H

#include <QObject>
#include <QTimer>

namespace SpiritPet {

// 基础层情绪（互斥，由任务/时间驱动；需求单 6.1）
enum class BaseMood {
    Idle,      // 空闲：呼吸、眨眼、偶发小动作
    Working,   // 工作中：敲键盘动画 + 进度气泡
    Sleepy,    // 困倦：30 分钟无任务无互动
    Sleep      // 睡眠：打哈欠后蜷缩入睡，有新任务立即醒
};

// 叠加层情绪（临时动作，结束后回到基础层；优先级从高到低）
enum class OverlayMood {
    None,       // 无叠加
    Dragged,    // 被拖拽（最高优先级，持续到松手）
    Confused,   // 任务出错（15s）
    Celebrate,  // 任务全部完成（10s）
    Happy       // 点击/投喂（5s，最低优先级）
};

// 双层情绪状态机（需求单 6.1）
// 基础层与叠加层分离，避免单层状态机的仲裁歧义。
class EmotionStateMachine : public QObject
{
    Q_OBJECT
public:
    explicit EmotionStateMachine(QObject *parent = nullptr);

    BaseMood baseMood() const { return m_base; }
    OverlayMood overlayMood() const { return m_overlay; }

    // 叠加态时长常量（需求单 6.1 表）
    static constexpr int DURATION_CONFUSED_MS = 15000;
    static constexpr int DURATION_CELEBRATE_MS = 10000;
    static constexpr int DURATION_HAPPY_MS = 5000;
    // 无任务且无互动进入 sleepy 的阈值
    static constexpr int IDLE_TO_SLEEPY_MS = 30 * 60 * 1000;

public slots:
    // ---- 基础层驱动 ----
    void onTasksChanged(bool hasRunningTasks, bool hasErroredTasks);
    void onUserInteraction();               // 任何用户互动，重置困倦计时
    void onDragStarted();
    void onDragFinished();

    // ---- 叠加层触发 ----
    void triggerHappy();                     // 点击/投喂
    void triggerCelebrate();                 // 任务全部完成
    void triggerConfused();                  // 任务出错

signals:
    void moodChanged(BaseMood base, OverlayMood overlay);
    // 叠加态结束信号（带结束的叠加态类型，便于 UI 收尾如气泡收起）
    void overlayFinished(OverlayMood overlay);
    // 同一叠加态被再次触发（如 Happy 5 秒内再点一次）：动画必须重播，否则"再点没反应"（T-908）
    void overlayRetriggered(OverlayMood overlay);

private slots:
    void onIdleTimeout();                    // 困倦计时到期
    void onOverlayTimeout();                 // 叠加态超时结束

private:
    void setBase(BaseMood next);
    void setOverlay(OverlayMood next, int durationMs);
    void clearOverlay();
    int overlayPriority(OverlayMood m) const;

    BaseMood m_base = BaseMood::Idle;
    OverlayMood m_overlay = OverlayMood::None;

    QTimer m_overlayTimer;    // 叠加态计时
    QTimer m_idleTimer;       // 困倦计时（30 分钟）
};

} // namespace SpiritPet

#endif // EMOTIONSTATEMACHINE_H
