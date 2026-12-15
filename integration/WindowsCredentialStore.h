#ifndef WINDOWSCREDENTIALSTORE_H
#define WINDOWSCREDENTIALSTORE_H

#include <QString>
#include "integration/ICredentialStore.h"

namespace DeskMate {

// ICredentialStore 的 Windows 实现：基于 Credential Manager（wincred.h）。
// 凭据由操作系统加密并绑定当前用户账户，不以明文落盘（架构规则 R7）。
// key 映射为目标名 "DeskMate/<key>"，避免与其他应用冲突。
//
// T-287 改名迁移：读侧兼容旧前缀 "SpiritPet/<key>"（新前缀读不到才回退），
// 写侧在新值落盘后清掉旧前缀同名条目，remove 侧新旧都删。
// 这样老用户升级后不需要重新授权，凭据管理器里也不会长期留一份失效旧值。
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
    mutable unsigned long m_lastError = 0;
};

} // namespace DeskMate

#endif // WINDOWSCREDENTIALSTORE_H
