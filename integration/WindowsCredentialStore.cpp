#include "integration/WindowsCredentialStore.h"

#include <qt_windows.h>
#include <wincred.h>

namespace SpiritPet {

namespace {

// QString（UTF-16）-> std::wstring，避免中间编码转换
std::wstring toWString(const QString &s)
{
    return std::wstring(reinterpret_cast<const wchar_t *>(s.utf16()), s.size());
}

} // namespace

QString WindowsCredentialStore::targetName(const QString &key)
{
    return QStringLiteral("SpiritPet/") + key;
}

bool WindowsCredentialStore::set(const QString &key, const QString &secret)
{
    m_lastError = 0;
    const std::wstring target = toWString(targetName(key));
    const QByteArray utf8 = secret.toUtf8();

    // Credential Manager 对同一目标名重复 CredWrite 会返回 ERROR_ALREADY_EXISTS，
    // 先删除再写入以保证"覆盖"语义；删除失败（本来就不存在）可忽略。
    CredDeleteW(target.c_str(), CRED_TYPE_GENERIC, 0);

    CREDENTIALW cred{};
    cred.Type = CRED_TYPE_GENERIC;
    cred.TargetName = const_cast<LPWSTR>(target.c_str());
    cred.CredentialBlobSize = static_cast<DWORD>(utf8.size());
    cred.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<char *>(utf8.constData()));
    cred.Persist = CRED_PERSIST_LOCAL_MACHINE;   // 重启后仍可读（验收标准 4）
    cred.UserName = const_cast<LPWSTR>(L"SpiritPet");

    if (!CredWriteW(&cred, 0)) {
        m_lastError = GetLastError();
        return false;
    }
    return true;
}

std::optional<QString> WindowsCredentialStore::get(const QString &key) const
{
    m_lastError = 0;
    const std::wstring target = toWString(targetName(key));

    PCREDENTIALW raw = nullptr;
    if (!CredReadW(target.c_str(), CRED_TYPE_GENERIC, 0, &raw)) {
        m_lastError = GetLastError();
        return std::nullopt;
    }
    // CredRead 返回的内存必须用 CredFree 释放；用 RAII 保证异常路径也不泄漏
    struct CredGuard {
        PCREDENTIALW p;
        ~CredGuard() { CredFree(p); }
    } guard{raw};

    const int size = static_cast<int>(raw->CredentialBlobSize);
    if (size <= 0)
        return QString();
    return QString::fromUtf8(reinterpret_cast<const char *>(raw->CredentialBlob), size);
}

bool WindowsCredentialStore::remove(const QString &key)
{
    m_lastError = 0;
    const std::wstring target = toWString(targetName(key));
    if (!CredDeleteW(target.c_str(), CRED_TYPE_GENERIC, 0)) {
        m_lastError = GetLastError();
        // 不存在视为成功（接口契约：key 不存在时返回 true）
        return m_lastError == ERROR_NOT_FOUND;
    }
    return true;
}

} // namespace SpiritPet
