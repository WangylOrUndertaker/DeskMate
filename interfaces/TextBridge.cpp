#include "interfaces/TextBridge.h"

#include <QDebug>
#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QMutex>
#include <QMutexLocker>

namespace DeskMate {

namespace {

const char *const kTranslatePath = ":/assets/translate.json";

QMutex g_mutex(QMutex::Recursive);
QHash<QString, QString> g_table;
bool g_loaded = false;

void loadTable()
{
    QMutexLocker lk(&g_mutex);
    if (g_loaded)
        return;
    g_loaded = true;
    QFile f(QString::fromLatin1(kTranslatePath));
    if (!f.open(QIODevice::ReadOnly)) {
        qWarning().noquote() << "[DeskMate][text] 打不开 translate.json：" << kTranslatePath;
        return;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject()) {
        qWarning().noquote() << "[DeskMate][text] translate.json 不是 JSON 对象";
        return;
    }
    const QJsonObject o = doc.object();
    for (auto it = o.constBegin(); it != o.constEnd(); ++it) {
        if (it.value().isString())
            g_table.insert(it.key(), it.value().toString());
    }
}

} // namespace

TextBridge::TextBridge(QObject *parent)
    : QObject(parent)
{
    loadTable();
}

const QHash<QString, QString> &TextBridge::table()
{
    loadTable();
    return g_table;
}

QString TextBridge::id(const QString &key) const
{
    const QHash<QString, QString> &tb = table();
    const auto it = tb.constFind(key);
    if (it != tb.constEnd())
        return it.value();
    qWarning().noquote() << "[DeskMate][text] 未知文案 key：" << key;
    return key;
}

QString TextBridge::t(const QString &key)
{
    const QHash<QString, QString> &tb = table();
    const auto it = tb.constFind(key);
    if (it != tb.constEnd())
        return it.value();
    qWarning().noquote() << "[DeskMate][text] 未知文案 key：" << key;
    return key;
}

int TextBridge::entryCount()
{
    return table().size();
}

bool TextBridge::reload()
{
    {
        QMutexLocker lk(&g_mutex);
        g_table.clear();
        g_loaded = false;
    }
    loadTable();
    return !table().isEmpty();
}

} // namespace DeskMate
