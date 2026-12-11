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

namespace SpiritPet {

class FeishuConnector;
class ICredentialStore;

// 飞书扩展（REQ-232 / D-33）：把连接器包装成对用户可见、可配置、可对话的能力。
//
// D-33 的关键定性与上一轮不同：灵宠是**独立分发**的程序，用户机器上不会有
// WorkBuddy 装的 CLI。因此授权必须由灵宠自己完成（OAuth 授权码 + 本地回环回调），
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
                                            const QString &toDate = QString());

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

private:
    void refreshStateText();
    static bool parseDateRange(const QString &text, QString *fromIso, QString *toIso);
    // 当前后端（默认就是 FeishuOAuthBackend）；测试注入假后端时可能为 nullptr
    class FeishuOAuthBackend *backend() const;

    FeishuConnector *m_connector = nullptr;
    ICredentialStore *m_creds = nullptr;
    QString m_stateText;
    bool m_enabled = false;
    bool m_initialized = false;
    bool m_authorizing = false;
    QString m_lastAuthError;   // 授权过程中的失败原因（与连接错误分开存，避免互相覆盖）
};

} // namespace SpiritPet

#endif // FEISHUEXTENSION_H
