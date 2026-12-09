#include "SystemIntegrationWin.h"

#include <QWindow>

#include <windows.h>
#include <windowsx.h>

namespace SpiritPet {

SystemIntegrationWin::SystemIntegrationWin(QObject *parent)
    : QObject(parent)
{
}

void SystemIntegrationWin::attach(QWindow *window)
{
    m_window = window;
    if (window)
        applyFlags();
}

void SystemIntegrationWin::setAlwaysOnTop(bool enabled)
{
    if (m_alwaysOnTop == enabled)
        return;
    m_alwaysOnTop = enabled;
    applyFlags();
}

void SystemIntegrationWin::setClickThrough(bool enabled)
{
    if (m_clickThrough == enabled)
        return;
    m_clickThrough = enabled;
    applyFlags();
}

void SystemIntegrationWin::hideFromTaskbar(bool hidden)
{
    if (!m_window)
        return;

    const HWND hwnd = reinterpret_cast<HWND>(m_window->winId());
    if (!hwnd)
        return;

    // 任务栏显示与窗口 Owner 有关：无 Owner 的顶层窗口会出现在任务栏。
    //做法：给窗口设置 WS_EX_TOOLWINDOW 扩展样式，任务栏即不再显示该窗口。
    LONG_PTR style = GetWindowLongPtr(hwnd, GWL_EXSTYLE);
    if (hidden)
        style |= WS_EX_TOOLWINDOW;
    else
        style &= ~WS_EX_TOOLWINDOW;
    SetWindowLongPtr(hwnd, GWL_EXSTYLE, style);

    // 需要隐藏再显示才能让任务栏刷新显示状态
    ShowWindow(hwnd, SW_HIDE);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    ShowWindow(hwnd, SW_SHOW);
}

void SystemIntegrationWin::applyFlags()
{
    if (!m_window)
        return;

    const HWND hwnd = reinterpret_cast<HWND>(m_window->winId());
    if (!hwnd)
        return;

    // 置顶：HWND_TOPMOST + 保留现有位置和尺寸
    if (m_alwaysOnTop) {
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    } else {
        SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }

    // 点击穿透：WS_EX_TRANSPARENT + WS_EX_LAYERED 组合
    LONG_PTR exStyle = GetWindowLongPtr(hwnd, GWL_EXSTYLE);
    if (m_clickThrough) {
        exStyle |= WS_EX_TRANSPARENT | WS_EX_LAYERED;
    } else {
        exStyle &= ~(WS_EX_TRANSPARENT | WS_EX_LAYERED);
    }
    SetWindowLongPtr(hwnd, GWL_EXSTYLE, exStyle);
}

} // namespace SpiritPet
