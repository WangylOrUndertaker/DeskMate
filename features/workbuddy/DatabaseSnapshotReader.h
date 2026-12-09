#ifndef DATABASESNAPSHOTREADER_H
#define DATABASESNAPSHOTREADER_H

#include <QObject>
#include <QJsonArray>

namespace SpiritPet {

// 只读数据库快照读取器（测试指南“数据同步”C2；需求单 5.2 + 交接单关键经验）。
//
// 【必须遵守的约束】
// 1. 全程只读：连接时必须携带 mode=ro&immutable=1，禁止任何写入操作。
// 2. URI 方式打开：必须使用 QSqlDatabase::addDatabase("QSQLITE", "snap") 加
//    setConnectOptions() 传 URI，而不是把文件路径直接塞进 setDatabaseName。
// 3. 严禁 setDatabaseName(文件路径) 后再调用 open()：SQLite 在路径不存在时会
//    创建空库文件，导致“数据库被替换”事故。
// 4. 项目 CMake 已禁止链接 QSQLITE 驱动以外的东西，因此此读取器仅做兜底，
//    正式通道为 ProgressFileReader。
//
// 目标表结构（WorkBuddy 主程序数据库，由主程序负责维护）：
//   CREATE TABLE task_snapshot (
//     id TEXT PRIMARY KEY, name TEXT, detail TEXT, eta TEXT,
//     status TEXT, percent INTEGER, updated_at INTEGER
//   );
class DatabaseSnapshotReader : public QObject
{
    Q_OBJECT
public:
    explicit DatabaseSnapshotReader(QObject *publicParent = nullptr);

    // 设置数据库文件路径（只在启动时读取一次）
    void setDatabasePath(const QString &path);
    QString databasePath() const { return m_dbPath; }

    // 执行一次快照读取；返回 false 表示数据库不可用或结构不匹配
    bool readOnce(QJsonArray *outTasks);

signals:
    void snapshotRead(const QJsonArray &tasks);

private:
    QString m_dbPath;
};

} // namespace SpiritPet

#endif // DATABASESNAPSHOTREADER_H
