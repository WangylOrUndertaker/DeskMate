#ifndef NATIVEFOLDERDIALOG_H
#define NATIVEFOLDERDIALOG_H

#include <QObject>
#include <QString>

namespace DeskMate {

// 原生文件夹选择对话框（D-105 / T-988）。
//
// 用户反馈：「保存路径和规则路径，需要支持选择路径功能，目前手动输入有点麻烦」。
// 项目门禁（check-ui-spec R8）禁 QtQuick.Dialogs（拉 Qt5Widgets +5.5MB，已弃用），
// 故走纯 Win32 IFileOpenDialog（FOS_PICKFOLDERS），零新增体积（ole32/shell32 系统库）。
//
// 经 Bootstrap 注入 QML 上下文（systemDialog），LocalPathCard 的「选择」按钮调用。
// 取消/失败返回空串，调用方据此不改配置（绝不把空串当路径写进去）。
class NativeFolderDialog : public QObject
{
    Q_OBJECT
public:
    explicit NativeFolderDialog(QObject *parent = nullptr);

    // 弹系统文件夹选择框。initialDir 为初始目录（空=系统默认）；
    // 返回选中的绝对路径（正斜杠），取消或失败返回空串。
    Q_INVOKABLE QString pickFolder(const QString &initialDir = QString());
};

} // namespace DeskMate

#endif // NATIVEFOLDERDIALOG_H
