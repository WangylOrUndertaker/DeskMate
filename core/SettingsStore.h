#ifndef SETTINGSSTORE_H
#define SETTINGSSTORE_H

#include <QObject>
#include <QJsonObject>
#include <QPointF>
#include <QStringList>
#include <QVariantMap>
#include <QMutex>
#include "core/SiteTemplateDoc.h"

namespace DeskMate {

// T-950 / B9：迁移逻辑抽成纯函数，可无头单测（不碰用户真实配置）。
// 老 JSON（无 schemaVersion）→ 补版本号，原字段保留；只升不降。
// 返回迁移后的 JSON；kSchemaVersion 当前=4（v1 补版本号 / v2 去白名单限额 / v3 站点键规范化 / v4 站点模板迁入规则文档）。
QJsonObject migrateSettingsJson(const QJsonObject &root);

// T-997 / D-114：站点键规范化纯函数（站点元数据/凭据键/检索 host 共用同一口径）。
// 用户可能填「wiki.example.com」「http://wiki.example.com/」「https://wiki.example.com/path」，
// 统一抽成小写域名（含非默认端口，如 host:8080；不带协议/路径/尾斜杠）。
// 空串/无效返回空串。代码零站点知识（纯 URL 解析，不内置任何站点名）。
QString normalizeWebHost(const QString &raw);

// 设置存储：持久化到用户配置的保存根下 settings.json（D-111，DataPaths 唯一事实源）。
// 持久化范围：位置、皮肤、设置项、引导完成标记、本地埋点。
// 情绪不持久化——每次启动依据任务数据重新判定。
//
// 说明：所有设置项同时以 Q_PROPERTY（供 QML 绑定显示）+ Q_INVOKABLE setter
// （供 QML 调用修改）暴露；setter 内部持久化并发出变更信号，
// 保证设置面板的开关"即点即生效、重启不丢失"。
class SettingsStore : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString skin READ skin NOTIFY settingsChanged)
    Q_PROPERTY(QString petSize READ petSize NOTIFY settingsChanged)
    Q_PROPERTY(bool autoStart READ autoStart NOTIFY settingsChanged)
    Q_PROPERTY(bool taskNotification READ taskNotification NOTIFY settingsChanged)
    Q_PROPERTY(bool onboardingDone READ onboardingDone NOTIFY settingsChanged)
    Q_PROPERTY(QString llmBaseUrl READ llmBaseUrl NOTIFY settingsChanged)
    Q_PROPERTY(QString llmModel READ llmModel NOTIFY settingsChanged)
    // D-103：本地路径（设置页「本地路径」卡片绑定显示）
    Q_PROPERTY(QString saveDir READ saveDir NOTIFY settingsChanged)
    Q_PROPERTY(QString ruleDir READ ruleDir NOTIFY settingsChanged)
    // D-109：全网开关（对话页联网按钮绑定显示，点一下开/关，默认关）
    Q_PROPERTY(bool webOpenNet READ webOpenNet NOTIFY settingsChanged)
    // D-109：搜索服务地址（设置页「搜索服务」卡片绑定显示；Key 只进凭据管理器）
    Q_PROPERTY(QString webSearchEndpoint READ webSearchEndpoint NOTIFY settingsChanged)
    // D-123：设置页左栏组折叠态（组 key 数组）与当前分类（重启保持）
    Q_PROPERTY(QStringList settingsNavCollapsed READ settingsNavCollapsed NOTIFY settingsChanged)
    Q_PROPERTY(QString settingsNavCurrent READ settingsNavCurrent NOTIFY settingsChanged)
public:
    explicit SettingsStore(QObject *parent = nullptr);
    // T-950 / B9：测试注入路径（不传则用 DataPaths::settingsFile()，保存根下）。
    // 单测用临时目录，避免污染用户真实配置。
    explicit SettingsStore(const QString &configPath, QObject *parent = nullptr);

    // 加载/保存
    void load();
    void save();

    // ---- 基础设置项 ----
    // T-279（用户 2026-12-14）：皮肤只剩一种（灰蓝）。
    // 「我根本不需要外观这个功能，我们只支持灰色的就行」——因此 setSkin 保留为
    // 恒等操作（QML 与旧代码仍有调用点），但不再产生任何变化，也不再写盘。
    // 为什么不整条删掉：PetEngine 的 settingsChanged 仍会调它，删掉会牵扯无谓改动；
    // 更实际的原因是 Q4-a 的要求是「不留死配置」——即不再有"可选值"，而不是
    // 把接口名从代码里抹掉（那会让 diff 掩盖真正要做的事）。
    QString skin() const;               // 恒为 "grayblue"
    Q_INVOKABLE void setSkin(const QString &skin);

    QString petSize() const;            // "small" | "medium" | "large"
    Q_INVOKABLE void setPetSize(const QString &size);

    bool autoStart() const;             // 开机自启
    Q_INVOKABLE void setAutoStart(bool on);

    // T-279：全屏隐藏那个设置项已删除。用户要求行为区只保留「开机自启」+「任务完成系统通知」。
    // 整条链路（开关 → 设置项 → PetEngine → 平台层检测器）一并移除，
    // 不留死开关（T-911 教训：写了属性却没人读，开关看着能用实际无效）。
    bool taskNotification() const;      // 任务完成系统通知
    Q_INVOKABLE void setTaskNotification(bool on);

    // ---- 设置页导航状态（D-123 / T-1013）----
    // 折叠态/当前分类是纯 UI 状态，但用户要求重启保持，故落 settings.json
    //（schema v4 内加键，读旧补默认，不升版本不迁移数据）。
    QStringList settingsNavCollapsed() const;
    Q_INVOKABLE void setSettingsNavCollapsed(const QStringList &groups);
    QString settingsNavCurrent() const;
    Q_INVOKABLE void setSettingsNavCurrent(const QString &key);

    // ---- AI 对话配置（T-205）----
    // baseUrl / model 存 state.json（非敏感）；apiKey 只存 Windows 凭据管理器（经 ICredentialStore），
    // 不进入本类。修改后由组合根重新组装 LlmConfig 并注入客户端，立即对下一次请求生效。
    QString llmBaseUrl() const;         // 如 https://ark.cn-beijing.volces.com/api/plan/v3
    Q_INVOKABLE void setLlmBaseUrl(const QString &url);

    QString llmModel() const;           // 如 glm-5.3-flash
    Q_INVOKABLE void setLlmModel(const QString &model);

    // ---- 联网查询（D-101 / T-984；D-109 / T-992 重构）----
    // D-109：用户拍板去掉白名单/每日限额/白名单卡片，**保留全网开关（默认关）**：
    //   开关关→只在配置的地方查（已配令牌站点）；开关开→按路由决策树走全网搜/任意网页。
    // 仅保留 http/https 协议校验 + 私有 IP 拒绝（防 SSRF，见 WebPolicy）。
    // 原 webAllowlist/webDailyLimit/webUsedToday/countWebUse 已移除；webOpenNet 保留。
    bool webOpenNet() const;
    Q_INVOKABLE void setWebOpenNet(bool on);

    // ---- 全网免费搜索服务（D-109 / T-992）----
    // 搜索服务地址（可配，默认百度千帆百度搜索 API）；API Key 只进凭据管理器
    //（键 web.searchKey，经 ICredentialStore，R7/B12 不落明文），这里只存地址元数据。
    // 代码零站点名（B11）：地址做成可配，默认值是唯一内置服务 endpoint。
    QString webSearchEndpoint() const;
    Q_INVOKABLE void setWebSearchEndpoint(const QString &url);

    // ---- 站点访问令牌（D-101 追加：需登录站点配 token 即可读，站点无关）----
    // 令牌**本体只存 Windows 凭据管理器**（经 ICredentialStore，R7 不落明文）；
    // 这里只存"哪个域名配了哪种鉴权方式"的元数据（host → scheme）。
    // scheme 取值：bearer | private-token | basic | cookie | header:<Name>
    Q_INVOKABLE QVariantMap webTokenHosts() const;              // host → scheme（供 QML 列表）
    Q_INVOKABLE void setWebTokenHost(const QString &host, const QString &scheme);
    Q_INVOKABLE void removeWebTokenHost(const QString &host);
    Q_INVOKABLE QString webTokenScheme(const QString &host) const;   // 空=该域未配令牌

    // 令牌用途（D-102）：read=只读（默认，抓取用）/ write=只写（预留，当前抓取只用 read）
    // 同一域名可分别配 read 与 write 两个令牌；抓取只取 read。
    Q_INVOKABLE QString webTokenAccess(const QString &host) const;   // "read"|"write"，默认 read
    Q_INVOKABLE void setWebTokenAccess(const QString &host, const QString &access);

    // 站点访问协议（T-997 / D-114）：用户配令牌/模板时如果填了完整网址，记下它是
    // http 还是 https（host → "http"/"https"）；没填过返回空串（调用方回退 https）。
    // 让「只认明文 http 的内网站点」在默认模板下也能用对协议（不被迫把 http 写死进模板）。
    Q_INVOKABLE QString webSiteScheme(const QString &host) const;
    Q_INVOKABLE void setWebSiteScheme(const QString &host, const QString &scheme);

    // D-115：规则目录里的站点模板规则文档状态（诊断/自测/验证用）。
    // path 空=规则目录里没有该文档；error 非空=文档存在但解析失败；sites=解析出的域名数。
    Q_INVOKABLE QVariantMap siteTemplateDocState();

    // T-997：旧设置里带协议/路径的站点键（原样 → 规范化）迁移备忘；
    // WebReadExtension 启动时据此把旧凭据键 web.token.<原样>.read 搬到规范键后清空。
    QVariantMap webLegacyCredentialHosts() const;
    void clearWebLegacyCredentialHosts();

    // 站点模板（D-115 / T-998）：配置只来自规则目录里的规则文档「站点模板规则.md」
    //（见 core/SiteTemplateDoc.h；启动 initialize 时加载，规则目录/mtime 变化自动重读）。
    // 界面不再提供模板输入；规则目录里没配该域时返回空（只配令牌 = 读不了/搜不了，符合预期）。
    // 读取 API 模板（D-102）：占位符 {scheme}/{host}/{path}/{query}/{seg:N}/{title}/{param:name}；空=按普通网页抓取。
    Q_INVOKABLE QString webApiTemplate(const QString &host) const;
    // 站点检索 URL 模板（D-108 / D-109）：占位符 {scheme}/{host}/{query}（query 自动 URL 编码）；
    // 空=文档未配该域检索模板 → search_site 用内置通用默认模板兜底。
    Q_INVOKABLE QString webSearchTemplate(const QString &host) const;

    // ---- 本地路径（D-103 / T-986）----
    // 保存路径：write_file 相对文件名的落盘根目录。默认 %LOCALAPPDATA%/DeskMate，
    // 可在设置页改；写入时目录不存在自动创建（用户拍板：没有就建、有就直接写）。
    // 规则目录：外部业务规则文件（工时口径等）所在目录，默认 %LOCALAPPDATA%/DeskMateRule，
    // 可在设置页改。match_rule 只按目录列表+文件名匹配，不读内容；
    // 命中后用 read_file 读指定文件解析——业务规则不硬编码在代码里。
    // 空配置一律回落默认值（resetAll 清空后 getter 仍给默认，不会落到空路径）。
    QString saveDir() const;
    Q_INVOKABLE void setSaveDir(const QString &path);   // 空=恢复默认（同步版：测试/命令通道用）
    // D-111：QML 设置页改保存路径走异步版——relocate 迁移在后台线程跑（不卡界面），
    // 完成后回 GUI 应用新根+落设置+发 saveDirChanged（AppCore 据此发迁移成功提示）。
    Q_INVOKABLE void setSaveDirAsync(const QString &path);
    QString ruleDir() const;
    Q_INVOKABLE void setRuleDir(const QString &path);   // 空=恢复默认
    Q_INVOKABLE static QString defaultSaveDir();    // %LOCALAPPDATA%/DeskMate（纯函数供单测/QML占位）
    Q_INVOKABLE static QString defaultRuleDir();    // %LOCALAPPDATA%/DeskMateRule

    // ---- 状态项 ----
    QPointF petPosition() const;        // 宠物窗口位置
    bool hasPetPosition() const;
    Q_INVOKABLE void setPetPosition(const QPointF &pos);

    bool onboardingDone() const;        // 首启引导完成标记
    Q_INVOKABLE void setOnboardingDone(bool done);

    // ---- 扩展启用状态 ----
    bool extensionEnabled(const QString &id, bool defaultVal) const;
    Q_INVOKABLE void setExtensionEnabled(const QString &id, bool enabled);

    // ---- 埋点（仅存本机） ----
    void incrementInteractionCount();
    int interactionCount() const;

    // 重置所有设置
    Q_INVOKABLE void resetAll();

signals:
    void settingsChanged();
    // D-111：后台改路径迁移完成（moved=搬动文件数）。AppCore 订阅发系统通知。
    void saveDirChanged(int moved);

private:
    QString configPath() const;
    void touchAndSave();
    void migrate();   // T-938：前向迁移（读旧写新）

    static constexpr int kSchemaVersion = 4;
    QString m_configPathOverride;   // T-950：测试注入路径（空=用默认）
    QJsonObject m_root;
    bool m_loaded = false;
    // 串行化改路径请求：快速连续切换时按序处理（同时只一个在跑），
    // 防并发 relocate 的 oldRoot 竞态导致内容漏迁。
    QStringList m_pendingSaveDirs;
    bool m_saveDirSwitchBusy = false;
    void startNextSaveDirSwitch();
    // D-110：保护 m_root。工具 worker 线程读配置（webOpenNet/webTokenScheme/模板/路径）
    // 与 GUI 线程写配置（设置页 setter）并发。递归锁：touchAndSave→save 嵌套、
    // getter 内部互调（如 webSearchEndpoint 读 m_root）均安全。
    mutable QMutex m_mutex{QMutex::Recursive};

    // D-115 / T-998：站点模板（读取 API 模板/检索模板/站点协议）只来自规则目录里的
    // 规则文档（「站点模板规则.md」），规则目录变更或文件 mtime 变化时自动重读。
    // 文档在 initialize 时加载一次（启动/登录），之后按 mtime 惰性刷新（worker 线程安全）。
    void loadSiteTemplateDocLocked() const;
    mutable QString m_siteDocPath;
    mutable qint64 m_siteDocMtimeMs = 0;
    mutable qint64 m_siteDocSize = -1;
    mutable bool m_siteDocLoaded = false;
    mutable QMap<QString, SiteTemplateEntry> m_siteDocSites;
    mutable QString m_siteDocError;
};

} // namespace DeskMate

#endif // SETTINGSSTORE_H
