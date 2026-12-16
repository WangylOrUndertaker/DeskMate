#include "SettingsStore.h"

#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonParseError>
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
