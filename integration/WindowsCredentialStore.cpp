#include "integration/WindowsCredentialStore.h"

#include <QByteArray>
#include <QMutexLocker>

#include <qt_windows.h>
#include <wincred.h>

namespace DeskMate {

namespace {

// QString（UTF-16）-> std::wstring，避免中间编码转换
std::wstring toWString(const QString &s)
{
    return std::wstring(reinterpret_cast<const wchar_t *>(s.utf16()), s.size());
}

// Windows 凭据管理器对**单个**条目的 CredentialBlob 有硬上限：
//   CRED_MAX_CREDENTIAL_BLOB_SIZE == 5 * 512 == 2560 字节
// 超过就 CredWriteW 失败，GetLastError() = 1783 (ERROR_INVALID_USER_BUFFER)。
//
// 为什么必须分片（T-248，2026-12-13 实测）：
// 飞书的 user_access_token / refresh_token 是 DPoP 结构的超长串，实测远超 2560。
// 旧代码直接把整串丢给 CredWriteW，于是**这两个键静默写入失败**，而同一次调用里
// 短值（appId 20B / appSecret 32B / scope 781B / 时间戳 10B）全部成功 ——
// 表现就是"当次会话一切正常，重启后必须重新授权"。这个组合特别容易误判成
// "飞书 token 过期了"，因为失败发生在写入侧而不是读取侧，日志里一点痕迹都没有。
//
// 分片方案对调用方完全透明：值切成 N 块存成 <key>#<i>，再存一条
// <key>#count 记块数。读取时按块拼回。旧的整块条目（若有）仍能正常读，
// 保证升级路径不丢已存凭证。
constexpr int kMaxBlob = 2560;

// 单块大小取 2000 字节，留足余量：
// 分片要按 **UTF-8 字节** 切，但值本身是 QString。如果按 2000 个 QChar 切，
// 每字符最多 3 字节 UTF-8（BMP 内），理论上会到 6000 字节又超限。
// 所以按字符切时用 512 作为保守上界（512*3 = 1536 < 2560）。
constexpr int kChunkChars = 512;

QString partKey(const QString &key, int i)
{
    return QStringLiteral("%1#%2").arg(key).arg(i);
}

QString countKey(const QString &key)
{
    return key + QStringLiteral("#count");
}

} // namespace


// 写单个凭据条目（不分片）。成功返回 true。
bool writeOne(const QString &target, const QByteArray &utf8, unsigned long *err)
{
    const std::wstring t = toWString(target);
    // Credential Manager 对同一目标名重复 CredWrite 会返回 ERROR_ALREADY_EXISTS，
    // 先删除再写入以保证"覆盖"语义；删除失败（本来就不存在）可忽略。
    CredDeleteW(t.c_str(), CRED_TYPE_GENERIC, 0);

    CREDENTIALW cred{};
    cred.Type = CRED_TYPE_GENERIC;
    cred.TargetName = const_cast<LPWSTR>(t.c_str());
    cred.CredentialBlobSize = static_cast<DWORD>(utf8.size());
    cred.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<char *>(utf8.constData()));
    cred.Persist = CRED_PERSIST_LOCAL_MACHINE;   // 重启后仍可读（验收标准 4）
    cred.UserName = const_cast<LPWSTR>(L"DeskMate");

    if (!CredWriteW(&cred, 0)) {
        if (err)
            *err = GetLastError();
        return false;
    }
    return true;
}

// 读单个凭据条目；不存在返回 nullopt
std::optional<QString> readOne(const QString &target, unsigned long *err)
{
    const std::wstring t = toWString(target);
    PCREDENTIALW raw = nullptr;
    if (!CredReadW(t.c_str(), CRED_TYPE_GENERIC, 0, &raw)) {
        if (err)
            *err = GetLastError();
        return std::nullopt;
    }
    struct CredGuard {
        PCREDENTIALW p;
        ~CredGuard() { CredFree(p); }
    } guard{raw};

    const int size = static_cast<int>(raw->CredentialBlobSize);
    if (size <= 0)
        return QString();
    return QString::fromUtf8(reinterpret_cast<const char *>(raw->CredentialBlob), size);
}

bool deleteOne(const QString &target)
{
    const std::wstring t = toWString(target);
    if (!CredDeleteW(t.c_str(), CRED_TYPE_GENERIC, 0))
        return GetLastError() == ERROR_NOT_FOUND;
    return true;
}

// 前缀只有一个：DeskMate/。T-287 改名时曾保留 SpiritPet/ 双查做迁移，
// T-294 按用户指示删除——本项目**没有老用户**，迁移代码不存在收益，只会是
// 一处必须维护的死分支。（用户原话："没有老用户，所以你可以直接修改"）
static const char *const kTargetPrefix = "DeskMate/";
namespace {

QString nameFor(const QString &prefix, const QString &key)
{
    return prefix + key;
}

bool doSet(const QString &prefix, const QString &key, const QString &secret,
           unsigned long *err)
{
    const QString base = nameFor(prefix, key);

    // 先清掉可能存在的旧分片，避免"上次 5 块、这次 3 块"时残留第 4、5 块，
    // 读回来会拼出一串垃圾。
    const auto oldCount = readOne(nameFor(prefix, countKey(key)), nullptr);
    if (oldCount.has_value()) {
        const int n = oldCount->toInt();
        for (int i = 0; i < n; ++i)
            deleteOne(nameFor(prefix, partKey(key, i)));
        deleteOne(nameFor(prefix, countKey(key)));
    }
    // 旧版整块条目也一并清掉（升级后不该再有；留着会在读侧造成歧义）
    deleteOne(base);

    // 短值走原路径，保持与既有行为一致（也避免无谓地多出 #count 条目）
    const QByteArray utf8 = secret.toUtf8();
    if (utf8.size() <= kMaxBlob)
        return writeOne(base, utf8, err);

    // 超长值：按字符切块，逐块写入
    const int total = secret.size();
    const int parts = (total + kChunkChars - 1) / kChunkChars;
    for (int i = 0; i < parts; ++i) {
        const QString chunk = secret.mid(i * kChunkChars, kChunkChars);
        const QByteArray chunkUtf8 = chunk.toUtf8();
        // 兜底：极端字符组合下按字符数切仍可能超限，此时报错而不是静默截断
        if (chunkUtf8.size() > kMaxBlob) {
            if (err)
                *err = ERROR_INVALID_USER_BUFFER;
            return false;
        }
        if (!writeOne(nameFor(prefix, partKey(key, i)), chunkUtf8, err))
            return false;
    }
    // 最后写块数。顺序有讲究：块数存在 = 这批分片完整可用。
    // 反过来先写块数、中途失败，读取端会去拼不存在的块。
    return writeOne(nameFor(prefix, countKey(key)), QByteArray::number(parts), err);
}

std::optional<QString> doGet(const QString &prefix, const QString &key,
                             unsigned long *err)
{
    // 分片优先：有 #count 说明是分片存储的
    const auto countStr = readOne(nameFor(prefix, countKey(key)), nullptr);
    if (countStr.has_value()) {
        const int parts = countStr->toInt();
        QString out;
        for (int i = 0; i < parts; ++i) {
            const auto chunk = readOne(nameFor(prefix, partKey(key, i)), err);
            if (!chunk.has_value()) {
                // 分片缺失 = 数据不完整。返回 nullopt 让上层当作"没有"，
                // 而不是拼出半截 token 去请求接口（那会得到更难懂的 401）。
                if (err && *err == 0)
                    *err = ERROR_NOT_FOUND;
                return std::nullopt;
            }
            out += *chunk;
        }
        return out;
    }

    // 没有 #count = 短值，按整块读。
    // ⚠ 别被历史注释误导：这里**不是**"旧版存量数据"的兼容分支，
    // 而是所有 ≤kMaxBlob 的值的**主力读路径**（doSet 短值就是整块 writeOne）。
    // T-294 复查时差点当成迁移代码删掉——删了短 token 就全部读不出来。
    return readOne(nameFor(prefix, key), err);
}

bool doRemove(const QString &prefix, const QString &key, unsigned long *err)
{
    bool ok = true;
    const auto countStr = readOne(nameFor(prefix, countKey(key)), nullptr);
    if (countStr.has_value()) {
        const int parts = countStr->toInt();
        for (int i = 0; i < parts; ++i) {
            if (!deleteOne(nameFor(prefix, partKey(key, i))))
                ok = false;
        }
        if (!deleteOne(nameFor(prefix, countKey(key))))
            ok = false;
    }
    // 旧版整块条目（未分片的短值）
    if (!deleteOne(nameFor(prefix, key)))
        ok = false;
    if (!ok && err)
        *err = ERROR_NOT_FOUND;
    return ok;
}

} // namespace

bool WindowsCredentialStore::set(const QString &key, const QString &secret)
{
    QMutexLocker lk(&m_mutex);   // D-110：GUI 写 vs worker 读
    m_lastError = 0;
    return doSet(QString::fromLatin1(kTargetPrefix), key, secret, &m_lastError);
}

std::optional<QString> WindowsCredentialStore::get(const QString &key) const
{
    QMutexLocker lk(&m_mutex);   // D-110
    m_lastError = 0;
    return doGet(QString::fromLatin1(kTargetPrefix), key, &m_lastError);
}

bool WindowsCredentialStore::remove(const QString &key)
{
    QMutexLocker lk(&m_mutex);   // D-110
    m_lastError = 0;

    const bool ok = doRemove(QString::fromLatin1(kTargetPrefix), key, &m_lastError);
    if (!ok) {
        m_lastError = ERROR_NOT_FOUND;
        return false;
    }
    return true;
}

unsigned long WindowsCredentialStore::lastError() const
{
    QMutexLocker lk(&m_mutex);   // D-110
    return m_lastError;
}

} // namespace DeskMate
