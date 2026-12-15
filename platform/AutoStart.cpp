#include "AutoStart.h"

#include <QCoreApplication>
#include <QDir>

#include <windows.h>

namespace DeskMate {
namespace AutoStart {

static const wchar_t *kRunKeyPath =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
// 自启值名 = 产品名（T-287 起由 SpiritPet 改名为 DeskMate）
static const wchar_t *kValueName = L"DeskMate";
// 历史版本遗留值名：两个旧值名都要认，否则老用户升级后开机启动项指向旧 exe
// （旧 exe 已被卸载/改名 → 开机报错，且用户在新版里看不到"自启已开"）。
//   · "SpiritPetSpiritPet"：v0.2 之前的双写 bug 产物
//   · "SpiritPet"：T-287 改名前的值名，**必须迁移**
static const wchar_t *kLegacyValueNames[] = {
    L"SpiritPetSpiritPet",
    L"SpiritPet",
};

static void removeLegacyValues(HKEY key)
{
    for (const wchar_t *legacy : kLegacyValueNames) {
        // 值本就不存在时返回 ERROR_FILE_NOT_FOUND，属正常情况，忽略
        RegDeleteValueW(key, legacy);
    }
}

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

bool isEnabledOrLegacy()
{
    // 过渡期兼容：若新值不存在而旧值存在，视为已启用（随后由 setEnabled 迁移到新值）
    if (isEnabled())
        return true;
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, KEY_READ, &key) != ERROR_SUCCESS)
        return false;
    bool found = false;
    for (const wchar_t *legacy : kLegacyValueNames) {
        wchar_t buffer[MAX_PATH] = {0};
        DWORD size = sizeof(buffer);
        DWORD type = 0;
        if (RegQueryValueExW(key, legacy, nullptr, &type,
                             reinterpret_cast<LPBYTE>(buffer), &size) == ERROR_SUCCESS
            && type == REG_SZ && buffer[0] != L'\0') {
            found = true;
            break;
        }
    }
    RegCloseKey(key);
    return found;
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

    // 无论开/关，先清理历史遗留值名（幂等，保证改名后不会残留双份自启项）
    removeLegacyValues(key);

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
