#include "SettingsStore.h"

#include "platform/DataPaths.h"   // D-111：存储根唯一事实源
#include "core/SiteTemplateDoc.h"   // D-115：站点模板规则文档（规则目录）

#include <QMutexLocker>
#include <QtConcurrent/QtConcurrent>

#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonArray>
#include <QSaveFile>
#include <QDateTime>
#include <QUrl>
#include <QSet>
#include <QDebug>

namespace DeskMate {

// T-997 / D-114：站点键规范化（全域共用口径：SettingsStore 站点元数据、
// WebReadExtension 凭据键、检索/API 模板、QML 输入框经 setter 均走这里）。
QString normalizeWebHost(const QString &raw)
{
    QString s = raw.trimmed();
    if (s.isEmpty())
        return QString();
    // 没写协议时按「裸域名/ host:port / host/path」补一个临时协议再解析
    if (!s.contains(QLatin1String("://")))
        s.prepend(QStringLiteral("http://"));
    const QUrl u(s, QUrl::StrictMode);
    if (!u.isValid())
        return QString();
    const QString host = u.host().trimmed().toLower();
    if (host.isEmpty())
        return QString();
    // 非默认端口保留（同机多端口站点视为不同站点）；默认端口归一为不带端口
    const int port = u.port();
    if (port > 0) {
        const bool defaultPort = (u.scheme().toLower() == QLatin1String("http") && port == 80)
            || (u.scheme().toLower() == QLatin1String("https") && port == 443);
        if (!defaultPort)
            return QStringLiteral("%1:%2").arg(host).arg(port);
    }
    return host;
}

namespace {

// 用户输入里显式写的协议（http/https）；没写返回空串。
QString explicitSchemeOf(const QString &raw)
{
    const QString s = raw.trimmed().toLower();
    if (s.startsWith(QLatin1String("http://")))
        return QStringLiteral("http");
    if (s.startsWith(QLatin1String("https://")))
        return QStringLiteral("https");
    return QString();
}

// 规范化一个 host→值 映射的键，并把原始键→规范键记录到 legacy（不同才记）。
QJsonObject normalizeHostMap(const QJsonObject &src, const QString &what,
                             QJsonObject *legacy)
{
    QJsonObject out;
    for (auto it = src.constBegin(); it != src.constEnd(); ++it) {
        const QString rawKey = it.key();
        const QString norm = normalizeWebHost(rawKey);
        if (norm.isEmpty())
            continue;
        if (norm != rawKey && legacy)
            (*legacy)[what + QLatin1Char('\n') + rawKey] = norm;
        if (!out.contains(norm) || norm == rawKey)
            out[norm] = it.value();
    }
    return out;
}

} // namespace

SettingsStore::SettingsStore(QObject *parent)
    : QObject(parent)
{
    load();
}

// T-950 / B9：测试注入路径构造（单测用临时目录，不碰用户真实配置）。
SettingsStore::SettingsStore(const QString &configPath, QObject *parent)
    : QObject(parent)
    , m_configPathOverride(configPath)
{
    load();
}

// T-950 / B9：迁移纯函数（可无头单测）。老文件无 schemaVersion 视为 v0，
// 迁移只升不降、原字段保留。将来字段增删在此按版本分支。
QJsonObject migrateSettingsJson(const QJsonObject &root)
{
    QJsonObject out = root;
    const int ver = out.value(QStringLiteral("schemaVersion")).toInt(0);
    if (ver < 1) {
        // v0 → v1：无字段破坏，仅登记版本号。
        out[QStringLiteral("schemaVersion")] = 1;
    }
    if (ver < 2) {
        // v1 → v2（D-109 / T-992）：去白名单/每日限额/用量计数（保留全网开关 webOpenNet）。
        // 这些键不再被任何代码读取，留着只会误导（用户以为还有白名单/限制）。读旧写新时清掉。
        out.remove(QStringLiteral("webAllowlist"));
        out.remove(QStringLiteral("webDailyLimit"));
        out.remove(QStringLiteral("webUsage"));
        out[QStringLiteral("schemaVersion")] = 2;
    }
    if (ver < 3) {
        // v2 → v3（D-114 / T-997）：站点键规范化——旧配置里用户可能把站点填成
        // 「http://host/」「https://host/path」等完整网址，而读写侧一律按 host 精确查找，
        // 导致「配了令牌却报没配」。迁移把 webTokenHosts / webTokenAccess /
        // webApiTemplates / webSearchTemplates / webSiteSchemes 的键统一成 normalizeWebHost 口径；
        // 用户显式写的 http/https 记进 webSiteSchemes（内网 http 站默认模板也用对协议）。
        // 原样键 → 规范键 记进 webLegacyCredentialHosts（凭据键迁移备忘，完成即清），
        // 元数据键清掉不残留（凭据本体只进凭据管理器，不落设置）。
        QJsonObject legacy = out.value(QStringLiteral("webLegacyCredentialHosts")).toObject();
        const QStringList maps = {
            QStringLiteral("webTokenHosts"), QStringLiteral("webTokenAccess"),
            QStringLiteral("webApiTemplates"), QStringLiteral("webSearchTemplates"),
        };
        for (const QString &k : maps) {
            if (!out.value(k).isObject())
                continue;
            out[k] = normalizeHostMap(out.value(k).toObject(), k, &legacy);
        }
        // 显式协议：从原样的 host 键（令牌/模板/协议记录）里提取 http/https
        QJsonObject schemes = out.value(QStringLiteral("webSiteSchemes")).toObject();
        const QStringList srcKeys = {
            QStringLiteral("webTokenHosts"), QStringLiteral("webTokenAccess"),
            QStringLiteral("webApiTemplates"), QStringLiteral("webSearchTemplates"),
            QStringLiteral("webSiteSchemes"),
        };
        for (const QString &k : srcKeys) {
            const QJsonObject src = root.value(k).toObject();
            for (auto it = src.constBegin(); it != src.constEnd(); ++it) {
                const QString sch = explicitSchemeOf(it.key());
                const QString norm = normalizeWebHost(it.key());
                if (sch.isEmpty() || norm.isEmpty())
                    continue;
                if (!schemes.contains(norm) || normalizeWebHost(it.key()) == it.key())
                    schemes[norm] = sch;
            }
        }
        // 已有 webSiteSchemes 的键也规范化
        QJsonObject normSchemes;
        for (auto it = schemes.constBegin(); it != schemes.constEnd(); ++it) {
            const QString norm = normalizeWebHost(it.key());
            if (!norm.isEmpty())
                normSchemes[norm] = it.value();
        }
        if (!normSchemes.isEmpty())
            out[QStringLiteral("webSiteSchemes")] = normSchemes;
        if (!legacy.isEmpty())
            out[QStringLiteral("webLegacyCredentialHosts")] = legacy;
        out[QStringLiteral("schemaVersion")] = 3;
    }
    if (ver < 4) {
        // v3 → v4（D-115 / T-998）：站点模板改由规则目录规则文档配置（界面不再有高级选项）。
        // 设置里的旧模板键不再被任何代码读取，迁移时清掉避免留下死配置（只配令牌即可用的
        // 站点请在规则目录的「站点模板规则.md」里配置模板）。
        out.remove(QStringLiteral("webApiTemplates"));
        out.remove(QStringLiteral("webSearchTemplates"));
        // 协议元数据保留（webSiteSchemes：配令牌时填的完整网址协议仍用于默认模板/API 回退）；
        // 规则文档里的 scheme 优先于它（webSiteScheme 先读元数据再回退规则文档）。
        out[QStringLiteral("schemaVersion")] = 4;
    }
    return out;
}

QString SettingsStore::configPath() const
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    // T-950：测试注入路径优先（单测用临时目录，不碰用户真实配置）。
    if (!m_configPathOverride.isEmpty())
        return m_configPathOverride;
    // D-111：设置文件落在用户配置的保存根下（DataPaths 唯一事实源），
    // 不再写 ~/.workbuddy/pet3d-state.json（撞 WorkBuddy 目录+宠物旧名）。
    return DataPaths::settingsFile();
}

void SettingsStore::load()
{
    // D-111：启动迁移若在后台跑，先等它完成再读设置（通常亚毫秒；
    // 仅首次迁移大文件时短暂等待，避免读到搬一半的数据）。不嵌套 m_mutex。
    DataPaths::waitMigration();
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    const QString path = configPath();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        m_root = QJsonObject();
        m_loaded = true;
        return;
    }
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        // 配置损坏时从空配置启动，不阻塞使用（对应需求单 14 章 #13 精神）
        m_root = QJsonObject();
    } else {
        m_root = doc.object();
    }
    migrate();
    m_loaded = true;
}

// T-938（架构 P1-7）：持久化格式版本号 + 前向迁移。
// 老文件无 schemaVersion 视为 v0；迁移只升不降，读旧写新。
// 当前 v1 与 v0 字段兼容（无破坏性变更），迁移仅补版本号；
// 将来字段增删在此按版本分支处理，并补「旧格式文件能被正确读取」断言。
void SettingsStore::migrate()
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    m_root = migrateSettingsJson(m_root);
}

void SettingsStore::save()
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    const QString path = configPath();
    QDir().mkpath(QFileInfo(path).absolutePath());

    // 原子写：先写临时文件再替换，避免半截 JSON
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        // 磁盘写满/无权限时静默失败（需求单 14 章 #13）
        return;
    }
    m_root[QStringLiteral("schemaVersion")] = kSchemaVersion;
    file.write(QJsonDocument(m_root).toJson(QJsonDocument::Indented));
    file.commit();
}

void SettingsStore::touchAndSave()
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    m_root["updatedAt"] = QDateTime::currentDateTime().toString(Qt::ISODate);
    save();
    emit settingsChanged();
}

// ---- 基础设置项（均带默认值，对应需求单第 9 章默认列） ----

// T-279（用户 2026-12-14）：皮肤只剩灰蓝一种，因此没有"当前值"这回事了。
// 注意这里**不读 m_root**：老用户的 pet3d-state.json 里可能还留着
// "skin":"orange"/"pink"，如果照读就会把已删掉的皮肤名当成有效值传下去，
// 而素材已删除 → 界面直接空白。恒返回 grayblue 是唯一安全的选择。
QString SettingsStore::skin() const
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    return QStringLiteral("grayblue");
}

void SettingsStore::setSkin(const QString &skin)
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    // 恒等操作，不写盘。保留方法只为不改动调用方（PetEngine::settingsChanged）。
    // 同时负责清理老配置里的遗留键——把"没有皮肤可选"这件事落到磁盘上，
    // 否则下次读盘的人仍会以为存在可选值。
    Q_UNUSED(skin);
    if (m_root.contains(QStringLiteral("skin"))) {
        m_root.remove(QStringLiteral("skin"));
        touchAndSave();
    }
}

QString SettingsStore::petSize() const
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    return m_root.value("petSize").toString("medium");
}

void SettingsStore::setPetSize(const QString &size)
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    if (m_root.value("petSize").toString("medium") == size)
        return;
    m_root["petSize"] = size;
    touchAndSave();
}

bool SettingsStore::autoStart() const
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    return m_root.value("autoStart").toBool(false);
}

void SettingsStore::setAutoStart(bool on)
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    if (m_root.value("autoStart").toBool(false) == on)
        return;
    m_root["autoStart"] = on;
    touchAndSave();
}

bool SettingsStore::taskNotification() const
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    return m_root.value("taskNotification").toBool(false);
}

void SettingsStore::setTaskNotification(bool on)
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    if (m_root.value("taskNotification").toBool(false) == on)
        return;
    m_root["taskNotification"] = on;
    touchAndSave();
}

// ---- 设置页导航状态（D-123 / T-1013）----

QStringList SettingsStore::settingsNavCollapsed() const
{
    QMutexLocker lk(&m_mutex);
    QStringList out;
    const QJsonArray arr = m_root.value("settingsNavCollapsed").toArray();
    for (const QJsonValue &v : arr)
        if (v.isString()) out << v.toString();
    return out;
}

void SettingsStore::setSettingsNavCollapsed(const QStringList &groups)
{
    QMutexLocker lk(&m_mutex);
    if (settingsNavCollapsed() == groups)
        return;
    QJsonArray arr;
    for (const QString &g : groups)
        arr.append(g);
    m_root["settingsNavCollapsed"] = arr;
    touchAndSave();
}

QString SettingsStore::settingsNavCurrent() const
{
    QMutexLocker lk(&m_mutex);
    return m_root.value("settingsNavCurrent").toString(QStringLiteral("general"));
}

void SettingsStore::setSettingsNavCurrent(const QString &key)
{
    QMutexLocker lk(&m_mutex);
    if (m_root.value("settingsNavCurrent").toString(QStringLiteral("general")) == key)
        return;
    m_root["settingsNavCurrent"] = key;
    touchAndSave();
}

// ---- AI 对话配置（T-205）----

QString SettingsStore::llmBaseUrl() const
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    return m_root.value("llmBaseUrl").toString();
}

void SettingsStore::setLlmBaseUrl(const QString &url)
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    const QString trimmed = url.trimmed();
    if (m_root.value("llmBaseUrl").toString() == trimmed)
        return;
    m_root["llmBaseUrl"] = trimmed;
    touchAndSave();
}

QString SettingsStore::llmModel() const
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    return m_root.value("llmModel").toString();
}

void SettingsStore::setLlmModel(const QString &model)
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    const QString trimmed = model.trimmed();
    if (m_root.value("llmModel").toString() == trimmed)
        return;
    m_root["llmModel"] = trimmed;
    touchAndSave();
}

// ---- 联网查询（D-101 / T-984；D-109 / T-992 重构）----
// D-109：用户拍板去掉白名单/每日限额/白名单卡片，保留全网开关（默认关）。
// 原 webAllowlist/webDailyLimit/webUsedToday/countWebUse 已移除；
// 旧 state.json 里残留的这些键随迁移清掉（migrateSettingsJson v2）。

bool SettingsStore::webOpenNet() const
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    return m_root.value("webOpenNet").toBool(false);   // 全网默认关
}

void SettingsStore::setWebOpenNet(bool on)
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    if (m_root.value("webOpenNet").toBool(false) == on)
        return;
    m_root["webOpenNet"] = on;
    touchAndSave();
}

// ---- 全网免费搜索服务（D-109 / T-992）----
// 搜索服务地址可配，默认百度千帆百度搜索 API（每月 1500 次免费）。
// API Key 只进凭据管理器（键 web.searchKey），这里只存地址元数据。
// 默认 endpoint 是唯一内置服务地址；B11 禁词表不含搜索引擎名，但为通用性仍做成可配。

QString SettingsStore::webSearchEndpoint() const
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    const QString u = m_root.value("webSearchEndpoint").toString().trimmed();
    return u.isEmpty()
        ? QStringLiteral("https://qianfan.baidubce.com/v2/ai_search/web_search")
        : u;
}

void SettingsStore::setWebSearchEndpoint(const QString &url)
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    const QString u = url.trimmed();
    // 空=恢复默认（与 saveDir/ruleDir 同口径，不落空路径）
    const QString cur = m_root.value("webSearchEndpoint").toString();
    if (u.isEmpty()) {
        if (!m_root.contains("webSearchEndpoint"))
            return;
        m_root.remove("webSearchEndpoint");
    } else {
        if (cur == u)
            return;
        m_root["webSearchEndpoint"] = u;
    }
    touchAndSave();
}

// ---- 站点访问令牌元数据（D-101）----
// 只存 host→scheme；令牌本体在凭据管理器（键 web.token.<host>），R7 不落明文。

QVariantMap SettingsStore::webTokenHosts() const
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    QVariantMap out;
    const QJsonObject o = m_root.value("webTokenHosts").toObject();
    for (auto it = o.constBegin(); it != o.constEnd(); ++it)
        out.insert(it.key(), it.value().toString());
    return out;
}

QString SettingsStore::webTokenScheme(const QString &host) const
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    const QString h = normalizeWebHost(host);
    if (h.isEmpty())
        return QString();
    const QJsonObject o = m_root.value("webTokenHosts").toObject();
    return o.value(h).toString();
}

void SettingsStore::setWebTokenHost(const QString &host, const QString &scheme)
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    const QString h = normalizeWebHost(host);
    const QString sc = scheme.trimmed().toLower();
    if (h.isEmpty() || sc.isEmpty())
        return;
    const QString explicitSch = explicitSchemeOf(host);
    QJsonObject schemes = m_root.value("webSiteSchemes").toObject();
    bool touched = false;
    if (!explicitSch.isEmpty() && schemes.value(h).toString() != explicitSch) {
        schemes[h] = explicitSch;
        m_root["webSiteSchemes"] = schemes;
        touched = true;
    }
    QJsonObject o = m_root.value("webTokenHosts").toObject();
    if (o.value(h).toString() != sc) {
        o[h] = sc;
        m_root["webTokenHosts"] = o;
        touched = true;
    }
    if (touched)
        touchAndSave();
}

void SettingsStore::removeWebTokenHost(const QString &host)
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    const QString h = normalizeWebHost(host);
    if (h.isEmpty())
        return;
    QJsonObject o = m_root.value("webTokenHosts").toObject();
    if (!o.contains(h))
        return;
    o.remove(h);
    m_root["webTokenHosts"] = o;
    // 令牌没了，同键的用途/协议元数据一并清掉，不留死配置
    QJsonObject acc = m_root.value("webTokenAccess").toObject();
    if (acc.contains(h)) {
        acc.remove(h);
        m_root["webTokenAccess"] = acc;
    }
    QJsonObject schemes = m_root.value("webSiteSchemes").toObject();
    if (schemes.contains(h)) {
        schemes.remove(h);
        m_root["webSiteSchemes"] = schemes;
    }
    touchAndSave();
}

QString SettingsStore::webTokenAccess(const QString &host) const
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    const QString h = normalizeWebHost(host);
    if (h.isEmpty())
        return QStringLiteral("read");
    const QJsonObject o = m_root.value("webTokenAccess").toObject();
    const QString a = o.value(h).toString();
    return a.isEmpty() ? QStringLiteral("read") : a;
}

void SettingsStore::setWebTokenAccess(const QString &host, const QString &access)
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    const QString h = normalizeWebHost(host);
    const QString a = (access.trimmed().toLower() == QLatin1String("write"))
                          ? QStringLiteral("write") : QStringLiteral("read");
    if (h.isEmpty())
        return;
    QJsonObject o = m_root.value("webTokenAccess").toObject();
    if (o.value(h).toString() == a)
        return;
    o[h] = a;
    m_root["webTokenAccess"] = o;
    touchAndSave();
}

QString SettingsStore::webSiteScheme(const QString &host) const
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    const QString h = normalizeWebHost(host);
    if (h.isEmpty())
        return QString();
    const QJsonObject o = m_root.value("webSiteSchemes").toObject();
    const QString fromSettings = o.value(h).toString();
    if (!fromSettings.isEmpty())
        return fromSettings;
    // D-115：令牌元数据没记协议时，回落到规则目录规则文档里该域的 scheme（http|https）。
    loadSiteTemplateDocLocked();
    const auto it = m_siteDocSites.constFind(h);
    return it == m_siteDocSites.constEnd() ? QString() : it->scheme;
}

void SettingsStore::setWebSiteScheme(const QString &host, const QString &scheme)
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    const QString h = normalizeWebHost(host);
    const QString sc = scheme.trimmed().toLower();
    if (h.isEmpty())
        return;
    QJsonObject o = m_root.value("webSiteSchemes").toObject();
    if (sc != QLatin1String("http") && sc != QLatin1String("https")) {
        if (!o.contains(h))
            return;
        o.remove(h);
    } else {
        if (o.value(h).toString() == sc)
            return;
        o[h] = sc;
    }
    m_root["webSiteSchemes"] = o;
    touchAndSave();
}

QVariantMap SettingsStore::webLegacyCredentialHosts() const
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    QVariantMap out;
    const QJsonObject o = m_root.value("webLegacyCredentialHosts").toObject();
    for (auto it = o.constBegin(); it != o.constEnd(); ++it)
        out.insert(it.key(), it.value().toString());
    return out;
}

void SettingsStore::clearWebLegacyCredentialHosts()
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    if (!m_root.contains(QStringLiteral("webLegacyCredentialHosts")))
        return;
    m_root.remove(QStringLiteral("webLegacyCredentialHosts"));
    touchAndSave();
}

// ---- 站点模板（D-115 / T-998）：只来自规则目录里的规则文档 ----
// 文件约定名「站点模板规则.md」；启动 initialize 时加载一次，之后每次查询按
// 规则目录/mtime 惰性重读（规则目录改了或文档改了自动生效）。worker 线程安全。
void SettingsStore::loadSiteTemplateDocLocked() const
{
    const QString dirPath = ruleDir();
    const QString path = findSiteTemplateDocPath(dirPath);
    qint64 mtimeMs = 0;
    qint64 size = -1;
    if (!path.isEmpty()) {
        const QFileInfo fi(path);
        mtimeMs = fi.exists() ? fi.lastModified().toMSecsSinceEpoch() : 0;
        size = fi.exists() ? fi.size() : -1;
    }
    if (m_siteDocLoaded && path == m_siteDocPath && mtimeMs == m_siteDocMtimeMs
        && size == m_siteDocSize)
        return;
    m_siteDocPath = path;
    m_siteDocMtimeMs = mtimeMs;
    m_siteDocSize = size;
    m_siteDocLoaded = true;
    if (path.isEmpty()) {
        m_siteDocSites.clear();
        m_siteDocError.clear();
        return;
    }
    const SiteTemplateDocResult r = loadSiteTemplateDoc(dirPath);
    m_siteDocSites = r.sites;
    m_siteDocError = r.error;
    if (!r.error.isEmpty())
        qWarning().noquote() << QStringLiteral("[settings] ") << r.error;
}

QString SettingsStore::webApiTemplate(const QString &host) const
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    const QString h = normalizeWebHost(host);
    if (h.isEmpty())
        return QString();
    loadSiteTemplateDocLocked();
    const auto it = m_siteDocSites.constFind(h);
    return it == m_siteDocSites.constEnd() ? QString() : it->apiTemplate;
}

// ---- 站点检索模板（D-108 / D-115）：同结构，来自规则文档；空=用内置默认模板 ----
QString SettingsStore::webSearchTemplate(const QString &host) const
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    const QString h = normalizeWebHost(host);
    if (h.isEmpty())
        return QString();
    loadSiteTemplateDocLocked();
    const auto it = m_siteDocSites.constFind(h);
    return it == m_siteDocSites.constEnd() ? QString() : it->searchTemplate;
}

QVariantMap SettingsStore::siteTemplateDocState()
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    loadSiteTemplateDocLocked();
    QVariantMap m;
    m.insert(QStringLiteral("path"), m_siteDocPath);
    m.insert(QStringLiteral("error"), m_siteDocError);
    m.insert(QStringLiteral("sites"), m_siteDocSites.size());
    return m;
}

// ---- 本地路径（D-103 / T-986；D-111 / T-994 收口到保存根）----
// D-111：保存根唯一事实源是 DataPaths（引导文件 data-root.json）。
// saveDir() 即保存根——所有运行时文件（设置/对话/待办/学习表/连接状态/日志）都落它下面。
// 设置页「保存路径」改的就是它；改时先写引导文件再写设置（chicken-egg 顺序）。
QString SettingsStore::defaultSaveDir()
{
    // 静态方法：默认锚点 %LOCALAPPDATA%/DeskMate（DataPaths 口径）。
    return DataPaths::bootstrapDir();
}

QString SettingsStore::defaultRuleDir()
{
    // 静态方法：保存根同级 DeskMateRule（DataPaths 口径）。
    return DataPaths::defaultRuleDir();
}

QString SettingsStore::saveDir() const
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    // D-111：保存根以 DataPaths（引导文件）为权威，不再读 m_root["saveDir"]。
    return DataPaths::saveRoot();
}

void SettingsStore::setSaveDir(const QString &path)
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    const QString v = path.trimmed();
    // D-111（用户确认）：改保存路径要把旧根内容迁到新根，新增内容也落新根。
    // 先 relocate（此时 saveRoot() 仍指旧根），再写引导文件，最后 touchAndSave
    // 把设置文件落到新根。空=恢复默认锚点（同样触发迁移回默认）。
    DataPaths::relocate(v.isEmpty() ? DataPaths::bootstrapDir() : v);
    DataPaths::setSaveRoot(v);
    m_root.remove("saveDir");   // 旧键不再使用（权威在引导文件），清掉避免误导
    touchAndSave();
}

void SettingsStore::setSaveDirAsync(const QString &path)
{
    // D-111：QML 设置页改保存路径——relocate 在后台线程跑（不卡界面），
    // 完成后回 GUI 应用新根+落设置+发 saveDirChanged（AppCore 发迁移成功提示）。
    // 空串=误触（失焦/清空），不迁移——恢复默认走 setSaveDir("") 专用入口。
    QString target = QDir::fromNativeSeparators(path.trimmed());
    while (target.endsWith(QLatin1Char('/')))
        target.chop(1);   // 去尾斜杠，防「F:/x/」与「F:/x」被当两个目录
    if (target.isEmpty())
        return;
    // 串行化：同时只一个迁移在跑，其余排队按序处理。防快速连续切换时
    // 两个 relocate 并发读 oldRoot 竞态→内容漏迁（用户实测「切换后内容没迁」）。
    {
        QMutexLocker lk(&m_mutex);
        if (!m_pendingSaveDirs.isEmpty() && m_pendingSaveDirs.last() == target)
            return;   // 已在队尾，去重
        m_pendingSaveDirs.append(target);
    }
    startNextSaveDirSwitch();
}

void SettingsStore::startNextSaveDirSwitch()
{
    QString target;
    {
        QMutexLocker lk(&m_mutex);
        if (m_saveDirSwitchBusy || m_pendingSaveDirs.isEmpty())
            return;
        target = m_pendingSaveDirs.takeFirst();
        m_saveDirSwitchBusy = true;
    }
    QtConcurrent::run([this, target]() {
        // relocate 内部读旧根→复制→删旧，全程 g_mutex 保护。
        const int moved = DataPaths::relocate(target);
        QMetaObject::invokeMethod(this, [this, target, moved]() {
            DataPaths::setSaveRoot(target);
            {
                QMutexLocker lk(&m_mutex);
                m_root.remove("saveDir");
                m_saveDirSwitchBusy = false;
            }
            touchAndSave();
            emit saveDirChanged(moved);
            startNextSaveDirSwitch();   // 处理排队中的下一次切换
        }, Qt::QueuedConnection);
    });
}

QString SettingsStore::ruleDir() const
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    const QString v = m_root.value("ruleDir").toString().trimmed();
    return v.isEmpty() ? defaultRuleDir() : QDir::fromNativeSeparators(v);
}

void SettingsStore::setRuleDir(const QString &path)
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    const QString v = path.trimmed();
    if (m_root.value("ruleDir").toString() == v)
        return;
    if (v.isEmpty())
        m_root.remove("ruleDir");
    else
        m_root["ruleDir"] = v;
    touchAndSave();
}

// ---- 状态项 ----

QPointF SettingsStore::petPosition() const
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    const QJsonObject pos = m_root.value("petPosition").toObject();
    return QPointF(pos.value("x").toDouble(), pos.value("y").toDouble());
}

bool SettingsStore::hasPetPosition() const
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    return m_root.contains("petPosition");
}

void SettingsStore::setPetPosition(const QPointF &pos)
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    QJsonObject posObj;
    posObj["x"] = pos.x();
    posObj["y"] = pos.y();
    m_root["petPosition"] = posObj;
    touchAndSave();
}

bool SettingsStore::onboardingDone() const
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    return m_root.value("onboardingDone").toBool(false);
}

void SettingsStore::setOnboardingDone(bool done)
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    if (m_root.value("onboardingDone").toBool(false) == done)
        return;
    m_root["onboardingDone"] = done;
    touchAndSave();
}

// ---- 扩展启用状态 ----

bool SettingsStore::extensionEnabled(const QString &id, bool defaultVal) const
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    const QJsonObject ext = m_root.value("extensions").toObject();
    if (!ext.contains(id))
        return defaultVal;
    return ext.value(id).toBool(defaultVal);
}

void SettingsStore::setExtensionEnabled(const QString &id, bool enabled)
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    QJsonObject ext = m_root.value("extensions").toObject();
    ext[id] = enabled;
    m_root["extensions"] = ext;
    touchAndSave();
}

// ---- 埋点 ----

void SettingsStore::incrementInteractionCount()
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    const int n = m_root.value("interactionCount").toInt();
    m_root["interactionCount"] = n + 1;
    save();   // 埋点写入不触发 settingsChanged，避免 UI 无谓刷新
}

int SettingsStore::interactionCount() const
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    return m_root.value("interactionCount").toInt();
}

void SettingsStore::resetAll()
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    m_root = QJsonObject();
    touchAndSave();
}

} // namespace DeskMate
