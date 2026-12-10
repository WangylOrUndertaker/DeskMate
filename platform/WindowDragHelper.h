#pragma once

#include <QObject>
#include <QPoint>
#include <QSize>

#include <functional>

class QWindow;

namespace SpiritPet {

// 无边框子窗口的拖动助手（T-222）。
//
// 为什么不用 QML 的 `Window.startSystemMove()`：
//     Qt 5.15 在 Windows 上的实现是 `PostMessage(hwnd, WM_SYSCOMMAND, SC_DRAGMOVE)`，
//     它依赖窗口自身具备可拖动的标题栏框架。设置页/对话页是 `FramelessWindowHint`
//     （窗口样式为 WS_POPUP），SC_DRAGMOVE 落不到有效的非客户区，**用户按住拖不动**。
//     这个失败是静默的——代码看起来"接了"，`startSystemMove()` 也返回 true，只是没用。
//
// 做法：按下时记住"窗口位置 + 全局光标位置"，之后每次移动都用**全局光标**算位移。
//     不用 MouseArea 的局部坐标，因为窗口自己在动，局部坐标会跟着跳；
//     用 QCursor::pos() 就与窗口位置无关，天然跟手、不会抖。
//     这与宠物本体拖动（PetEngine::beginDrag/moveDrag）是同一套算法，已经过 E10 验证。
//
// 可测试性：光标位置经 `setCursorPositionProvider` 注入，selftest 可以喂一串假坐标，
//     然后断言窗口位置真的变了——验证的是"真实判定路径"，不是裸字段。
class WindowDragHelper : public QObject
{
    Q_OBJECT

public:
    explicit WindowDragHelper(QObject *parent = nullptr);

    // 注入光标位置来源（默认 QCursor::pos()）。selftest 用假坐标替换。
    void setCursorPositionProvider(std::function<QPoint()> provider);

    // QML 转发：按下 / 移动 / 松开。window 传 QML 的 Window 根对象。
    Q_INVOKABLE void begin(QObject *window);
    Q_INVOKABLE void moveStep();
    Q_INVOKABLE void end();

    bool isDragging() const { return m_dragging; }

    // 纯计算：窗口位置 = 按下时窗口位置 + (当前光标 - 按下时光标)。
    // 抽出来便于单点断言，不依赖真实鼠标。
    static QPoint computePosition(const QPoint &pressWindow, const QPoint &pressCursor,
                                  const QPoint &currentCursor);

    // 保证窗口至少有 kMinVisiblePx 留在屏幕内，避免"拖出去就找不回来"。
    static QPoint clampToScreen(const QPoint &pos, const QSize &windowSize);

    // 视为拖拽的最小位移（像素）：低于此值算点击，避免点关闭按钮时窗口抖动
    static constexpr int kDragThresholdPx = 3;
    // 拖出屏幕后至少保留的可见宽度/高度
    static constexpr int kMinVisiblePx = 60;

private:
    QPoint cursorPos() const;

    std::function<QPoint()> m_cursorProvider;
    QWindow *m_window = nullptr;
    QPoint m_pressCursor;
    QPoint m_pressWindow;
    bool m_pressed = false;
    bool m_dragging = false;
};

}    // namespace SpiritPet
