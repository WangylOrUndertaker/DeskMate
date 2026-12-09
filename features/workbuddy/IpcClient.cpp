#include "IpcClient.h"

#include <QJsonDocument>
#include <QJsonObject>

namespace SpiritPet {

// 重连间隔：主程序未启动时避免频繁尝试连接
static constexpr int kReconnectMs = 3000;

IpcClient::IpcClient(QObject *parent)
    : QObject(parent)
{
    connect(&m_socket, &QLocalSocket::connected, this, &IpcClient::onConnected);
    connect(&m_socket, &QLocalSocket::disconnected, this, &IpcClient::onDisconnected);
    connect(&m_socket, &QLocalSocket::readyRead, this, &IpcClient::onReadyRead);

    m_reconnectTimer.setInterval(kReconnectMs);
    connect(&m_reconnectTimer, &QTimer::timeout, this, &IpcClient::tryConnect);
}

void IpcClient::setServerName(const QString &name)
{
    m_serverName = name;
}

void IpcClient::start()
{
    tryConnect();
    m_reconnectTimer.start();
}

void IpcClient::stop()
{
    m_reconnectTimer.stop();
    m_socket.abort();
    if (m_connected) {
        m_connected = false;
        emit connectionChanged(false);
    }
}

void IpcClient::tryConnect()
{
    if (m_connected)
        return;
    // 异步连接，结果通过 connected/disconnected 信号处理
    m_socket.connectToServer(m_serverName);
}

void IpcClient::onConnected()
{
    m_connected = true;
    emit connectionChanged(true);
}

void IpcClient::onDisconnected()
{
    if (!m_connected)
        return;
    m_connected = false;
    emit connectionChanged(false);
}

void IpcClient::onReadyRead()
{
    // 协议待定：当前实现假设每条消息为一个完整 JSON 文档
    const QByteArray payload = m_socket.readAll();
    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(payload, &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject())
        return;

    const QJsonArray tasks = doc.object().value(QLatin1String("tasks")).toArray();
    emit tasksReceived(tasks);
}

} // namespace SpiritPet
