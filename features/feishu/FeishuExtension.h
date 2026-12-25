#ifndef FEISHUEXTENSION_H
#define FEISHUEXTENSION_H

#include <QObject>
#include <QJsonObject>
#include <QJsonValue>
#include <QVariantList>
#include <QVariantMap>
#include <QStringList>

#include "interfaces/IFeature.h"
#include "integration/IConnector.h"

namespace DeskMate {

class FeishuConnector;
class ICredentialStore;

// 飞书扩展（REQ-232 / D-33）：把连接器包装成对用户可见、可配置、可对话的能力。
//
// D-33 的关键定性与上一轮不同：DeskMate是**独立分发**的程序，用户机器上不会有
// WorkBuddy 装的 CLI。因此授权必须由DeskMate自己完成（OAuth 授权码 + 本地回环回调），
// 不能借任何外部工具。
//
// 本类承担四件事：
//   ① 设置页展示：连接状态、已授权用户、能力清单
//   ② App 凭证：App ID / App Secret（存 Windows 凭据管理器，不落明文）
//   ③ 授权动作：连接（打开浏览器授权）/ 断开（清 token）
//   ④ 对话入口：把"查我这周打卡"翻译成一次查询，把原始数据交回对话层
//
// 明确不做：任何工时口径计算（REQ-232 范围外第 1 条）。
class FeishuExtension : public QObject, public IFeature
{
    Q_OBJECT
    Q_PROPERTY(QString stateText READ stateText NOTIFY stateChanged)
    Q_PROPERTY(bool connected READ isConnected NOTIFY stateChanged)
    Q_PROPERTY(bool connecting READ isConnecting NOTIFY stateChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY errorChanged)
    Q_PROPERTY(QString backendName READ backendName NOTIFY stateChanged)
    Q_PROPERTY(QVariantList capabilityList READ capabilityList NOTIFY stateChanged)
    Q_PROPERTY(QString appId READ appId WRITE setAppId NOTIFY appCredentialsChanged)
    Q_PROPERTY(bool appCredentialsReady READ appCredentialsReady NOTIFY appCredentialsChanged)
    Q_PROPERTY(QString authorizedUser READ authorizedUser NOTIFY stateChanged)
    Q_PROPERTY(bool authorizing READ isAuthorizing NOTIFY authorizationChanged)
    Q_PROPERTY(QString redirectUriHint READ redirectUriHint CONSTANT)
    Q_PROPERTY(QString lastConnectedAt READ lastConnectedAt NOTIFY stateChanged)

public:
    explicit FeishuExtension(FeishuConnector *connector,
                             ICredentialStore *creds = nullptr,
                             QObject *parent = nullptr);
    ~FeishuExtension() override;

    // ---- IFeature ----
    FeatureManifest manifest() const override;
    void initialize() override;
    void setEnabled(bool enabled) override;
    bool isEnabled() const override { return m_enabled; }
    void shutdown() override;   // 持有可能被销毁的指针，必须解除（铁律 12）

    // ---- App 凭证（设置页）----
    QString appId() const;
    void setAppId(const QString &id);
    Q_INVOKABLE void saveAppCredentials(const QString &appId, const QString &appSecret);
    // 清空飞书 App 凭证与已授权 token（用户换应用或彻底断开时用）。
    Q_INVOKABLE void clearAppCredentials();
    bool appCredentialsReady() const;

    // ---- 授权 ----
    // 发起授权：打开浏览器让用户同意。失败原因写进 lastError 并返回 false。
    Q_INVOKABLE bool startAuthorization();
    Q_INVOKABLE void cancelAuthorization();
    // 重新探测连接（不重新授权，仅校验现有 token 是否还有效）
    Q_INVOKABLE void connectFeishu();
    // 断开：清掉本地 token（用户下次要重新授权）
    Q_INVOKABLE void disconnectFeishu();

    Q_INVOKABLE QVariantMap queryCapability(const QString &capability,
                                            const QString &fromDate = QString(),
                                            const QString &toDate = QString(),
                                            const QString &query = QString());

    // ---- 跨重启保持连接（T-243）----
    // 用户诉求原话："上一次连接成功模型，或者是飞书，下一次打开软件还是需要保持连接"。
    //
    // 问题根因（实测确认）：FeishuConnector 的 m_state 只活在内存里，每次启动都是
    // Disconnected。设置页显示"已连接"是因为它读的是 authorizedUser / token 是否存在，
    // 与 connector 状态是两套东西——于是出现"设置页说已连接、一对话说没接入"这种
    // 前后矛盾。修法：启动时如果本地有 token，就**静默**探一次，把状态恢复成 Connected。
    //
    // 静默的含义：不弹错误、不改 lastError。没网/被撤销时就是"未连接"，用户点
    // 「重新检查连接」能拿到具体原因——启动时不该用红字糊用户一脸。
    void restoreSessionOnStartup();

    // 上次成功连上飞书的时间（ISO 字符串，空 = 从未成功）。与"当前状态"分开，
    // 因为用户想知道的是"这台机器上一次连上是什么时候"，而不是"此刻通不通"。
    QString lastConnectedAt() const { return m_lastConnectedAt; }

    // 供测试/诊断：轻量连通性自检，返回可展示的中文结论（不抛异常、不改 UI 状态）
    Q_INVOKABLE QString checkConnection();

    // ---- QML 可读 ----
    QString stateText() const;
    bool isConnected() const;
    bool isConnecting() const;
    bool isAuthorizing() const;
    QString lastError() const;
    QString backendName() const;
    QVariantList capabilityList() const;
    QString authorizedUser() const;
    // 需要在飞书后台登记的回调地址（固定端口，可事先展示）
    QString redirectUriHint() const;

    // ---- 对话入口（ConversationExtension 调用）----
    static QString matchIntent(const QString &text);
    // 这句话是不是在问"飞书连上没有"（T-243）。是则必须由程序如实回答，
    // 不能当普通聊天丢给模型——模型不知道真实状态，会编造。
    static bool isStatusQuery(const QString &text);
    // 用中文如实描述当前连接状况（供对话直接展示）
    QString describeStatus();
    bool runIntent(const QString &capabilityId,
                   const QString &userText,
                   QString *dataTextOut,
                   QString *errorOut);

    FeishuConnector *connector() const { return m_connector; }

signals:
    void stateChanged();
    void errorChanged();
    void appCredentialsChanged();
    void authorizationChanged();
    // 授权结果：ok=false 时 message 是可直接展示的中文原因
    void authorizationFinished(bool ok, const QString &message);
    // 需要用户手动打开链接时（浏览器没打开成功）
    void authUrlReady(const QString &url);

public:
    // ---- 授权快照 / 还原（T-249）----
    //
    // 用途只有一个，但要紧：自测里 E20 需要造出"未连接"状态来验引导文案，
    // 做法是调 disconnectFeishu()——而它按语义会连 token 一起清掉（用户点"断开"
    // 就是不希望程序再拿他的身份查数据，这个行为是对的）。问题在于自测借用它造状态，
    // **跑一次就把用户真实授权删了**，下次还得重新点授权。
    //
    // 放在本类而不是后端类上：后端指针在测试注入假后端时可能为 nullptr，
    // 而调用方（自测）不该关心这个。快照为空串表示本来就没有授权。
    QString exportAuthState() const;
    bool importAuthState(const QString &snapshot);

private:
    void refreshStateText();
    // T-943：日期解析抽入 integration/FeishuDateRange（纯函数，可单测）。
    // 本方法保留为薄委托，runIntent 调用点不变。
    static bool parseDateRange(const QString &text, QString *fromIso, QString *toIso);
    // 当前后端（默认就是 FeishuOAuthBackend）；测试注入假后端时可能为 nullptr
    class FeishuOAuthBackend *backend() const;

    // "上次成功连上的时间"落盘路径（与 token 分开存：token 在凭据管理器里，
    // 这个只是给人看的时间戳，不含任何敏感信息）
    static QString sessionStampPath();
    void saveConnectedStamp();
    void loadConnectedStamp();

    FeishuConnector *m_connector = nullptr;
    ICredentialStore *m_creds = nullptr;
    QString m_stateText;
    bool m_enabled = false;
    bool m_initialized = false;
    bool m_authorizing = false;
    QString m_lastAuthError;   // 授权过程中的失败原因（与连接错误分开存，避免互相覆盖）
    QString m_lastConnectedAt; // 上次成功连接时间（ISO），空 = 从未成功
};

} // namespace DeskMate

#endif // FEISHUEXTENSION_H
