#include "ExtensionManager.h"
#include "CapabilityBus.h"
#include "SettingsStore.h"

namespace SpiritPet {

ExtensionManager::ExtensionManager(CapabilityBus *bus, SettingsStore *settings, QObject *parent)
    : QObject(parent)
    , m_bus(bus)
    , m_settings(settings)
{
}

ExtensionManager::~ExtensionManager()
{
    shutdownAll();
}

void ExtensionManager::shutdownAll()
{
    // 必须在 CapabilityBus 被销毁之前调用（见 PetApplication::~PetApplication）。
    // 此处运行时 bus 与 settings 仍然有效，扩展可安全注销数据源。
    for (auto &kv : m_extensions) {
        if (kv.second && kv.second->feature)
            kv.second->feature->shutdown();
    }
}

void ExtensionManager::registerExtension(std::unique_ptr<IFeature> feature)
{
    FeatureManifest mf = feature->manifest();
    auto entry = std::make_unique<Entry>();
    entry->feature = std::move(feature);

    // 从设置读取启用状态；未设置过则默认启用
    const bool enabled = m_settings->extensionEnabled(mf.id, true);
    entry->enabled = enabled;

    if (enabled) {
        entry->feature->initialize();
        entry->feature->setEnabled(true);
    }
    m_extensions[mf.id.toStdWString()] = std::move(entry);
}

void ExtensionManager::setExtensionEnabled(const QString &id, bool enabled)
{
    auto it = m_extensions.find(id.toStdWString());
    if (it == m_extensions.end())
        return;

    Entry &entry = *it->second;
    if (entry.enabled == enabled)
        return;

    entry.enabled = enabled;
    if (enabled) {
        entry.feature->initialize();
        entry.feature->setEnabled(true);
    } else {
        entry.feature->setEnabled(false);
    }
    m_settings->setExtensionEnabled(id, enabled);
    emit extensionEnabledChanged(id, enabled);
}

bool ExtensionManager::isExtensionEnabled(const QString &id) const
{
    auto it = m_extensions.find(id.toStdWString());
    return it != m_extensions.end() ? it->second->enabled : false;
}

QList<FeatureManifest> ExtensionManager::extensions() const
{
    QList<FeatureManifest> result;
    for (const auto &kv : m_extensions) {
        result.append(kv.second->feature->manifest());
    }
    return result;
}

} // namespace SpiritPet
