#ifndef TEXTBRIDGE_H
#define TEXTBRIDGE_H

#include <QHash>
#include <QObject>
#include <QString>

namespace DeskMate {

// 界面文案 key → value 的唯一运行时入口（D-112 / T-995，用户要求）。
//
// 用户原话：「本地存一份 translate.json 文档，只存储 key + value，然后界面
// 代码替换为对应的 key，后续的文案新增都使用 key」。
//
// 设计：
//   · ui/assets/translate.json（qrc:/assets/translate.json）只存 {"#000001":"确认",…}，
//     是界面文案的唯一事实源；改文案只改这份 JSON，不动 QML/C++。
//   · QML 侧：上下文属性 tr（app/Bootstrap.cpp 注入），写法 tr.id("#000001")；
//     带占位符的值保留 %1/%2，QML 继续 .arg(...)。
//   · C++ 侧（托盘菜单/对话框标题/工具 title/待办日期前缀等）：TextBridge::t("#000418")。
//   · 放 interfaces/：所有层都能 include（platform/integration/core/features/app），
//     本类只用 QtCore（QObject/QFile/QJsonDocument），不破坏「interfaces 仅 Qt5::Core」。
//   · 新门禁 tools/dev/check-text-id.py 守：QML 不许再写中文裸串/qsTr（必须 key）、
//     引用的 key 必须存在、translate.json 结构合法。
class TextBridge : public QObject
{
    Q_OBJECT
public:
    explicit TextBridge(QObject *parent = nullptr);

    // QML 用：tr.id("#000001")。未知 key 原样返回 key（并在日志告警一次），
    // 不返回空串——空串会让界面静默消失，比露出 key 更难排查。
    Q_INVOKABLE QString id(const QString &key) const;

    // C++ 用：TextBridge::t("#000418")。与 id() 同一份缓存。
    static QString t(const QString &key);

    // 进程内已加载的条目数（自测 E63 用；加载失败为 0）。
    static int entryCount();

    // 清空缓存后重新读 qrc（自测用）。
    static bool reload();

private:
    static const QHash<QString, QString> &table();
};

} // namespace DeskMate

#endif // TEXTBRIDGE_H
