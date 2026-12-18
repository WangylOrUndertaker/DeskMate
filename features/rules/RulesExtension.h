#ifndef RULESEXTENSION_H
#define RULESEXTENSION_H

#include <QObject>
#include "interfaces/IFeature.h"

namespace DeskMate {

class CapabilityBus;
class SettingsStore;

// 外部规则插件（D-103 / T-986）：业务规则（工时口径等）不硬编码在代码里，
// 从固定规则目录加载。用户拍板：
//   「工时等功能的业务规则不硬编码在代码中，而是从固定规则目录中加载；
//     规则识别和匹配先基于目录列表及文件名完成，暂不实现目录内容检索，
//     同时保留读取指定文件内容用于后续规则解析的能力。」
//
// 本插件只做"需求关键词 → 规则文件名匹配"（RuleMatch 纯函数），
// 返回候选文件的**完整路径**；读内容解析由既有 read_file 完成（不重复造读取）。
// 规则目录默认 %LOCALAPPDATA%/DeskMateRule，设置页可改（SettingsStore::ruleDir）。
//
// 取数类工具（B8）：directResult=false——匹配结果是给 AI 的原料，
// AI 读规则文件后按规则执行任务，不把候选列表原样吐给用户。
class RulesExtension : public QObject, public IFeature
{
    Q_OBJECT
public:
    explicit RulesExtension(CapabilityBus *bus, SettingsStore *settings,
                            QObject *parent = nullptr);
    ~RulesExtension() override;

    FeatureManifest manifest() const override;
    void initialize() override;
    void setEnabled(bool enabled) override;
    bool isEnabled() const override { return m_enabled; }
    void shutdown() override;   // 注销工具、置空指针（铁律 12）

private:
    void registerTools();
    void unregisterTools();

    CapabilityBus *m_bus = nullptr;
    SettingsStore *m_settings = nullptr;
    bool m_enabled = false;
    bool m_initialized = false;
};

} // namespace DeskMate

#endif // RULESEXTENSION_H
