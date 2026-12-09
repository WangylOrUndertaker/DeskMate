#ifndef EXTENSIONMANAGER_H
#define EXTENSIONMANAGER_H

#include <QObject>
#include <map>
#include <memory>
#include <string>
#include "interfaces/IFeature.h"

namespace LingChong {

class CapabilityBus;
class SettingsStore;

// 扩展管理器：负责扩展的注册、启用/禁用、生命周期管理。
// 新增功能只需实现 IFeature 接口并调用 registerExtension 即可接入，
// 无需改动内核框架（需求单关键点 1）。
class ExtensionManager : public QObject
{
    Q_OBJECT
public:
    explicit ExtensionManager(CapabilityBus *bus, SettingsStore *settings, QObject *parent = nullptr);

    // 注册扩展（注册后默认按设置中的启用状态初始化）
    void registerExtension(std::unique_ptr<IFeature> feature);

    // 启用/禁用扩展（持久化到设置）
    void setExtensionEnabled(const QString &id, bool enabled);
    bool isExtensionEnabled(const QString &id) const;

    // 已注册扩展列表（供设置面板展示）
    QList<FeatureManifest> extensions() const;

signals:
    void extensionEnabledChanged(const QString &id, bool enabled);

private:
    struct Entry {
        std::unique_ptr<IFeature> feature;
        bool enabled = true;
    };
    // Entry 含 unique_ptr 不可拷贝，std::map 支持不可拷贝值类型（节点式容器）
    std::map<std::wstring, std::unique_ptr<Entry>> m_extensions;
    CapabilityBus *m_bus;
    SettingsStore *m_settings;
};

} // namespace LingChong

#endif // EXTENSIONMANAGER_H
