#ifndef WINDOWSCREDENTIALSTORE_H
#define WINDOWSCREDENTIALSTORE_H

#include <QString>
#include <QMutex>
#include "integration/ICredentialStore.h"

namespace DeskMate {

// ICredentialStore 的 Windows 实现：基于 Credential Manager（wincred.h）。
// 凭据由操作系统加密并绑定当前用户账户，不以明文落盘（架构规则 R7）。
// key 映射为目标名 "DeskMate/<key>"，避免与其他应用冲突。
//
// T-294：改名前的兼容逻辑（旧前缀 "SpiritPet/<key>" 双查 + 写后删旧）已删除。
// 本项目没有老用户，那套迁移代码是纯粹的维护负担——见 TASKS.md T-294。
class WindowsCredentialStore : public ICredentialStore
{
public:
    WindowsCredentialStore() = default;
    ~WindowsCredentialStore() override = default;

    bool set(const QString &key, const QString &secret) override;
    std::optional<QString> get(const QString &key) const override;
    bool remove(const QString &key) override;

    // 最近一次失败的错误码（成功后清零），供诊断使用
    unsigned long lastError() const override;

private:
    mutable unsigned long m_lastError = 0;
    // D-110：凭据管理器 API 本身线程安全，但 m_lastError 与分片读写的原子性需保护：
    // worker 线程读站点令牌/搜索Key 与 GUI 线程写凭据并发。递归锁（get 内部读多块）。
    mutable QMutex m_mutex{QMutex::Recursive};
};

} // namespace DeskMate

#endif // WINDOWSCREDENTIALSTORE_H
