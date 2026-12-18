#ifndef FEISHUOAUTHBACKEND_H
#define FEISHUOAUTHBACKEND_H

#include "integration/IFeishuBackend.h"

#include <QObject>
#include <QString>
#include <QUrl>
#include <QMutex>

class QTcpServer;
class QTcpSocket;

namespace DeskMate {

class IHttpClient;
class ICredentialStore;

// 飞书 OAuth 后端：DeskMate**自己**完成授权，不依赖任何外部命令行工具。
//
// 为什么必须是这条路（D-33）：DeskMate是独立分发的程序，别人的电脑上不会有 WorkBuddy
// 装的 lark-cli。上一轮"借本机 CLI 授权"的做法在开发机上看似能跑，在用户机器上
// 必然失败——用户实测对话里回"我没有接入飞书"就是这个原因。
//
// 授权流程（OAuth 2.0 授权码模式 + 本地回环回调）：
//   ① 用户在设置页填 App ID / App Secret（企业统一建应用，员工填一次）
//   ② DeskMate起一个只监听 127.0.0.1 的临时 HTTP 服务，拿到一个随机端口作 redirect_uri
//   ③ 用系统浏览器打开飞书授权页，用户点「同意」
//   ④ 飞书把 code 回传到 127.0.0.1 的回调，本类立刻用 code 换 user_access_token
//   ⑤ token 存进 Windows 凭据管理器（不落明文），过期前用 refresh_token 静默续期
//
// 关于"要不要用户去飞书后台申请权限"：应用身份（tenant_access_token）需要在后台
// 申请并发布权限，那是管理员才能做的；而**用户身份**（user_access_token）走的是
// 用户自己同意，开发者在后台配好重定向地址即可。本类走后者，普通员工也能自助完成。
class FeishuOAuthBackend : public QObject, public IFeishuBackend
{
    Q_OBJECT
public:
    explicit FeishuOAuthBackend(ICredentialStore *creds,
                                IHttpClient *http,
                                QObject *parent = nullptr);
    ~FeishuOAuthBackend() override;

    // ---- IFeishuBackend ----
    QString id() const override { return QStringLiteral("oauth"); }
    QString displayName() const override;
    bool available() const override;
    QString unavailableReason() const override;
    bool probe(QString *errorOut) override;
    bool call(const QString &capability,
              const QJsonObject &params,
              QJsonValue *result,
              QString *errorOut) override;
    QString authHint(const QStringList &missingScopes) override;

    // ---- App 凭证（设置页填写，存凭据管理器）----
    void setAppCredentials(const QString &appId, const QString &appSecret);
    // 清空 App 凭证与已授权 token。
    // 为什么需要：用户换飞书应用、或想彻底断开飞书时，必须有个"清干净"的入口。
    // 只覆盖不清空的话，旧 App ID 会一直留在凭据管理器里，设置页永远显示"已配置"，
    // 用户看不到"我现在连的是哪个应用"这件事已经变了。
    void clearAppCredentials();
    QString appId() const;
    bool hasAppCredentials() const;

    // ---- 授权（异步：浏览器授权不能阻塞 GUI 线程）----
    // 开始授权：起本地回调服务 + 打开浏览器。返回 false 时 errorOut 说明原因。
    bool startAuthorization(QString *errorOut);
    // 中止授权（关掉本地服务、作废本次 state）
    void cancelAuthorization();
    bool authorizing() const { return m_authorizing; }

    // 已授权？（本地有 token 且未过期；不发起网络调用。probe() 才做真实校验）
    bool hasToken() const;
    void signOut();

    // 本机将使用的回调地址（设置页要展示给用户，让他在飞书后台登记这个地址）。
    // 端口固定，因此这个值可以事先告诉用户。
    static QString redirectUriHint();

    // 当前登录的飞书用户 open_id（拿到 user_info 后填充；失败为空）
    QString userOpenId() const { return m_userOpenId; }
    QString userName() const { return m_userName; }

    // 上次保存 token 时的持久化失败原因（空 = 一切正常）。
    // 非空说明「授权只在本进程内有效，重启后需要重新授权」——
    // 设置页应当把它显式告诉用户，而不是让人以为已经连上了（T-248）。
    QString persistError() const { return m_persistError; }

    // ---- 授权状态的"快照 / 还原"（T-249）----
    //
    // 为什么需要（这不是为了测试而测试）：
    //   自测里 E20 要验"未连接时的引导文案"，做法是 disconnectFeishu() ——
    //   而那个方法按语义会把 token 一并清掉（用户点"断开"就是不希望再拿他的身份查数据）。
    //   于是**每跑一次自测，用户真实授权就被删了**，下次用还得重新点授权，
    //   正好违背用户这次的要求"飞书连接也别每次都授权"。
    //
    // 做法：断言前把当前授权快照成一段不透明字符串，断言后原样写回。
    // 用不透明字符串而不是暴露 Tokens 结构：调用方（自测）不需要知道里面有
    // 几个字段，也就不可能在以后被诱使去"顺手改一下某个字段"。
    // 无授权时返回空串；把空串写回等于保持无授权，不会凭空造出 token。
    QString exportAuthState() const;
    bool importAuthState(const QString &snapshot);

signals:
    void authorizationFinished(bool ok, const QString &message);
    void authUrlReady(const QString &url);   // 供 UI 展示/复制链接
    void persistErrorChanged();

private:
    struct Tokens {
        QString accessToken;
        QString refreshToken;
        qint64  accessExpireAt = 0;    // epoch 秒
        qint64  refreshExpireAt = 0;
        QString scope;
    };

    bool loadTokens(Tokens *out) const;
    void saveTokens(const Tokens &t);
    bool ensureAccessToken(QString *errorOut);
    bool refreshAccessToken(QString *errorOut);
    bool exchangeCode(const QString &code, const QString &redirectUri, QString *errorOut);
    bool fetchUserInfo(QString *errorOut);

    bool startCallbackServer(QString *redirectUri, QString *errorOut);
    void handleCallbackRequest(QTcpSocket *sock);
    void finishAuthorization(bool ok, const QString &message);
    static QString randomState();
    static QString describeApiError(const QByteArray &body);

    ICredentialStore *m_creds = nullptr;
    IHttpClient *m_http = nullptr;

    QTcpServer *m_server = nullptr;
    QString m_pendingState;
    QString m_pendingRedirectUri;
    bool m_authorizing = false;
    bool m_authorizationOk = false;

    QString m_userOpenId;
    QString m_userName;
    QString m_persistError;

    // 缓存，避免每次调用都读凭据管理器
    mutable Tokens m_tokens;
    mutable bool m_tokensLoaded = false;
    // D-110：保护 token 缓存。worker 线程查询续期（ensureAccessToken→refresh→saveTokens）
    // 与 GUI 线程授权（exchangeCode→saveTokens）/断开（signOut）并发。递归锁：
    // call→ensureAccessToken→loadTokens 嵌套安全。网络调用不持锁（见 .cpp）。
    mutable QMutex m_tokenMutex{QMutex::Recursive};
};

} // namespace DeskMate

#endif // FEISHUOAUTHBACKEND_H
