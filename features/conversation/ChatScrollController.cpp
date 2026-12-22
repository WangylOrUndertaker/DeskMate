#include "ChatScrollController.h"

#include <QTimer>
#include <QMetaObject>
#include <QVariant>

namespace DeskMate {

ChatScrollController::ChatScrollController(QObject *parent)
    : QObject(parent)
{
    m_settleTimer.setSingleShot(true);
    m_settleTimer.setInterval(150);
    m_locateSettleTimer.setSingleShot(true);
    m_locateSettleTimer.setInterval(60);
    m_highlightClearTimer.setSingleShot(true);
    m_highlightClearTimer.setInterval(2200);
    m_loadSettleTimer.setSingleShot(true);
    m_loadSettleTimer.setInterval(80);

    connect(&m_settleTimer, &QTimer::timeout, this, [this]() {
        // 已在底部即认定首屏稳定；否则补置底重试（最多 10 次 / 1.5s）。
        if (!m_initialBottomDone && !callAtBottom() && m_initialBottomRetries < 10) {
            m_initialBottomRetries += 1;
            callScrollBottom();
            m_settleTimer.start();
            return;
        }
        setInitialBottomDone(true);
        if (callHasMore())
            requestLoadOlder();
    });
    connect(&m_locateSettleTimer, &QTimer::timeout, this, [this]() {
        if (m_highlightIndex >= 0)
            callScrollIndex(m_highlightIndex);
    });
    connect(&m_highlightClearTimer, &QTimer::timeout, this, [this]() {
        setHighlight(-1);
    });
    connect(&m_loadSettleTimer, &QTimer::timeout, this, [this]() {
        callEndAnchor();
        setLoadingOlder(false);
        if (callHasMore())
            requestLoadOlder();
    });
}

void ChatScrollController::callScrollBottom()
{
    if (m_bridge)
        QMetaObject::invokeMethod(m_bridge, "scrollToBottom", Qt::DirectConnection);
}

void ChatScrollController::callScrollIndex(int row)
{
    if (m_bridge)
        QMetaObject::invokeMethod(m_bridge, "scrollToIndex", Qt::DirectConnection,
                                  Q_ARG(QVariant, row));
}

void ChatScrollController::callBeginAnchor()
{
    if (m_bridge)
        QMetaObject::invokeMethod(m_bridge, "beginPrependAnchor", Qt::DirectConnection);
}

void ChatScrollController::callEndAnchor()
{
    if (m_bridge)
        QMetaObject::invokeMethod(m_bridge, "endPrependAnchor", Qt::DirectConnection);
}

int ChatScrollController::callLoadOlder(int n)
{
    if (!m_bridge)
        return 0;
    QVariant ret;
    QMetaObject::invokeMethod(m_bridge, "loadOlder", Qt::DirectConnection,
                              Q_RETURN_ARG(QVariant, ret), Q_ARG(QVariant, n));
    return ret.toInt();
}

bool ChatScrollController::callHasMore()
{
    if (!m_bridge)
        return false;
    QVariant ret;
    QMetaObject::invokeMethod(m_bridge, "hasMoreOlder", Qt::DirectConnection,
                              Q_RETURN_ARG(QVariant, ret));
    return ret.toBool();
}

double ChatScrollController::callContentY()
{
    if (!m_bridge)
        return 0;
    QVariant ret;
    QMetaObject::invokeMethod(m_bridge, "contentY", Qt::DirectConnection,
                              Q_RETURN_ARG(QVariant, ret));
    return ret.toDouble();
}

double ChatScrollController::callNearTopTh()
{
    if (!m_bridge)
        return 0;
    QVariant ret;
    QMetaObject::invokeMethod(m_bridge, "nearTopThreshold", Qt::DirectConnection,
                              Q_RETURN_ARG(QVariant, ret));
    return ret.toDouble();
}

bool ChatScrollController::callAtBottom()
{
    if (!m_bridge)
        return true;
    QVariant ret;
    QMetaObject::invokeMethod(m_bridge, "atBottom", Qt::DirectConnection,
                              Q_RETURN_ARG(QVariant, ret));
    return ret.toBool();
}

void ChatScrollController::setHighlight(int i)
{
    if (m_highlightIndex == i)
        return;
    m_highlightIndex = i;
    emit highlightChanged(i);
}

void ChatScrollController::setInitialBottomDone(bool d)
{
    if (m_initialBottomDone == d)
        return;
    m_initialBottomDone = d;
    emit initialBottomDoneChanged(d);
}

void ChatScrollController::setLoadingOlder(bool l)
{
    if (m_loadingOlder == l)
        return;
    m_loadingOlder = l;
    emit loadingOlderChanged(l);
}

void ChatScrollController::scheduleBottom()
{
    callScrollBottom();
    m_settleTimer.start();
}

void ChatScrollController::enterChat()
{
    setInitialBottomDone(false);
    m_initialBottomRetries = 0;
    scheduleBottom();
}

void ChatScrollController::resetForSession()
{
    setHighlight(-1);
    m_highlightClearTimer.stop();
    setInitialBottomDone(false);
    m_initialBottomRetries = 0;
    setLoadingOlder(false);
    scheduleBottom();
}

void ChatScrollController::jumpToBottom()
{
    callScrollBottom();
}

void ChatScrollController::onBusyFinished()
{
    callScrollBottom();
}

void ChatScrollController::onContentHeightChanged()
{
    if (!m_initialBottomDone)
        scheduleBottom();
}

void ChatScrollController::onNearTop()
{
    requestLoadOlder();
}

void ChatScrollController::revealFromSearch(int msgIndex, int row)
{
    if (msgIndex < 0 || row < 0)
        return;
    setHighlight(msgIndex);
    m_highlightClearTimer.start();
    callScrollIndex(row);
    m_locateSettleTimer.start();
}

void ChatScrollController::requestLoadOlder()
{
    if (m_loadingOlder || !m_initialBottomDone)
        return;
    if (!callHasMore())
        return;
    if (callContentY() > callNearTopTh())
        return;
    setLoadingOlder(true);
    callBeginAnchor();
    const int added = callLoadOlder(25);
    if (added <= 0) {
        setLoadingOlder(false);
        return;
    }
    m_loadSettleTimer.start();
}

} // namespace DeskMate