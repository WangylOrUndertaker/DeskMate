#ifndef SINGLEINSTANCEGUARD_H
#define SINGLEINSTANCEGUARD_H

#include <QObject>
#include <QLocalServer>
#include <QLocalSocket>

namespace SpiritPet {

// 单实例守护 + 本地命令通道（需求单 7.4：重复启动时激活已有实例，不产生第二个宠物）。
//
// 原理：第一个实例以固定名字创建 QLocalServer；后续实例连接失败即视为已有实例。
//
// 命令协议（文本行，以 '\n' 结尾；响应为一行 JSON + '\n'）：
//   activate                  激活窗口（默认：任何无法识别的命令都按激活处理，保持旧行为）
//   status                    返回运行状态 JSON（供 E2E 测试断言）
//   set-clickthrough <0|1>    设置鼠标穿透
//   snapshot <path>           截图保存到 path（GUI 线程内 grabWindow）
//   quit                      保存设置并退出
class SingleInstanceGuard : public QObject
{
    Q_OBJECT
public:
    explicit SingleInstanceGuard(QObject *parent = nullptr);

    // 尝试成为唯一实例。成功返回 true（本实例为首个实例）。
    // 若已有实例在运行，则向其发送激活消息并返回 false。
    bool tryLock();

    static QString serverNameStatic();

signals:
    // 已有实例收到一条命令。client 由调用方决定是否写回响应（写完由 guard 负责断开）。
    void commandReceived(const QString &line, QLocalSocket *client);

    // 向后兼容：等价于收到 activate（或未知命令）
    void activationRequested();

private slots:
    void onNewConnection();

private:
    QString serverName() const;

    QLocalServer m_server;
};

} // namespace SpiritPet

#endif // SINGLEINSTANCEGUARD_H
