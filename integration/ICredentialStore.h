#ifndef ICREDENTIALSTORE_H
#define ICREDENTIALSTORE_H

#include <QString>
#include <optional>

namespace SpiritPet {

// 集成层接口：凭据存取（飞书 token 等）。
// 实现必须落到操作系统安全存储（Windows 凭据管理器），禁止明文文件。
// 架构规则 R7：凭据不落明文，所有 token 只经本接口。
class ICredentialStore
{
public:
    virtual ~ICredentialStore() = default;

    // 写入/覆盖凭据；返回是否成功
    virtual bool set(const QString &key, const QString &secret) = 0;

    // 读取凭据；不存在或读取失败返回 nullopt
    virtual std::optional<QString> get(const QString &key) const = 0;

    // 删除凭据；key 不存在时返回 true
    virtual bool remove(const QString &key) = 0;
};

} // namespace SpiritPet

#endif // ICREDENTIALSTORE_H
