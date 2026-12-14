#include "SettingsStore.h"

#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QSaveFile>
#include <QDateTime>

namespace SpiritPet {

SettingsStore::SettingsStore(QObject *parent)
    : QObject(parent)
{
    load();
}

QString SettingsStore::configPath() const
{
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
    m_loaded = true;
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

} // namespace SpiritPet
