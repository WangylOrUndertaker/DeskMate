#ifndef SYSTEMINTEGRATIONWIN_H
#define SYSTEMINTEGRATIONWIN_H

#include <QObject>

class QWindow;

namespace SpiritPet {

// Windows 平台集成（需求单 7.1/7.2/7.4：窗口置顶、点击穿透、任务栏隐藏）。
// 平台相关代码集中在此文件，便于后续移植到其他平台时替换实现。
class SystemIntegrationWin : public QObject
{
    Q_OBJECT
public:
    explicit SystemIntegrationWin(QObject *parent = nullptr);

    // 绑定需要受控的窗口（需在窗口 show 之前或之后调用均可）
    void attach(QWindow *window);

    // 设置窗口始终置顶
    void setAlwaysOnTop(bool enabled);

    // 设置鼠标点击穿透（穿透后宠物只显示不接收点击，用于“勿扰/观察模式”）
    void setClickThrough(bool enabled);

    // 从任务栏隐藏窗口（保留 Alt+Tab 可见性可按需扩展）
    void hideFromTaskbar(bool hidden);

    bool isAlwaysOnTop() const { return m_alwaysOnTop; }
    bool isClickThrough() const { return m_clickThrough; }

private:
    void applyFlags();

    QWindow *m_window = nullptr;
    bool m_alwaysOnTop = true;
    bool m_clickThrough = false;
};

} // namespace SpiritPet

#endif // SYSTEMINTEGRATIONWIN_H
