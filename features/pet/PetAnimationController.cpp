#include "PetAnimationController.h"

namespace SpiritPet {

PetAnimationController::PetAnimationController(EmotionStateMachine *machine, QObject *parent)
    : QObject(parent)
    , m_machine(machine)
{
    if (m_machine) {
        connect(m_machine, &EmotionStateMachine::moodChanged,
                this, &PetAnimationController::onMoodChanged);
        // 同一叠加态再次触发（T-908）：计数 +1，QML 据此 restart 动画
        connect(m_machine, &EmotionStateMachine::overlayRetriggered,
                this, &PetAnimationController::onOverlayRetriggered);

        // 用当前状态初始化动画名
        onMoodChanged(m_machine->baseMood(), m_machine->overlayMood());
    }
}

void PetAnimationController::onOverlayRetriggered(OverlayMood overlay)
{
    Q_UNUSED(overlay)
    ++m_overlayRetriggerCount;
    emit overlayRetriggered();
}

QString PetAnimationController::animationName(PetAnimation anim)
{
    switch (anim) {
    case PetAnimation::Breathing:  return QStringLiteral("breathing");
    case PetAnimation::Keyboard:   return QStringLiteral("keyboard");
    case PetAnimation::Yawn:       return QStringLiteral("yawn");
    case PetAnimation::CurlSleep:  return QStringLiteral("curlSleep");
    case PetAnimation::Drag:       return QStringLiteral("drag");
    case PetAnimation::Confused:   return QStringLiteral("confused");
    case PetAnimation::Celebrate:  return QStringLiteral("celebrate");
    case PetAnimation::Happy:      return QStringLiteral("happy");
    }
    return QStringLiteral("breathing");
}

void PetAnimationController::onMoodChanged(BaseMood base, OverlayMood overlay)
{
    applyBase(base);
    applyOverlay(overlay);
}

void PetAnimationController::applyBase(BaseMood base)
{
    QString next;
    switch (base) {
    case BaseMood::Idle:    next = animationName(PetAnimation::Breathing); break;
    case BaseMood::Working: next = animationName(PetAnimation::Keyboard);  break;
    case BaseMood::Sleepy:  next = animationName(PetAnimation::Yawn);      break;
    case BaseMood::Sleep:   next = animationName(PetAnimation::CurlSleep); break;
    }

    if (m_currentAnimation == next)
        return;
    m_currentAnimation = next;
    emit currentAnimationChanged();
}

void PetAnimationController::applyOverlay(OverlayMood overlay)
{
    QString next;
    switch (overlay) {
    case OverlayMood::Dragged:   next = animationName(PetAnimation::Drag);      break;
    case OverlayMood::Confused:  next = animationName(PetAnimation::Confused);  break;
    case OverlayMood::Celebrate: next = animationName(PetAnimation::Celebrate); break;
    case OverlayMood::Happy:     next = animationName(PetAnimation::Happy);     break;
    case OverlayMood::None:      next.clear();                                  break;
    }

    if (m_overlayAnimation == next)
        return;
    m_overlayAnimation = next;
    emit overlayAnimationChanged();
}

} // namespace SpiritPet
