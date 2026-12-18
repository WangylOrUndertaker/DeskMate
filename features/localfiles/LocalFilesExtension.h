#ifndef LOCALFILESEXTENSION_H
#define LOCALFILESEXTENSION_H

#include <QObject>
#include "interfaces/IFeature.h"

namespace DeskMate {

class CapabilityBus;
class SettingsStore;

// 本地文件插件（D-92 / T-975）：首个参考插件，验证"新增能力只加独立模块"。
//
// 接入方式（新插件的最小变更样板）：
//   ① 本目录实现 IFeature + 在 initialize() 向总线注册工具；
//   ② AppCore::setupExtensions() 登记表加一行 registerExtension；
//   ③ CMakeLists 源清单加本目录；
//   ④ 按 D-89 配测试与触发映射。
// 对话管线 / CommandChannel 核心 / Bootstrap / QML 页面零改动。
//
// 权限口径（用户拍板）：自研可信插件默认放行 + 设置可关
// （ExtensionManager 的启停即工具可见性开关）。
class LocalFilesExtension : public QObject, public IFeature
{
    Q_OBJECT
public:
    // settings 可空（D-103）：空时 write_file 用默认保存路径
    // （%LOCALAPPDATA%/DeskMate），行为与配置默认值一致，单测无设置也能跑。
    explicit LocalFilesExtension(CapabilityBus *bus, SettingsStore *settings = nullptr,
                                 QObject *parent = nullptr);
    ~LocalFilesExtension() override;

    FeatureManifest manifest() const override;
    void initialize() override;
    void setEnabled(bool enabled) override;
    bool isEnabled() const override { return m_enabled; }
    void shutdown() override;   // 注销工具、置空 bus（铁律 12）

private:
    void registerTools();
    void unregisterTools();

    CapabilityBus *m_bus = nullptr;
    SettingsStore *m_settings = nullptr;   // D-103：write_file 保存路径来源（可空=默认）
    bool m_enabled = false;
    bool m_initialized = false;
};

} // namespace DeskMate

#endif // LOCALFILESEXTENSION_H
