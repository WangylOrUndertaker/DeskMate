#ifndef EXTENSIONMANAGER_H
#define EXTENSIONMANAGER_H

#include <QObject>
#include <map>
#include <memory>
#include <string>
#include "interfaces/IFeature.h"

namespace SpiritPet {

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
    ~ExtensionManager() override;

    // 关闭所有扩展（解除它们对内核对象的引用）。
    // 必须在 CapabilityBus 销毁之前调用：QObject 子对象按创建顺序销毁，
    // bus（先创建）会先于本管理器销毁；而扩展析构会访问 bus。
    // 因此由 PetApplication 析构体在 QObject 基类析构（deleteChildren）之前显式调用。
    void shutdownAll();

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

} // namespace SpiritPet

#endif // EXTENSIONMANAGER_H
