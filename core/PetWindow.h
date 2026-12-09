#ifndef PETWINDOW_H
#define PETWINDOW_H

#include <QQuickWindow>

namespace LingChong {

// 宠物主窗口（需求单 3.1/7.1）。
// 无边框、透明背景、始终置顶、任务栏不显示，不抢前台焦点。
class PetWindow : public QQuickWindow
{
    Q_OBJECT
public:
    explicit PetWindow(QWindow *parent = nullptr);

    // 拖动结束后把最终位置通知给上层持久化
    void notifyMoved(const QPointF &pos);

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;

signals:
    void dragStarted();
    void dragFinished(const QPointF &finalPos);
    void clicked();

private:
    bool m_dragging = false;
    QPoint m_dragOffset;
    QPoint m_pressPos;     // 按下时位置，用于区分点击与拖动
};

} // namespace LingChong

#endif // PETWINDOW_H
