#ifndef FULLSCREENDETECTOR_H
#define FULLSCREENDETECTOR_H

#include <QObject>
#include <QTimer>

namespace SpiritPet {

// 全屏应用检测（需求单 7.2：检测到全屏应用时自动隐藏宠物，退出全屏后恢复）。
// 通过轮询前台窗口尺寸是否覆盖整个屏幕来判断，不依赖任何外部库。
class FullscreenDetector : public QObject
{
    Q_OBJECT
public:
    explicit FullscreenDetector(QObject *parent = nullptr);

    void setEnabled(bool enabled);
    bool isEnabled() const { return m_enabled; }

    void setInterval(int intervalMs);

signals:
    // 全屏状态发生变化
    void fullscreenChanged(bool fullscreen);

private slots:
    void check();

private:
    bool isForegroundFullscreen() const;

    QTimer m_timer;
    bool m_enabled = true;
    bool m_lastFullscreen = false;
};

} // namespace SpiritPet

#endif // FULLSCREENDETECTOR_H
