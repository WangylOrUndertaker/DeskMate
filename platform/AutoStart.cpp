#include "AutoStart.h"

#include <QCoreApplication>
#include <QDir>

#include <windows.h>

namespace DeskMate {
namespace AutoStart {

static const wchar_t *kRunKeyPath =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
// 自启值名 = 产品名。
// T-294：T-287 改名时这里曾有一份遗留值名列表（"SpiritPetSpiritPet" /
// "SpiritPet"）用于迁移老用户。按用户指示删除——没有老用户，
// 那份列表的存在意义只是每次 setEnabled 多两次无效的 RegDeleteValueW。
static const wchar_t *kValueName = L"DeskMate";

static QString currentExePath()
{
    return QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
}

bool isEnabled()
{
    HKEY key = nullptr;
    LONG err = RegOpenKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, KEY_READ, &key);
    if (err != ERROR_SUCCESS)
        return false;

    wchar_t buffer[MAX_PATH] = {0};
    DWORD size = sizeof(buffer);
    DWORD type = 0;
    err = RegQueryValueExW(key, kValueName, nullptr, &type,
                           reinterpret_cast<LPBYTE>(buffer), &size);
    RegCloseKey(key);

    if (err != ERROR_SUCCESS || type != REG_SZ)
        return false;

    // 值存在即视为已启用（不严格比对路径，允许程序被移动后仍生效）
    return buffer[0] != L'\0';
}

bool setEnabled(bool enabled, const QString &exePath)
{
    HKEY key = nullptr;
    LONG err = RegOpenKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, KEY_SET_VALUE, &key);
    if (err != ERROR_SUCCESS) {
        // Run 键不存在时创建
        err = RegCreateKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, nullptr,
                              REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, nullptr,
                              &key, nullptr);
        if (err != ERROR_SUCCESS)
            return false;
    }

    // T-294 前这里先调 removeLegacyValues(key) 清遗留值名，随迁移列表一并删除
    bool success = false;
    if (enabled) {
        const QString path = exePath.isEmpty() ? currentExePath() : exePath;
        const std::wstring value = path.toStdWString();
        // 路径含空格时需要加引号（Windows Run 键的约定）
        std::wstring quoted = L"\"" + value + L"\"";
        err = RegSetValueExW(key, kValueName, 0, REG_SZ,
                             reinterpret_cast<const BYTE *>(quoted.c_str()),
                             static_cast<DWORD>((quoted.size() + 1) * sizeof(wchar_t)));
        success = (err == ERROR_SUCCESS);
    } else {
        err = RegDeleteValueW(key, kValueName);
        // 值本就不存在时也视为成功（幂等）
        success = (err == ERROR_SUCCESS || err == ERROR_FILE_NOT_FOUND);
    }

    RegCloseKey(key);
    return success;
}

} // namespace AutoStart
} // namespace DeskMate
