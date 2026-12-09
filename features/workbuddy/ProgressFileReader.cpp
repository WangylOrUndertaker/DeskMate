#include "ProgressFileReader.h"

#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDebug>

namespace LingChong {

// 文件不存在时的轮询间隔（等待 WorkBuddy 主程序写入第一份数据）
static constexpr int kPollIntervalMs = 2000;

ProgressFileReader::ProgressFileReader(QObject *parent)
    : QObject(parent)
{
    m_watcher = new QFileSystemWatcher(this);
    connect(m_watcher, &QFileSystemWatcher::fileChanged,
            this, &ProgressFileReader::onFileChanged);

    m_pollTimer.setInterval(kPollIntervalMs);
    connect(&m_pollTimer, &QTimer::timeout, this, &ProgressFileReader::onFileChanged);
}

void ProgressFileReader::setFilePath(const QString &path)
{
    if (m_filePath == path)
        return;

    if (!m_filePath.isEmpty())
        m_watcher->removePath(m_filePath);

    m_filePath = path;
}

QString ProgressFileReader::filePath() const
{
    return m_filePath;
}

void ProgressFileReader::start()
{
    if (m_filePath.isEmpty())
        return;

    // 立即尝试一次加载，之后监听 + 轮询双保险
    onFileChanged();

    m_watcher->addPath(m_filePath);
    m_pollTimer.start();
}

void ProgressFileReader::stop()
{
    m_pollTimer.stop();
    if (!m_filePath.isEmpty())
        m_watcher->removePath(m_filePath);
}

void ProgressFileReader::onFileChanged()
{
    // 文件被编辑器“原子替换”时会触发 remove 事件，需要重新 addPath
    if (!m_watcher->files().contains(m_filePath) && QFileInfo::exists(m_filePath))
        m_watcher->addPath(m_filePath);

    load();
}

bool ProgressFileReader::load()
{
    QFile file(m_filePath);
    if (!file.exists()) {
        // 文件尚未生成：保持上一次数据，不发出空信号（避免闪烁）
        return false;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        return false;     // 写入过程中读到半截文件，等下一次轮询
    }

    QJsonParseError error;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject())
        return false;     // 解析失败：保持上一次数据

    const QJsonArray tasks = doc.object().value(QLatin1String("tasks")).toArray();
    if (tasks == m_lastTasks)
        return false;     // 内容未变化，不重复通知

    m_lastTasks = tasks;
    emit tasksUpdated(tasks);
    return true;
}

} // namespace LingChong
