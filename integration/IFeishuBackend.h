#ifndef IFEISHUBACKEND_H
#define IFEISHUBACKEND_H

#include <QString>
#include <QStringList>
#include <QJsonObject>
#include <QJsonValue>
#include <optional>

namespace SpiritPet {

// 飞书后端抽象（REQ-232 §7 风险 1 的处置）。
//
// 为什么要有这层：灵宠跟飞书打交道有两条完全不同的路——
//   ① 借本机 lark-cli 的授权（用户零操作，但依赖 CLI 存在）
//   ② 灵宠自己走 OAuth（不依赖 CLI，但要用户填 App Secret 并扫码）
// 上层（FeishuConnector / FeishuExtension / 对话入口）只认本接口，不关心是哪条路。
// 将来要独立分发时，新增一个 DirectOAuthBackend 即可，上层一行不用改。
class IFeishuBackend
{
public:
    virtual ~IFeishuBackend() = default;

    // 后端标识，用于设置页如实展示"当前通过什么方式连接"：如 "lark-cli" / "oauth"
    virtual QString id() const = 0;

    // 面向用户的说明（一句话，中文）
    virtual QString displayName() const = 0;

    // 后端当前是否可用（如 CLI 是否存在于 PATH）。不可用时 connect() 应立即给出明确原因，
    // 而不是让用户等到超时。
    virtual bool available() const = 0;
    virtual QString unavailableReason() const = 0;

    // 探测授权状态：成功 = 已授权且能实际调通；失败 = 返回原因（中文）。
    // 实现必须真的发起一次轻量调用，不能只读本地标志——本地标志为"已登录"
    // 但 token 失效时，读标志会说谎。
    virtual bool probe(QString *errorOut) = 0;

    // 调用一个飞书能力。
    //   capability：能力 id（见 FeishuCapabilities）
    //   params：该能力自己的参数（已由上层校验过必填项）
    //   result：成功时写入接口返回的 data 节点（不含 ok 包装）
    // 返回 false 时 errorOut 必须是可直接展示给用户的中文原因。
    virtual bool call(const QString &capability,
                      const QJsonObject &params,
                      QJsonValue *result,
                      QString *errorOut) = 0;

    // 未授权时给用户的授权指引（一条可复制执行的命令或一个链接）。
    // 空字符串表示该后端无法用一条命令解决（需要去后台操作）。
    virtual QString authHint(const QStringList &missingScopes) = 0;
};

} // namespace SpiritPet

#endif // IFEISHUBACKEND_H
