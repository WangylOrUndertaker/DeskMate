#include "NativeFolderDialog.h"
#include "interfaces/TextBridge.h"

#include <QDir>

#include <windows.h>
#include <shobjidl.h>   // IFileOpenDialog / FOS_PICKFOLDERS
#include <shlguid.h>

namespace DeskMate {

NativeFolderDialog::NativeFolderDialog(QObject *parent)
    : QObject(parent)
{
}

QString NativeFolderDialog::pickFolder(const QString &initialDir)
{
    // COM 初始化：IFileOpenDialog 需要 STA。Qt GUI 线程通常已 CoInitialize，
    // 这里用 RAII 兜底（S_FALSE 表示已初始化，不重复卸载）。
    const HRESULT hrInit = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    const bool needUninit = SUCCEEDED(hrInit);   // S_OK 才需卸载；S_FALSE=已初始化

    QString result;
    IFileOpenDialog *dialog = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&dialog));
    if (SUCCEEDED(hr) && dialog) {
        DWORD options = 0;
        dialog->GetOptions(&options);
        dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
        dialog->SetTitle(TextBridge::t("#000421").toStdWString().c_str());

        // 初始目录（存在才设，避免无效路径导致对话框报错）
        if (!initialDir.isEmpty()) {
            const QString norm = QDir::fromNativeSeparators(initialDir);
            IShellItem *initItem = nullptr;
            const std::wstring wpath = norm.toStdWString();
            if (SUCCEEDED(SHCreateItemFromParsingName(wpath.c_str(), nullptr, IID_PPV_ARGS(&initItem)))
                && initItem) {
                dialog->SetFolder(initItem);
                initItem->Release();
            }
        }

        hr = dialog->Show(nullptr);
        if (SUCCEEDED(hr)) {
            IShellItem *item = nullptr;
            if (SUCCEEDED(dialog->GetResult(&item)) && item) {
                PWSTR path = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                    result = QDir::fromNativeSeparators(QString::fromWCharArray(path));
                    CoTaskMemFree(path);
                }
                item->Release();
            }
        }
        dialog->Release();
    }

    if (needUninit)
        CoUninitialize();
    return result;   // 取消/失败=空串，调用方不改配置
}

} // namespace DeskMate
