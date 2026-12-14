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

    // ⚠ 记住"改样式前它到底是不是可见的"。
    //
    // 这里必须 hide→show 一轮才能让任务栏刷新显示状态，但**不能让 show 无条件执行**：
    // 本函数的职责是"改任务栏样式"，不是"把这个窗口显示出来"。
    //
    // 无条件 SW_SHOW 曾经造成一个用户可见的真缺陷（T-283）：
    //   attachMenuWindow() 里依次调用 hideFromTaskbar(true) → setVisible(false)。
    //   hideFromTaskbar 先把菜单窗 SW_SHOW 出来；紧接着 QWindow::setVisible(false)
    //   因为 Qt 内部记录的 visible 状态**仍然是 false**，被判成"没有变化"而直接返回，
    //   原生的那个窗口就留在屏幕上了 —— 用户看到的是"软件一启动，右键菜单就弹着"。
    //   同理它也影响气泡窗（T-280 那个"160×160 透明方块凭空显示"）。
    //
    // 判据用 IsWindowVisible 而不是 QWindow::isVisible()：要问的是**原生窗口**当前
    // 到底可不可见，而这正是我们马上要破坏再恢复的东西。QWindow::isVisible() 反映的是
    // Qt 的意图，在"原生已被 SW_SHOW、但 Qt 仍以为隐藏"的错位状态下会说谎。
    const bool wasVisible = IsWindowVisible(hwnd) != 0;

    ShowWindow(hwnd, SW_HIDE);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    if (wasVisible)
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
