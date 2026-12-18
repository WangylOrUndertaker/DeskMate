#include "Diagnostics.h"

#include "platform/DataPaths.h"   // D-111：日志/崩溃落保存根

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QStandardPaths>
#include <QThread>
#include <QDebug>

#include <windows.h>
#include <dbghelp.h>

namespace DeskMate {

// ---- 日志出口（T-217 自动化通道；T-948 默认滚动日志）----
// GUI 子系统双击运行无控制台，qInfo 不落盘就全丢、故障不可追溯。
// 两条通道：
//   · --log <file>：自动化（selftest/e2e）指定文件，每次覆盖。
//   · 默认：保存根/logs/DeskMate.log（D-111），超上限滚成 .1（只留一代），
//     会话头写版本+时间+PID。行格式保持 "[LEVEL] msg"——selftest.ps1 按它解析。
static QString g_logFilePath;
static QtMessageHandler g_prevMessageHandler = nullptr;
static const qint64 kMaxLogBytes = 2 * 1024 * 1024;   // 2MB 上限，滚一代

QString currentLogPath() { return g_logFilePath; }

static bool g_crashHandlerInstalled = false;
bool crashHandlerInstalled() { return g_crashHandlerInstalled; }

bool defaultLogDirReady()
{
    const QString dirPath = DataPaths::logsDir();   // D-111：保存根 logs/
    QDir dir(dirPath);
    return dir.exists() || dir.mkpath(QStringLiteral("."));
}

static const char *levelName(QtMsgType type)
{
    switch (type) {
    case QtDebugMsg:    return "DEBUG";
    case QtInfoMsg:     return "INFO";
    case QtWarningMsg:  return "WARN";
    case QtCriticalMsg: return "CRIT";
    case QtFatalMsg:    return "FATAL";
    }
    return "INFO";
}

static void fileLogHandler(QtMsgType type, const QMessageLogContext &ctx, const QString &msg)
{
    Q_UNUSED(ctx);
    static QMutex mutex;
    QMutexLocker locker(&mutex);
    QFile f(g_logFilePath);
    if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        // 默认通道带线程 ID（T-949 线程模型取证）；--log 通道保持旧格式
        //（selftest.ps1 的解析判据是 "E<n> … PASS"，前缀多字段不影响，但
        //  为稳妥自动化通道不加）。
        const QString line = g_logFilePath.contains(QStringLiteral("logs"))
            ? QStringLiteral("[%1][t%2] %3\n")
                  .arg(QLatin1String(levelName(type)))
                  .arg(reinterpret_cast<quintptr>(QThread::currentThreadId()))
                  .arg(msg)
            : QStringLiteral("[%1] %2\n").arg(QLatin1String(levelName(type)), msg);
        f.write(line.toUtf8());
        f.close();
    } else if (g_prevMessageHandler) {
        g_prevMessageHandler(type, ctx, msg);
    }
}

void initLogging(const QString &logFileArg)
{
    if (!logFileArg.isEmpty()) {
        g_logFilePath = logFileArg;
        QFile::remove(g_logFilePath);   // 每次运行覆盖，避免上次残留干扰断言
    } else {
        // 默认滚动日志（T-948）：双击即落盘，无需任何参数。D-111：保存根 logs/。
        const QString dirPath = DataPaths::logsDir();
        QDir dir(dirPath);
        if (!dir.exists() && !dir.mkpath(QStringLiteral(".")))
            return;   // 建不了目录就不装处理器，不影响主流程
        g_logFilePath = dirPath + QStringLiteral("/DeskMate.log");
        // 大小上限滚动：超限把当前文件滚成 .1（覆盖旧 .1，只留一代）。
        QFileInfo fi(g_logFilePath);
        if (fi.exists() && fi.size() > kMaxLogBytes) {
            QFile::remove(g_logFilePath + QStringLiteral(".1"));
            QFile::rename(g_logFilePath, g_logFilePath + QStringLiteral(".1"));
        }
        // 会话头：版本+时间+PID（崩溃取证时能对应到版本，架构标准「崩溃可取证」）。
        QFile f(g_logFilePath);
        if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
            f.write(QStringLiteral("==== DeskMate %1 session %2 pid %3 ====\n")
                        .arg(QCoreApplication::applicationVersion(),
                             QDateTime::currentDateTime().toString(Qt::ISODate))
                        .arg(QCoreApplication::applicationPid())
                        .toUtf8());
            f.close();
        }
    }
    g_prevMessageHandler = qInstallMessageHandler(fileLogHandler);
}

// ---- 崩溃取证（T-948）----
// 未处理异常 → minidump 落保存根/crash/（D-111），文件名带版本+时间。
// 同时把日志尾部路径写进 dump 旁的 .txt，排障时两份材料一起拿。
static LONG WINAPI crashFilter(EXCEPTION_POINTERS *ep)
{
    const QString dirPath = DataPaths::crashDir();   // D-111：保存根 crash/
    QDir().mkpath(dirPath);
    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const QString dumpPath = dirPath + QStringLiteral("/DeskMate-%1-%2.dmp")
                                 .arg(QCoreApplication::applicationVersion(), stamp);
    HANDLE hFile = CreateFileW(reinterpret_cast<LPCWSTR>(dumpPath.utf16()),
                               GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                               FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile != INVALID_HANDLE_VALUE) {
        MINIDUMP_EXCEPTION_INFORMATION mei;
        mei.ThreadId = GetCurrentThreadId();
        mei.ExceptionPointers = ep;
        mei.ClientPointers = FALSE;
        MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), hFile,
                          MiniDumpNormal, &mei, nullptr, nullptr);
        CloseHandle(hFile);
        // 旁注：告诉排障者日志在哪（dump 需要符号才能读，日志是人话）。
        QFile note(dumpPath + QStringLiteral(".txt"));
        if (note.open(QIODevice::WriteOnly | QIODevice::Text)) {
            note.write(QStringLiteral("crash at %1\nlog: %2\n")
                           .arg(QDateTime::currentDateTime().toString(Qt::ISODate),
                                currentLogPath())
                           .toUtf8());
            note.close();
        }
    }
    return EXCEPTION_EXECUTE_HANDLER;   // 交给系统结束进程（dump 已落盘）
}

void installCrashHandler()
{
    SetUnhandledExceptionFilter(crashFilter);
    g_crashHandlerInstalled = true;
}

} // namespace DeskMate
