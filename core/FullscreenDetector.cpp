#include "FullscreenDetector.h"

#include <QGuiApplication>
#include <QScreen>

#include <windows.h>

namespace LingChong {

FullscreenDetector::FullscreenDetector(QObject *parent)
    : QObject(parent)
{
    // 2 秒轮询一次：足够及时，且几乎不占 CPU
    m_timer.setInterval(2000);
    connect(&m_timer, &QTimer::timeout, this, &FullscreenDetector::check);
}

void FullscreenDetector::setEnabled(bool enabled)
{
    if (m_enabled == enabled)
        return;
    m_enabled = enabled;
    if (enabled) {
        m_timer.start();
    } else {
        m_timer.stop();
        if (m_lastFullscreen) {
            m_lastFullscreen = false;
            emit fullscreenChanged(false);
        }
    }
}

void FullscreenDetector::setInterval(int intervalMs)
{
    m_timer.setInterval(qMax(500, intervalMs));
}

void FullscreenDetector::check()
{
    const bool fullscreen = isForegroundFullscreen();
    if (fullscreen != m_lastFullscreen) {
        m_lastFullscreen = fullscreen;
        emit fullscreenChanged(fullscreen);
    }
}

bool FullscreenDetector::isForegroundFullscreen() const
{
    const HWND hwnd = GetForegroundWindow();
    if (!hwnd || hwnd == GetDesktopWindow() || hwnd == GetShellWindow())
        return false;

    // 忽略最小化的窗口
    if (IsIconic(hwnd))
        return false;

    // 前台窗口尺寸覆盖所在屏幕整个区域即视为全屏
    RECT windowRect;
    if (!GetWindowRect(hwnd, &windowRect))
        return false;

    // 用窗口中心点所在屏幕判断，兼容多显示器
    const LONG centerX = (windowRect.left + windowRect.right) / 2;
    const LONG centerY = (windowRect.top + windowRect.bottom) / 2;
    const HMONITOR monitor = MonitorFromPoint({centerX, centerY}, MONITOR_DEFAULTTONEAREST);
    if (!monitor)
        return false;

    MONITORINFO monitorInfo;
    monitorInfo.cbSize = sizeof(monitorInfo);
    if (!GetMonitorInfo(monitor, &monitorInfo))
        return false;

    const RECT &monitorRect = monitorInfo.rcMonitor;
    const bool coversScreen =
        windowRect.left <= monitorRect.left &&
        windowRect.top <= monitorRect.top &&
        windowRect.right >= monitorRect.right &&
        windowRect.bottom >= monitorRect.bottom;

    return coversScreen;
}

} // namespace LingChong
