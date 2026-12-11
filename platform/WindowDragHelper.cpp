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

    // 整窗完整落在可用区内（T-908）。
    // 旧版是"至少保留 N 像素可见"，结果宠物能被拖成屏幕边缘的一条缝，
    // 用户找不到它。用户要求："宠物一定不能超过屏幕范围"。
    // 左/上：左上角不得越过屏幕左上角；
    // 右/下：右下角不得越过屏幕右下角。
    x = qMax(x, avail.left());
    y = qMax(y, avail.top());
    x = qMin(x, avail.right() - windowSize.width() + 1);
    y = qMin(y, avail.bottom() - windowSize.height() + 1);

    // 窗口比屏幕还大（极端分辨率/超小屏）时，上式会反转：
    // 此时以"左上角贴住屏幕左上角"为准，保证至少能看到宠物头部。
    if (x < avail.left())
        x = avail.left();
    if (y < avail.top())
        y = avail.top();
    return QPoint(x, y);
}

}    // namespace SpiritPet
