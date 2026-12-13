#ifndef WINDOWSCREDENTIALSTORE_H
#define WINDOWSCREDENTIALSTORE_H

#include <QString>
#include "integration/ICredentialStore.h"

namespace SpiritPet {

// ICredentialStore 的 Windows 实现：基于 Credential Manager（wincred.h）。
// 凭据由操作系统加密并绑定当前用户账户，不以明文落盘（架构规则 R7）。
// key 映射为目标名 "SpiritPet/<key>"，避免与其他应用冲突。
class WindowsCredentialStore : public ICredentialStore
{
public:
    WindowsCredentialStore() = default;
    ~WindowsCredentialStore() override = default;

    bool set(const QString &key, const QString &secret) override;
    std::optional<QString> get(const QString &key) const override;
    bool remove(const QString &key) override;

    // 最近一次失败的错误码（成功后清零），供诊断使用
    unsigned long lastError() const override { return m_lastError; }

private:
    static QString targetName(const QString &key);
    mutable unsigned long m_lastError = 0;
};

} // namespace SpiritPet

#endif // WINDOWSCREDENTIALSTORE_H
