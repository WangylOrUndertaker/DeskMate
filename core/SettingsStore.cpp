#include "SettingsStore.h"

#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonArray>
#include <QSaveFile>
#include <QDateTime>

namespace DeskMate {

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
    // 未来：if (ver < 2) { ...v1→v2 字段迁移... }
    return out;
}

QString SettingsStore::configPath() const
{
    // T-950：测试注入路径优先（单测用临时目录，不碰用户真实配置）。
    if (!m_configPathOverride.isEmpty())
        return m_configPathOverride;
    // 需求单 7.2：~/.workbuddy/pet3d-state.json
    return QDir::homePath() + "/.workbuddy/pet3d-state.json";
}

void SettingsStore::load()
{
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
    m_root = migrateSettingsJson(m_root);
}

void SettingsStore::save()
{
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
    return QStringLiteral("grayblue");
}

void SettingsStore::setSkin(const QString &skin)
{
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
    return m_root.value("petSize").toString("medium");
}

void SettingsStore::setPetSize(const QString &size)
{
    if (m_root.value("petSize").toString("medium") == size)
        return;
    m_root["petSize"] = size;
    touchAndSave();
}

bool SettingsStore::autoStart() const
{
    return m_root.value("autoStart").toBool(false);
}

void SettingsStore::setAutoStart(bool on)
{
    if (m_root.value("autoStart").toBool(false) == on)
        return;
    m_root["autoStart"] = on;
    touchAndSave();
}

bool SettingsStore::taskNotification() const
{
    return m_root.value("taskNotification").toBool(false);
}

void SettingsStore::setTaskNotification(bool on)
{
    if (m_root.value("taskNotification").toBool(false) == on)
        return;
    m_root["taskNotification"] = on;
    touchAndSave();
}

// ---- AI 对话配置（T-205）----

QString SettingsStore::llmBaseUrl() const
{
    return m_root.value("llmBaseUrl").toString();
}

void SettingsStore::setLlmBaseUrl(const QString &url)
{
    const QString trimmed = url.trimmed();
    if (m_root.value("llmBaseUrl").toString() == trimmed)
        return;
    m_root["llmBaseUrl"] = trimmed;
    touchAndSave();
}

QString SettingsStore::llmModel() const
{
    return m_root.value("llmModel").toString();
}

void SettingsStore::setLlmModel(const QString &model)
{
    const QString trimmed = model.trimmed();
    if (m_root.value("llmModel").toString() == trimmed)
        return;
    m_root["llmModel"] = trimmed;
    touchAndSave();
}

// ---- 联网查询（D-101 / T-984，D-104 去掉总开关：白名单恒可访问）----

QStringList SettingsStore::webAllowlist() const
{
    QStringList out;
    const QJsonArray arr = m_root.value("webAllowlist").toArray();
    for (const QJsonValue &v : arr) {
        const QString e = v.toString().trimmed();
        if (!e.isEmpty())
            out << e;
    }
    return out;
}

void SettingsStore::setWebAllowlist(const QStringList &entries)
{
    QJsonArray arr;
    QStringList seen;
    for (const QString &raw : entries) {
        const QString e = raw.trimmed();
        if (e.isEmpty() || seen.contains(e.toLower()))
            continue;   // 去空去重（大小写不敏感）
        seen << e.toLower();
        arr.append(e);
    }
    if (m_root.value("webAllowlist").toArray() == arr)
        return;
    m_root["webAllowlist"] = arr;
    touchAndSave();
}

bool SettingsStore::webOpenNet() const
{
    return m_root.value("webOpenNet").toBool(false);   // 全网默认关
}

void SettingsStore::setWebOpenNet(bool on)
{
    if (m_root.value("webOpenNet").toBool(false) == on)
        return;
    m_root["webOpenNet"] = on;
    touchAndSave();
}

int SettingsStore::webDailyLimit() const
{
    const int n = m_root.value("webDailyLimit").toInt(20);
    return n > 0 ? n : 20;
}

void SettingsStore::setWebDailyLimit(int n)
{
    const int v = qBound(1, n, 500);
    if (m_root.value("webDailyLimit").toInt(20) == v)
        return;
    m_root["webDailyLimit"] = v;
    touchAndSave();
}

int SettingsStore::webUsedToday() const
{
    const QJsonObject u = m_root.value("webUsage").toObject();
    const QString today = QDate::currentDate().toString(Qt::ISODate);
    if (u.value("date").toString() != today)
        return 0;   // 跨天归零（读时判定，不写盘）
    return u.value("count").toInt(0);
}

void SettingsStore::countWebUse()
{
    const QString today = QDate::currentDate().toString(Qt::ISODate);
    QJsonObject u;
    u["date"] = today;
    u["count"] = webUsedToday() + 1;
    m_root["webUsage"] = u;
    save();   // 计数不触发 settingsChanged（与埋点同口径，避免 UI 无谓刷新）
}

// ---- 站点访问令牌元数据（D-101）----
// 只存 host→scheme；令牌本体在凭据管理器（键 web.token.<host>），R7 不落明文。

QVariantMap SettingsStore::webTokenHosts() const
{
    QVariantMap out;
    const QJsonObject o = m_root.value("webTokenHosts").toObject();
    for (auto it = o.constBegin(); it != o.constEnd(); ++it)
        out.insert(it.key(), it.value().toString());
    return out;
}

QString SettingsStore::webTokenScheme(const QString &host) const
{
    const QJsonObject o = m_root.value("webTokenHosts").toObject();
    return o.value(host.trimmed().toLower()).toString();
}

void SettingsStore::setWebTokenHost(const QString &host, const QString &scheme)
{
    const QString h = host.trimmed().toLower();
    const QString sc = scheme.trimmed().toLower();
    if (h.isEmpty() || sc.isEmpty())
        return;
    QJsonObject o = m_root.value("webTokenHosts").toObject();
    if (o.value(h).toString() == sc)
        return;
    o[h] = sc;
    m_root["webTokenHosts"] = o;
    touchAndSave();
}

void SettingsStore::removeWebTokenHost(const QString &host)
{
    const QString h = host.trimmed().toLower();
    QJsonObject o = m_root.value("webTokenHosts").toObject();
    if (!o.contains(h))
        return;
    o.remove(h);
    m_root["webTokenHosts"] = o;
    touchAndSave();
}

QString SettingsStore::webTokenAccess(const QString &host) const
{
    const QJsonObject o = m_root.value("webTokenAccess").toObject();
    const QString a = o.value(host.trimmed().toLower()).toString();
    return a.isEmpty() ? QStringLiteral("read") : a;
}

void SettingsStore::setWebTokenAccess(const QString &host, const QString &access)
{
    const QString h = host.trimmed().toLower();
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

QString SettingsStore::webApiTemplate(const QString &host) const
{
    const QJsonObject o = m_root.value("webApiTemplates").toObject();
    return o.value(host.trimmed().toLower()).toString();
}

void SettingsStore::setWebApiTemplate(const QString &host, const QString &tpl)
{
    const QString h = host.trimmed().toLower();
    if (h.isEmpty())
        return;
    QJsonObject o = m_root.value("webApiTemplates").toObject();
    const QString t = tpl.trimmed();
    if (t.isEmpty())
        o.remove(h);
    else
        o[h] = t;
    m_root["webApiTemplates"] = o;
    touchAndSave();
}

// ---- 站点检索模板（D-108 / T-991）----
// 与 webApiTemplate 同结构：host→模板字符串，空模板=清除。代码零站点知识。
QString SettingsStore::webSearchTemplate(const QString &host) const
{
    const QJsonObject o = m_root.value("webSearchTemplates").toObject();
    return o.value(host.trimmed().toLower()).toString();
}

void SettingsStore::setWebSearchTemplate(const QString &host, const QString &tpl)
{
    const QString h = host.trimmed().toLower();
    if (h.isEmpty())
        return;
    QJsonObject o = m_root.value("webSearchTemplates").toObject();
    const QString t = tpl.trimmed();
    if (t.isEmpty())
        o.remove(h);
    else
        o[h] = t;
    m_root["webSearchTemplates"] = o;
    touchAndSave();
}

// ---- 本地路径（D-103 / T-986）----
// 默认根：%LOCALAPPDATA%（用户拍板 C:\Users\<user>\AppData\Local）。
// 环境变量缺失时回落 home/AppData/Local，绝不返回空串——空根会让
// write_file 把相对路径解析到进程工作目录（不可预期的落盘位置）。
static QString localAppDataRoot()
{
    const QString env = qEnvironmentVariable("LOCALAPPDATA");
    if (!env.isEmpty())
        return QDir::fromNativeSeparators(env);
    return QDir::homePath() + QStringLiteral("/AppData/Local");
}

QString SettingsStore::defaultSaveDir()
{
    return localAppDataRoot() + QStringLiteral("/DeskMate");
}

QString SettingsStore::defaultRuleDir()
{
    return localAppDataRoot() + QStringLiteral("/DeskMateRule");
}

QString SettingsStore::saveDir() const
{
    const QString v = m_root.value("saveDir").toString().trimmed();
    return v.isEmpty() ? defaultSaveDir() : QDir::fromNativeSeparators(v);
}

void SettingsStore::setSaveDir(const QString &path)
{
    const QString v = path.trimmed();
    // 空=恢复默认（存空串，getter 回落默认；与 resetAll 同口径）
    if (m_root.value("saveDir").toString() == v)
        return;
    if (v.isEmpty())
        m_root.remove("saveDir");
    else
        m_root["saveDir"] = v;
    touchAndSave();
}

QString SettingsStore::ruleDir() const
{
    const QString v = m_root.value("ruleDir").toString().trimmed();
    return v.isEmpty() ? defaultRuleDir() : QDir::fromNativeSeparators(v);
}

void SettingsStore::setRuleDir(const QString &path)
{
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
    const QJsonObject pos = m_root.value("petPosition").toObject();
    return QPointF(pos.value("x").toDouble(), pos.value("y").toDouble());
}

bool SettingsStore::hasPetPosition() const
{
    return m_root.contains("petPosition");
}

void SettingsStore::setPetPosition(const QPointF &pos)
{
    QJsonObject posObj;
    posObj["x"] = pos.x();
    posObj["y"] = pos.y();
    m_root["petPosition"] = posObj;
    touchAndSave();
}

bool SettingsStore::onboardingDone() const
{
    return m_root.value("onboardingDone").toBool(false);
}

void SettingsStore::setOnboardingDone(bool done)
{
    if (m_root.value("onboardingDone").toBool(false) == done)
        return;
    m_root["onboardingDone"] = done;
    touchAndSave();
}

// ---- 扩展启用状态 ----

bool SettingsStore::extensionEnabled(const QString &id, bool defaultVal) const
{
    const QJsonObject ext = m_root.value("extensions").toObject();
    if (!ext.contains(id))
        return defaultVal;
    return ext.value(id).toBool(defaultVal);
}

void SettingsStore::setExtensionEnabled(const QString &id, bool enabled)
{
    QJsonObject ext = m_root.value("extensions").toObject();
    ext[id] = enabled;
    m_root["extensions"] = ext;
    touchAndSave();
}

// ---- 埋点 ----

void SettingsStore::incrementInteractionCount()
{
    const int n = m_root.value("interactionCount").toInt();
    m_root["interactionCount"] = n + 1;
    save();   // 埋点写入不触发 settingsChanged，避免 UI 无谓刷新
}

int SettingsStore::interactionCount() const
{
    return m_root.value("interactionCount").toInt();
}

void SettingsStore::resetAll()
{
    m_root = QJsonObject();
    touchAndSave();
}

} // namespace DeskMate
