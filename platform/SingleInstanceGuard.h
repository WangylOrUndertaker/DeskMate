#ifndef SINGLEINSTANCEGUARD_H
#define SINGLEINSTANCEGUARD_H

#include <QObject>
#include <QLocalServer>

namespace LingChong {

// 单实例守护（需求单 7.4：重复启动时激活已有实例，不产生第二个宠物）。
// 原理：第一个实例以固定名字创建 QLocalServer；后续实例连接失败即视为已有实例。
class SingleInstanceGuard : public QObject
{
    Q_OBJECT
public:
    explicit SingleInstanceGuard(QObject *parent = nullptr);

    // 尝试成为唯一实例。成功返回 true（本实例为首个实例）。
    // 若已有实例在运行，则向其发送激活消息并返回 false。
    bool tryLock();

signals:
    // 已有实例收到的消息（当前仅用于“再次启动时激活窗口”）
    void activationRequested();

private slots:
    void onNewConnection();

private:
    QString serverName() const;

    QLocalServer m_server;
};

} // namespace LingChong

#endif // SINGLEINSTANCEGUARD_H
