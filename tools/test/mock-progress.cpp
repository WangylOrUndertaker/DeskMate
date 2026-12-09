// mock-progress：模拟 WorkBuddy 主程序写入进度文件（测试指南“编译启动”D 节）。
// 用法：
//   mock-progress.exe "任务名" 百分比 [running|completed|error|waiting]
//   mock-progress.exe --clear        清空进度（模拟全部完成）
// 进度文件路径与主程序约定一致：~/.workbuddy/desk-pet-progress.json
#include <QCoreApplication>
#include <QFile>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QDateTime>
#include <QDebug>

static QString progressFilePath()
{
    return QDir::homePath() + QStringLiteral("/.workbuddy/desk-pet-progress.json");
}

static bool writeProgress(const QJsonArray &tasks)
{
    const QString path = progressFilePath();
    QDir().mkpath(QFileInfo(path).absolutePath());

    QJsonObject root;
    root.insert(QStringLiteral("updatedAt"), QDateTime::currentMSecsSinceEpoch());
    root.insert(QStringLiteral("tasks"), tasks);

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        qWarning() << "无法写入进度文件:" << path << file.errorString();
        return false;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return file.commit();
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);

    const QStringList args = app.arguments();
    if (args.size() >= 2 && args.at(1) == QStringLiteral("--clear")) {
        writeProgress(QJsonArray());
        qInfo() << "已清空进度";
        return 0;
    }

    if (args.size() < 3) {
        qInfo() << "用法: mock-progress <任务名> <百分比> [running|completed|error|waiting]";
        qInfo() << "      mock-progress --clear";
        return 1;
    }

    const QString name = args.at(1);
    bool ok = false;
    const int percent = args.at(2).toInt(&ok);
    if (!ok) {
        qWarning() << "百分比必须是数字";
        return 1;
    }

    QString status = QStringLiteral("running");
    if (args.size() >= 4)
        status = args.at(3);

    QJsonObject task;
    task.insert(QStringLiteral("id"), QStringLiteral("mock-1"));
    task.insert(QStringLiteral("name"), name);
    task.insert(QStringLiteral("detail"), QStringLiteral("模拟任务进行中"));
    task.insert(QStringLiteral("eta"), QStringLiteral("约 1 分钟"));
    task.insert(QStringLiteral("status"), status);
    task.insert(QStringLiteral("percent"), percent);

    QJsonArray tasks;
    tasks.append(task);

    if (writeProgress(tasks)) {
        qInfo() << "已写入进度:" << name << percent << "%" << status;
        return 0;
    }
    return 1;
}
