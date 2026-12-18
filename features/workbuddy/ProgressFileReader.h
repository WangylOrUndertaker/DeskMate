#ifndef PROGRESSFILEREADER_H
#define PROGRESSFILEREADER_H

#include <QObject>
#include <QTimer>
#include <QJsonArray>

class QFileSystemWatcher;

namespace DeskMate {

// 手动上报进度读取器（测试指南“数据同步”C1；需求单 5.1）。
// 读取 WorkBuddy 主程序写的 ~/.workbuddy/desk-pet-progress.json（D-111 跨产品豁免：
// 这是读外部产品的输出，非 DeskMate 自身存储；DeskMate 运行时文件一律进保存根）。结构示例：
// {
//   "updatedAt": 1733700000000,
//   "tasks": [
//     { "id": "t1", "name": "生成 PPT", "detail": "第 3/10 页", "eta": "约 2 分钟",
//       "status": "running", "percent": 30 }
//   ]
// }
// status 取值：running / completed / error / waiting
class ProgressFileReader : public QObject
{
    Q_OBJECT
public:
    explicit ProgressFileReader(QObject *parent = nullptr);

    void setFilePath(const QString &path);
    QString filePath() const;

    // 启动/停止文件监听 + 轮询兜底
    void start();
    void stop();

    // 最近一次读取到的原始任务数组（供上层解析为 TaskInfo）
    QJsonArray lastTasks() const { return m_lastTasks; }

signals:
    // 文件内容变化（解析成功才会发出）
    void tasksUpdated(const QJsonArray &tasks);

private slots:
    void onFileChanged();

private:
    bool load();

    QString m_filePath;
    QTimer m_pollTimer;                 // 轮询兜底（QFileSystemWatcher 在部分场景会漏事件）
    QFileSystemWatcher *m_watcher = nullptr;
    QJsonArray m_lastTasks;
};

} // namespace DeskMate

#endif // PROGRESSFILEREADER_H
