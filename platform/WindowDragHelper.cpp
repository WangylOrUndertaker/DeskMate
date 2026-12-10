#include "platform/WindowDragHelper.h"

#include <QCursor>
#include <QGuiApplication>
#include <QScreen>
#include <QWindow>

namespace SpiritPet {

WindowDragHelper::WindowDragHelper(QObject *parent)
    : QObject(parent)
{
}

void WindowDragHelper::setCursorPositionProvider(std::function<QPoint()> provider)
{
    m_cursorProvider = std::move(provider);
}

QPoint WindowDragHelper::cursorPos() const
{
    return m_cursorProvider ? m_cursorProvider() : QCursor::pos();
}

void WindowDragHelper::begin(QObject *window)
{
    m_window = qobject_cast<QWindow *>(window);
    if (!m_window)
        return;
    m_pressCursor = cursorPos();
    m_pressWindow = m_window->position();
    m_pressed = true;
    m_dragging = false;
}

void WindowDragHelper::moveStep()
{
    if (!m_pressed || !m_window)
        return;

    const QPoint delta = cursorPos() - m_pressCursor;
    // 阈值：低于 kDragThresholdPx 不认为是拖动，避免点按钮时窗口轻微位移
    if (!m_dragging && (qAbs(delta.x()) + qAbs(delta.y())) < kDragThresholdPx)
        return;
    m_dragging = true;

    const QPoint target = computePosition(m_pressWindow, m_pressCursor, cursorPos());
    m_window->setPosition(clampToScreen(target, m_window->size()));
}

void WindowDragHelper::end()
{
    m_pressed = false;
    m_dragging = false;
}

QPoint WindowDragHelper::computePosition(const QPoint &pressWindow, const QPoint &pressCursor,
                                         const QPoint &currentCursor)
{
    return pressWindow + (currentCursor - pressCursor);
}

QPoint WindowDragHelper::clampToScreen(const QPoint &pos, const QSize &windowSize)
{
    // 以窗口中心所在屏幕为准（拖到双屏交界处时行为可预期）
    const QPoint center = pos + QPoint(windowSize.width() / 2, windowSize.height() / 2);
    QScreen *screen = QGuiApplication::screenAt(center);
    if (!screen)
        screen = QGuiApplication::screenAt(pos);
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    if (!screen)
        return pos;

    const QRect avail = screen->availableGeometry();
    int x = pos.x();
    int y = pos.y();

    // 左/上：窗口左上角不能越过屏幕边缘
    x = qMax(x, avail.left());
    y = qMax(y, avail.top());
    // 右/下：至少保留 kMinVisiblePx 可见（窗口比屏幕大时也不能反转为负）
    x = qMin(x, avail.right() - kMinVisiblePx + 1);
    y = qMin(y, avail.bottom() - kMinVisiblePx + 1);
    if (x < avail.left())
        x = avail.left();
    if (y < avail.top())
        y = avail.top();
    return QPoint(x, y);
}

}    // namespace SpiritPet
