#ifndef PETANIMATIONCONTROLLER_H
#define PETANIMATIONCONTROLLER_H

#include <QObject>
#include <QTimer>

#include "core/EmotionStateMachine.h"

namespace LingChong {

// 动画名称（与 QML 侧动画状态一一对应；需求单 4.2 五动画）
enum class PetAnimation {
    Breathing,     // 呼吸（Idle）
    Keyboard,      // 敲键盘（Working）
    Yawn,          // 打哈欠（Sleepy）
    CurlSleep,     // 蜷缩入睡（Sleep）
    Drag,          // 拖拽惊恐（Dragged 叠加态）
    Confused,      // 困惑挠头（Confused 叠加态）
    Celebrate,     // 欢呼庆祝（Celebrate 叠加态）
    Happy,         // 开心跳（Happy 叠加态）
};

// 宠物动画控制器（features/pet 模块）。
//
// 职责：订阅情绪状态机，把双层情绪翻译成具体动画指令，提供给 QML 视图层。
// 动画时长、过渡曲线由 C++ 决定，QML 只负责播放，不写业务逻辑。
class PetAnimationController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString currentAnimation READ currentAnimation NOTIFY currentAnimationChanged)
    Q_PROPERTY(QString overlayAnimation READ overlayAnimation NOTIFY overlayAnimationChanged)
public:
    explicit PetAnimationController(EmotionStateMachine *machine, QObject *parent = nullptr);

    QString currentAnimation() const { return m_currentAnimation; }
    QString overlayAnimation() const { return m_overlayAnimation; }

    // 状态枚举 -> 动画名字符串（QML 侧按名字匹配动画）
    static QString animationName(PetAnimation anim);

signals:
    void currentAnimationChanged();
    void overlayAnimationChanged();

private slots:
    void onMoodChanged(BaseMood base, OverlayMood overlay);

private:
    void applyBase(BaseMood base);
    void applyOverlay(OverlayMood overlay);

    EmotionStateMachine *m_machine = nullptr;
    QString m_currentAnimation;    // 基础层动画名
    QString m_overlayAnimation;    // 叠加层动画名（空串表示无叠加）
};

} // namespace LingChong

#endif // PETANIMATIONCONTROLLER_H
