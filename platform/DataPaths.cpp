#include "platform/DataPaths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QMutex>
#include <QMutexLocker>

#include <functional>
#include <thread>

namespace DeskMate {

namespace {
// 引导文件读写加锁：保存根可能被 GUI（设置页）改、被 worker（工具取路径）读。
// 递归锁：migrateLegacy 持锁内调 saveRoot()（再锁），非递归会死锁。
QMutex g_mutex(QMutex::Recursive);

// D-111：后台迁移完成信号（std 条件变量，不依赖 Qt 事件循环——
// SettingsStore::load 在启动早期调 waitMigration，此时事件循环还没跑）。
std::mutex g_migMutex;
std::condition_variable g_migCv;
std::atomic<bool> g_migDone{true};   // 无迁移在跑时视为已完成
std::atomic<int> g_lastMoved{0};     // 最近一次 migrateLegacy 搬动数

// 测试模式锚点（空=正常模式）。只由 main.cpp selfTest 分支设置。
QString g_testBootstrapDir;

// %LOCALAPPDATA%（缺失回落 home/AppData/Local），与 SettingsStore 旧口径一致。
QString localAppDataRoot()
{
    const QString env = qEnvironmentVariable("LOCALAPPDATA");
    if (!env.isEmpty())
        return QDir::fromNativeSeparators(env);
    return QDir::homePath() + QStringLiteral("/AppData/Local");
}

QString bootstrapFilePath()
{
    return DataPaths::bootstrapDir() + QStringLiteral("/data-root.json");
}

// 读引导文件里的 saveRoot（空=未配）。
QString readSaveRoot()
{
    QFile f(bootstrapFilePath());
    if (!f.open(QIODevice::ReadOnly))
        return QString();
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    return o.value(QStringLiteral("saveRoot")).toString().trimmed();
}
} // namespace

QString DataPaths::bootstrapDir()
{
    if (!g_testBootstrapDir.isEmpty())
        return g_testBootstrapDir;   // 测试模式：与用户真实引导隔离
    return localAppDataRoot() + QStringLiteral("/DeskMate");
}

void DataPaths::setTestMode(const QString &testBootstrapDir)
{
    g_testBootstrapDir = testBootstrapDir;
    QDir().mkpath(testBootstrapDir);
}

void DataPaths::enableSelfTestIsolation()
{
    // D-111 自测隔离：bootstrap 改指临时目录，E60/E61 的 setSaveRoot/relocate
    // 不碰用户真实引导文件。须在 initialize 之前。
    setTestMode(QDir::tempPath()
                + QStringLiteral("/DeskMate-selftest-%1").arg(QCoreApplication::applicationPid()));
}

QString DataPaths::saveRoot()
{
    QMutexLocker lk(&g_mutex);
    const QString configured = readSaveRoot();
    if (!configured.isEmpty())
        return QDir::fromNativeSeparators(configured);
    return bootstrapDir();   // 未配 → 默认锚点目录
}

void DataPaths::setSaveRoot(const QString &dir)
{
    QMutexLocker lk(&g_mutex);
    QString d = QDir::fromNativeSeparators(dir.trimmed());
    while (d.endsWith(QLatin1Char('/')))
        d.chop(1);   // 去尾斜杠归一，与 relocate 同口径
    QDir().mkpath(bootstrapDir());
    QJsonObject o;
    // 空=恢复默认：不写 saveRoot 键（读时回落 bootstrapDir）。
    if (!d.isEmpty() && QDir::cleanPath(d).compare(QDir::cleanPath(bootstrapDir()), Qt::CaseInsensitive) != 0)
        o.insert(QStringLiteral("saveRoot"), d);
    QSaveFile f(bootstrapFilePath());
    if (!f.open(QIODevice::WriteOnly))
        return;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
    f.commit();
}

int DataPaths::relocate(const QString &newRoot)
{
    QMutexLocker lk(&g_mutex);
    const QString oldRoot = saveRoot();   // 引导文件尚未改 → 仍是旧根
    QString nr = QDir::fromNativeSeparators(newRoot.trimmed());
    while (nr.endsWith(QLatin1Char('/')))
        nr.chop(1);   // 去尾斜杠归一
    // 同目录判定用 cleanPath（折叠 . / .. / 重复斜杠），大小写不敏感（Windows）。
    if (nr.isEmpty() || QDir::cleanPath(oldRoot).compare(QDir::cleanPath(nr), Qt::CaseInsensitive) == 0)
        return 0;
    QDir().mkpath(nr);
    int moved = 0;
    // ① 六个运行时文件（与 migrateLegacy 同新名口径）
    const QStringList files = {
        QStringLiteral("settings.json"), QStringLiteral("conversation.json"),
        QStringLiteral("todos.json"), QStringLiteral("intent-learn.json"),
        QStringLiteral("conn-state.json"), QStringLiteral("feishu-session.json"),
    };
    for (const QString &fn : files) {
        const QString src = oldRoot + QLatin1Char('/') + fn;
        const QString dst = nr + QLatin1Char('/') + fn;
        if (!QFile::exists(src))
            continue;
        if (QFile::exists(dst))
            continue;   // 新数据不覆盖，旧文件保留（避免丢新数据）
        if (QFile::copy(src, dst)) {
            QFile::remove(src);   // 用户拍板：迁移成功旧路径内容删掉
            ++moved;
        }
    }
    // ② logs/crash/images/cache/conversations 子目录整体搬（这些目录里全是我们自己的文件）。
    // conversations 含 sessions/ 子目录（多会话每会话一个文件），逐层递归搬。
    const std::function<void(const QString &, const QString &)> moveDir =
        [&moved, &moveDir](const QString &srcDir, const QString &dstDir) {
            QDir().mkpath(dstDir);
            const QFileInfoList entries = QDir(srcDir).entryInfoList(
                QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);
            for (const QFileInfo &fi : entries) {
                const QString s = fi.absoluteFilePath();
                const QString d = dstDir + QLatin1Char('/') + fi.fileName();
                if (fi.isDir()) {
                    moveDir(s, d);
                } else if (!QFile::exists(d) && QFile::copy(s, d)) {
                    QFile::remove(s);   // 迁移成功删旧
                    ++moved;
                }
            }
        };
    for (const QString &sub : {QStringLiteral("logs"), QStringLiteral("crash"), QStringLiteral("images"),
                               QStringLiteral("cache"), QStringLiteral("conversations")}) {
        const QString srcDir = oldRoot + QLatin1Char('/') + sub;
        if (!QDir(srcDir).exists())
            continue;
        moveDir(srcDir, nr + QLatin1Char('/') + sub);
    }
    return moved;
}

void DataPaths::migrateLegacyAsync()
{
    {
        std::lock_guard<std::mutex> lk(g_migMutex);
        if (!g_migDone.load())
            return;   // 已有迁移在跑
        g_migDone.store(false);
    }
    // detached：迁移只碰文件不碰 QObject；进程退出时 OS 兜底。
    // 完成经条件变量通知 waitMigration（不依赖 Qt 事件循环）。
    std::thread([]() {
        migrateLegacy();
        {
            std::lock_guard<std::mutex> lk(g_migMutex);
            g_migDone.store(true);
        }
        g_migCv.notify_all();
    }).detach();
}

void DataPaths::waitMigration()
{
    std::unique_lock<std::mutex> lk(g_migMutex);
    g_migCv.wait(lk, [] { return g_migDone.load(); });
}

int DataPaths::lastMigrationMoved()
{
    return g_lastMoved.load();
}

QString DataPaths::settingsFile()      { return saveRoot() + QStringLiteral("/settings.json"); }
QString DataPaths::conversationFile()  { return saveRoot() + QStringLiteral("/conversation.json"); }
QString DataPaths::todosFile()         { return saveRoot() + QStringLiteral("/todos.json"); }
QString DataPaths::intentLearnFile()   { return saveRoot() + QStringLiteral("/intent-learn.json"); }
QString DataPaths::connStateFile()     { return saveRoot() + QStringLiteral("/conn-state.json"); }
QString DataPaths::feishuSessionFile() { return saveRoot() + QStringLiteral("/feishu-session.json"); }
QString DataPaths::logsDir()           { return saveRoot() + QStringLiteral("/logs"); }
QString DataPaths::crashDir()          { return saveRoot() + QStringLiteral("/crash"); }
QString DataPaths::imagesDir()         { return saveRoot() + QStringLiteral("/images"); }
QString DataPaths::cacheDir()          { return saveRoot() + QStringLiteral("/cache"); }
QString DataPaths::conversationsDir()       { return saveRoot() + QStringLiteral("/conversations"); }
QString DataPaths::conversationsIndexFile() { return conversationsDir() + QStringLiteral("/index.json"); }
QString DataPaths::conversationSessionsDir(){ return conversationsDir() + QStringLiteral("/sessions"); }

QString DataPaths::defaultRuleDir()
{
    // 保存根同级 DeskMateRule（规则是用户放入的业务文件，默认同地盘但可单独改）。
    const QFileInfo fi(saveRoot());
    return fi.absoluteDir().absolutePath() + QStringLiteral("/DeskMateRule");
}

QString DataPaths::defaultUserFilesDir()
{
    // D-137：用户文件目录固定为保存根下「用户文件」，不随任何配置变化（唯一事实源）。
    return saveRoot() + QStringLiteral("/用户文件");
}

QString DataPaths::legacyDir()
{
    return QDir::homePath() + QStringLiteral("/.workbuddy");
}

int DataPaths::migrateLegacy()
{
    QMutexLocker lk(&g_mutex);
    const QString legacy = legacyDir();
    const QString root = saveRoot();

    // 一次性清理（先于幂等标记，已迁移过的机器也要修）：早期版本曾把整个
    // logs/crash 目录无差别搬过来，误带了 WorkBuddy 文件。判据：新根里
    // **非 DeskMate 前缀**的文件，若旧目录有**同名文件**（WorkBuddy 仍在
    // 使用它）→ 新根这份是误搬副本，删；旧目录无同名（是我们自己数据的
    // 留底副本）→ 保留待用户确认。本段自身幂等（删完即无命中）。
    for (const QString &sub : {QStringLiteral("logs"), QStringLiteral("crash")}) {
        const QString dstDir = root + QLatin1Char('/') + sub;
        const QString srcDir = legacy + QLatin1Char('/') + sub;
        if (!QDir(dstDir).exists())
            continue;
        const QStringList files = QDir(dstDir).entryList(QDir::Files);
        for (const QString &fn : files) {
            if (fn.startsWith(QLatin1String("DeskMate")))
                continue;   // 我们自己的文件保留
            if (fn.endsWith(QLatin1String(".migrated")))
                continue;   // 留底副本保留（用户确认后手动清）
            if (QFile::exists(srcDir + QLatin1Char('/') + fn))
                QFile::remove(dstDir + QLatin1Char('/') + fn);   // WorkBuddy 同名仍在用 → 误搬副本
        }
    }

    // 一次性清理旧版嵌套缓存：早期 QML 磁盘缓存走 Qt 默认路径，落在
    // bootstrapDir()/DeskMate/cache/qmlcache（嵌套同名目录）。D-111 已改经
    // QML_DISK_CACHE_PATH 落 saveRoot()/cache/，旧嵌套目录是可再生缓存，删。
    const QString nestedCache = bootstrapDir() + QStringLiteral("/DeskMate");
    if (QDir(nestedCache).exists())
        QDir(nestedCache).removeRecursively();

    // 清历史留底（用户拍板「迁移完成旧路径内容删掉」，不再留 .migrated）：
    // 早期版本搬完改名留底，这些副本现在一律清——旧目录六文件留底、新根顶层
    // 留底、logs/crash 里 DeskMate 前缀的多重 .migrated 副本。
    for (const QString &fn : {QStringLiteral("pet3d-state.json"), QStringLiteral("pet-conversation.json"),
                              QStringLiteral("pet-todos.json"), QStringLiteral("deskmate-intent-learn.json"),
                              QStringLiteral("pet-conn-state.json"), QStringLiteral("feishu-session.json")})
        QFile::remove(legacy + QLatin1Char('/') + fn + QStringLiteral(".migrated"));
    for (const QString &fn : {QStringLiteral("settings.json"), QStringLiteral("conversation.json"),
                              QStringLiteral("todos.json"), QStringLiteral("intent-learn.json"),
                              QStringLiteral("conn-state.json"), QStringLiteral("feishu-session.json")})
        QFile::remove(root + QLatin1Char('/') + fn + QStringLiteral(".migrated"));
    for (const QString &sub : {QStringLiteral("logs"), QStringLiteral("crash")}) {
        for (const QString &dir : {legacy + QLatin1Char('/') + sub, root + QLatin1Char('/') + sub}) {
            if (!QDir(dir).exists())
                continue;
            const QStringList entries = QDir(dir).entryList(QDir::Files);
            for (const QString &fn : entries)
                if (fn.startsWith(QLatin1String("DeskMate")) && fn.contains(QLatin1String(".migrated")))
                    QFile::remove(dir + QLatin1Char('/') + fn);
        }
    }

    // 幂等标记：引导目录放一个 .migrated 标记，搬过就不再搬（避免重复覆盖新数据）。
    const QString marker = bootstrapDir() + QStringLiteral("/.legacy-migrated");
    if (QFile::exists(marker)) {
        g_lastMoved.store(0);
        return 0;
    }
    if (!QDir(legacy).exists()) {
        // 无旧目录也写标记（本机从未有过旧数据，不必每次启动都查）。
        QDir().mkpath(bootstrapDir());
        QFile m(marker);
        if (m.open(QIODevice::WriteOnly)) { m.write("no-legacy"); m.close(); }
        g_lastMoved.store(0);
        return 0;
    }

    // 旧名 → 新名映射（全部运行时文件；凭据在凭据管理器不受影响）。
    struct Map { const char *oldName; QString newName; };
    const QList<Map> maps = {
        {"pet3d-state.json",            root + QStringLiteral("/settings.json")},
        {"pet-conversation.json",       root + QStringLiteral("/conversation.json")},
        {"pet-todos.json",              root + QStringLiteral("/todos.json")},
        {"deskmate-intent-learn.json",  root + QStringLiteral("/intent-learn.json")},
        {"pet-conn-state.json",         root + QStringLiteral("/conn-state.json")},
        {"feishu-session.json",         root + QStringLiteral("/feishu-session.json")},
    };

    QDir().mkpath(root);
    int moved = 0;
    for (const Map &m : maps) {
        const QString src = legacy + QLatin1Char('/') + QLatin1String(m.oldName);
        if (!QFile::exists(src))
            continue;
        // 目标已存在（新数据）则不覆盖，旧文件保留（避免丢新数据）。
        if (QFile::exists(m.newName))
            continue;
        // 复制成功后删除旧文件（用户拍板：迁移完成旧路径内容删掉，不留底）。
        if (QFile::copy(src, m.newName)) {
            QFile::remove(src);
            ++moved;
        }
    }

    // 日志/崩溃目录：**只搬 DeskMate 自己的文件**。
    // ~/.workbuddy/logs 与 WorkBuddy 共用——里面 main.log/renderer.log/mcp-*.log
    // 等是 WorkBuddy 的日志，绝不能搬（搬了等于把别人数据混进我们保存根，
    // 还会把别人正在写的日志改名）。只认 DeskMate 前缀（日志 DeskMate.log、
    // 崩溃 dump DeskMate-<版本>-<时间>.dmp/.txt）。
    for (const QString &sub : {QStringLiteral("logs"), QStringLiteral("crash")}) {
        const QString srcDir = legacy + QLatin1Char('/') + sub;
        if (!QDir(srcDir).exists())
            continue;
        const QString dstDir = root + QLatin1Char('/') + sub;
        QDir().mkpath(dstDir);
        const QStringList files = QDir(srcDir).entryList(QDir::Files);
        for (const QString &fn : files) {
            if (!fn.startsWith(QLatin1String("DeskMate")))
                continue;   // WorkBuddy 的文件不碰
            const QString s = srcDir + QLatin1Char('/') + fn;
            const QString d = dstDir + QLatin1Char('/') + fn;
            if (!QFile::exists(d) && QFile::copy(s, d))
                QFile::remove(s);   // 迁移成功删旧
        }
    }

    // 写幂等标记。
    QDir().mkpath(bootstrapDir());
    QFile m(marker);
    if (m.open(QIODevice::WriteOnly)) {
        m.write(QStringLiteral("migrated %1 files").arg(moved).toUtf8());
        m.close();
    }
    g_lastMoved.store(moved);
    return moved;
}

} // namespace DeskMate