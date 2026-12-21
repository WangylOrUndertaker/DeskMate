#ifndef WEBREADEXTENSION_H
#define WEBREADEXTENSION_H

#include <QObject>
#include "interfaces/IFeature.h"

namespace DeskMate {

class CapabilityBus;
class SettingsStore;
class IHttpClient;
class ICredentialStore;

// 直读网页插件（D-101 / T-984）：用户给 URL，直接抓正文交 AI，零搜索 API 成本。
//
// 用户拍板：「我不需要搜索服务……我给你一个连接，里面的内容不能直接拿到吗」
// ——能。本插件只做"给 URL → GET → 剥 HTML → 正文交模型"，不接任何搜索服务。
//
// 安全闸门（全部经 integration/WebPolicy 纯函数，B10 门禁强制）：
//   · 联网开关默认关；白名单（host/路径前缀，可多条）默认仅白名单；
//   · 全网模式独立开关默认关 + 每日上限（白名单内不计量）；
//   · 关闭自动重定向（Qt5.15 默认不跟随，这里显式声明防升级漂移），
//     3xx 如实报"页面要求跳转"，不偷偷跟到白名单外；
//   · 401/403/登录页如实报"需要登录态"，绝不编造内容（内网知识库 常见）。
//
// 取数类工具：directResult=false（B8）——正文是给 AI 的原料，不是给用户的答复。
class WebReadExtension : public QObject, public IFeature
{
    Q_OBJECT
public:
    WebReadExtension(CapabilityBus *bus, SettingsStore *settings,
                     IHttpClient *http, ICredentialStore *creds,
                     QObject *parent = nullptr);
    ~WebReadExtension() override;

    FeatureManifest manifest() const override;
    void initialize() override;
    void setEnabled(bool enabled) override;
    bool isEnabled() const override { return m_enabled; }
    void shutdown() override;   // 注销工具、置空指针（铁律 12）

    // ---- 站点令牌管理（设置页 SiteTokenCard 调用，D-101）----
    // 令牌本体只写凭据管理器（键 web.token.<host>.<access>，R7 不落明文）；
    // host→scheme 元数据存 SettingsStore（供列表展示与抓取时取用）。
    Q_INVOKABLE void saveWebToken(const QString &host, const QString &scheme,
                                  const QString &secret, const QString &access = QStringLiteral("read"));
    Q_INVOKABLE void removeWebToken(const QString &host);
    // T-997 / D-114：按设置迁移留下的备忘把旧凭据键搬到规范 host 键（幂等，initialize 自动调用）。
    Q_INVOKABLE void migrateLegacyCredentialKeys();

    // ---- 全网搜索 Key 管理（设置页 SearchServiceCard 调用，D-109）----
    // Key 本体只写凭据管理器（键 web.searchKey，R7/B12 不落明文）；
    // 卡片只显"已配/未配"，不显 Key 值。空=清除。
    Q_INVOKABLE void saveSearchKey(const QString &key);
    Q_INVOKABLE bool searchKeySet() const;

private:
    void registerTools();
    void unregisterTools();

    CapabilityBus *m_bus = nullptr;
    SettingsStore *m_settings = nullptr;
    IHttpClient *m_http = nullptr;
    ICredentialStore *m_creds = nullptr;
    bool m_enabled = false;
    bool m_initialized = false;
};

} // namespace DeskMate

#endif // WEBREADEXTENSION_H
