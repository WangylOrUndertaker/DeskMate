#include "PetWindow.h"

namespace LingChong {

// 判定“拖动”与“点击”的位移阈值（像素）
static constexpr int kDragThreshold = 4;

PetWindow::PetWindow(QWindow *parent)
    : QQuickWindow(parent)
{
    setFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint
             | Qt::Tool                      // 不在任务栏显示
             | Qt::WindowDoesNotAcceptFocus); // 不抢前台焦点

    setTitle(QStringLiteral("灵宠"));
    setColor(Qt::transparent);
}

void PetWindow::notifyMoved(const QPointF &pos)
{
    emit dragFinished(pos);
}

void PetWindow::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton)
        return;

    m_dragging = true;
    m_dragOffset = event->globalPos() - position();
    m_pressPos = position();
    emit dragStarted();
    event->accept();
}

void PetWindow::mouseReleaseEvent(QMouseEvent *event)
{
    if (!m_dragging)
        return;

    m_dragging = false;

    // 位移小于阈值视为点击，否则视为拖动结束
    const QPoint delta = position() - m_pressPos;
    if (delta.manhattanLength() <= kDragThreshold)
        emit clicked();
    else
        emit dragFinished(QPointF(position()));

    event->accept();
}

void PetWindow::mouseMoveEvent(QMouseEvent *event)
{
    if (!m_dragging)
        return;

    const QPoint target = event->globalPos() - m_dragOffset;
    setPosition(target);
    event->accept();
}

void PetWindow::mouseDoubleClickEvent(QMouseEvent *event)
{
    // 双击交给上层处理（如切换大小档位），这里仅转发点击语义
    emit clicked();
    event->accept();
}

} // namespace LingChong
