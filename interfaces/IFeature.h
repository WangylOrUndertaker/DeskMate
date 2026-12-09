#ifndef IFEATURE_H
#define IFEATURE_H

#include <QString>
#include <QObject>

namespace SpiritPet {

// 扩展清单：描述一个扩展的元信息（对应需求单 11.4 manifest）
struct FeatureManifest {
    QString id;          // 扩展唯一标识，如 "workbuddy-link"
    QString name;        // 显示名称，如 "WorkBuddy 联动"
    QString version;     // 语义化版本号
    int apiVersion = 1;  // 扩展 API 版本
};

// 扩展接口：所有功能扩展必须实现此接口。
// 内核通过 ExtensionManager 统一注册/启用/禁用扩展，
// 内核代码不包含任何具体扩展的专用逻辑（需求单原则 6）。
class IFeature
{
public:
    virtual ~IFeature() = default;

    // 返回扩展清单信息
    virtual FeatureManifest manifest() const = 0;

    // 扩展初始化：注册到能力总线、申请扩展点等
    virtual void initialize() = 0;

    // 扩展启用/禁用（禁用后应停止一切活动并释放资源）
    virtual void setEnabled(bool enabled) = 0;
    virtual bool isEnabled() const = 0;

    // 扩展关闭：在内核对象（CapabilityBus 等）销毁之前调用，
    // 扩展必须在此解除对内核对象的全部引用（置空指针、停止定时器、注销数据源）。
    // 调用后扩展不得再访问任何内核对象——析构函数中也一样。
    // 默认空实现：不依赖内核对象的扩展无需重写。
    virtual void shutdown() {}
};

} // namespace SpiritPet

#endif // IFEATURE_H
