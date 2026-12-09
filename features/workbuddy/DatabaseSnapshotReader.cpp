#include "DatabaseSnapshotReader.h"

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QJsonObject>
#include <QFileInfo>

namespace LingChong {

// 快照读取使用的命名连接（不与主程序数据库冲突）
static constexpr const char *kConnectionName = "lingchong_snapshot";

DatabaseSnapshotReader::DatabaseSnapshotReader(QObject *parent)
    : QObject(parent)
{
}

void DatabaseSnapshotReader::setDatabasePath(const QString &path)
{
    m_dbPath = path;
}

bool DatabaseSnapshotReader::readOnce(QJsonArray *outTasks)
{
    if (outTasks)
        *outTasks = QJsonArray();

    // 【约束 1】文件不存在时直接返回，绝不触发 SQLite 建库行为
    if (m_dbPath.isEmpty() || !QFileInfo::exists(m_dbPath))
        return false;

    // 【约束 2/3】URI + 只读 + immutable，从连接字符串层面杜绝写入
    // Windows 路径需转为正斜杠才能符合 URI 规范
    QString nativePath = m_dbPath;
    nativePath.replace(QLatin1Char('\\'), QLatin1Char('/'));
    const QString uri = QStringLiteral("file:%1?mode=ro&immutable=1").arg(nativePath);

    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"),
                                                QString::fromLatin1(kConnectionName));
    if (!db.isValid())
        return false;

    // setConnectOptions 携带 QSQLITE_OPEN_URI 标志，使 setDatabaseName 解析 URI
    db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_URI"));
    db.setDatabaseName(uri);

    if (!db.open()) {
        QSqlDatabase::removeDatabase(kConnectionName);
        return false;
    }

    QJsonArray tasks;
    {
        QSqlQuery query(db);
        query.prepare(QStringLiteral(
            "SELECT id, name, detail, eta, status, percent FROM task_snapshot"));
        if (!query.exec()) {
            db.close();
            QSqlDatabase::removeDatabase(kConnectionName);
            return false;
        }

        while (query.next()) {
            QJsonObject task;
            task.insert(QStringLiteral("id"), query.value(0).toString());
            task.insert(QStringLiteral("name"), query.value(1).toString());
            task.insert(QStringLiteral("detail"), query.value(2).toString());
            task.insert(QStringLiteral("eta"), query.value(3).toString());
            task.insert(QStringLiteral("status"), query.value(4).toString());
            task.insert(QStringLiteral("percent"), query.value(5).toInt());
            tasks.append(task);
        }
    }   // query 在此销毁，满足 removeDatabase 的前提

    db.close();
    QSqlDatabase::removeDatabase(kConnectionName);

    // 数据为空视为不可用，与 ProgressFileReader 行为一致（不触发 UI 更新）
    if (tasks.isEmpty())
        return false;

    if (outTasks)
        *outTasks = tasks;

    emit snapshotRead(tasks);
    return true;
}

} // namespace LingChong
