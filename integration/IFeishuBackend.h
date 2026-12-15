#ifndef IFEISHUBACKEND_H
#define IFEISHUBACKEND_H

#include <QString>
#include <QStringList>
#include <QJsonObject>
#include <QJsonValue>
#include <optional>

namespace DeskMate {

// 飞书后端抽象（REQ-232 §7 风险 1 的处置）。
//
// 为什么要有这层：DeskMate跟飞书打交道的方式可能有多条，且选哪条取决于用户环境。
//   · 生产实现：FeishuOAuthBackend——DeskMate自己走 OAuth 授权码流程，不依赖任何外部 CLI。
//     （D-33 的结论：早期曾借用本机 lark-cli，但那是 WorkBuddy 装的，
//      DeskMate要独立分发给别人，别人机器上没有它，因此该方案已被推翻删除。）
//   · 测试实现：E19 里的 FakeBackend——精确构造四种连接状态，断言才稳定。
// 上层（FeishuConnector / FeishuExtension / 对话入口）只认本接口，不关心具体实现。
class IFeishuBackend
{
public:
    virtual ~IFeishuBackend() = default;

    // 后端标识，用于设置页如实展示"当前通过什么方式连接"：如 "oauth"
    virtual QString id() const = 0;

    // 面向用户的说明（一句话，中文）
    virtual QString displayName() const = 0;

    // 后端当前是否可用（如凭证是否已填写）。不可用时 connect() 应立即给出明确原因，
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

    // 未授权时给用户的授权指引（一句可操作的中文，如"去设置页点连接飞书"）。
    // 空字符串表示该后端无法给出指引。
    virtual QString authHint(const QStringList &missingScopes) = 0;
};

} // namespace DeskMate

#endif // IFEISHUBACKEND_H
