#ifndef CHATSCROLLCONTROLLER_H
#define CHATSCROLLCONTROLLER_H

#include <QObject>
#include <QTimer>
#include <functional>

namespace DeskMate {

class ChatScrollController : public QObject
{
    Q_OBJECT
public:
    explicit ChatScrollController(QObject *parent = nullptr);

    // QML JS 桥对象（方法经 QMetaObject::invokeMethod 调用）。不持有所有权。
    void setBridge(QObject *b) { m_bridge = b; }

    void enterChat();
    void resetForSession();
    void jumpToBottom();
    void onBusyFinished();
    void onContentHeightChanged();
    void onNearTop();
    void revealFromSearch(int msgIndex, int row);
    void requestLoadOlder();

    int highlightIndex() const { return m_highlightIndex; }
    bool initialBottomDone() const { return m_initialBottomDone; }
    bool loadingOlder() const { return m_loadingOlder; }

signals:
    void highlightChanged(int index);
    void initialBottomDoneChanged(bool done);
    void loadingOlderChanged(bool loading);

private:
    void scheduleBottom();
    void setHighlight(int i);
    void setInitialBottomDone(bool d);
    void setLoadingOlder(bool l);
    void callScrollBottom();
    void callScrollIndex(int row);
    void callBeginAnchor();
    void callEndAnchor();
    int callLoadOlder(int n);
    bool callHasMore();
    double callContentY();
    double callNearTopTh();
    bool callAtBottom();

    QObject *m_bridge = nullptr;

    QTimer m_settleTimer;
    QTimer m_locateSettleTimer;
    QTimer m_highlightClearTimer;
    QTimer m_loadSettleTimer;
    bool m_initialBottomDone = false;
    int m_initialBottomRetries = 0;
    bool m_loadingOlder = false;
    int m_highlightIndex = -1;
};

} // namespace DeskMate

#endif // CHATSCROLLCONTROLLER_H