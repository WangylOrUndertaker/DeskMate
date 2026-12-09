#ifndef ICONNECTOR_H
#define ICONNECTOR_H

#include <QString>
#include <QStringList>

namespace SpiritPet {

// 连接器状态：外部系统接入的生命周期
enum class ConnectorState {
    Disconnected,   // 未连接
    Connecting,     // 连接中
    Connected,      // 已连接
    Error           // 出错（可重连）
};

// 集成层接口：统一外部系统接入（飞书 / WorkBuddy / 其他）。
// 能力层只依赖本接口，不依赖任何具体外部系统；更换 API 版本或增加新系统只改集成层实现。
// 详见 docs/dev/ARCHITECTURE.md 第三章。
class IConnector
{
public:
    virtual ~IConnector() = default;

    // 连接器唯一标识，如 "feishu" / "workbuddy"
    virtual QString id() const = 0;

    // 当前连接状态
    virtual ConnectorState state() const = 0;

    // 发起连接（异步；状态经 stateChanged 通知）
    virtual void connect() = 0;

    // 断开连接（同步；调用后 state() 必须为 Disconnected）
    virtual void disconnect() = 0;

    // 本连接器提供的能力列表，如 {"messages", "calendar"}
    virtual QStringList capabilities() const = 0;
};

} // namespace SpiritPet

#endif // ICONNECTOR_H
