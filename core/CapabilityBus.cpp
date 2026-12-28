#include "CapabilityBus.h"
#include "interfaces/TextCatalog.h"

#include <QRegularExpression>
#include <QMutexLocker>
#include <QMetaObject>
#include <QCoreApplication>

namespace DeskMate {

CapabilityBus::CapabilityBus(QObject *parent)
    : QObject(parent)
{
    // D-110：工具执行 worker 线程。对象本身留在 GUI 线程（信号/注册表归它管），
    // 但 invokeToolAsync 把 handler 经 QueuedConnection 投到 m_toolWorker 执行。
    // 线程在构造时启动、析构时 join——生命周期与 bus 绑定，不留悬挂回调。
    m_toolWorker.setObjectName(QStringLiteral("DeskMate-ToolWorker"));
    // worker 上下文对象归属 worker 线程：作 QueuedConnection 上下文把任务真投到 worker。
    // 不设 parent（跨线程 parent 非法）；析构时先 join worker 再 delete。
    m_workerCtx = new QObject();
    m_workerCtx->moveToThread(&m_toolWorker);
    m_toolWorker.start();
}

CapabilityBus::~CapabilityBus()
{
    // 先停 worker：quit 退出其事件循环，wait 等它跑完手头这一条工具。
    // 必须在析构 m_tools 之前——否则 worker 可能正拿着 handler 副本访问已销毁对象。
    // 网络工具最长 25s，wait 给足余量；真卡死也不无限等（30s 后强制 terminate 兜底）。
    m_toolWorker.quit();
    if (!m_toolWorker.wait(30000)) {
        m_toolWorker.terminate();
        m_toolWorker.wait(3000);
    }
    delete m_workerCtx;   // worker 已停，安全删除（无 parent，手动释放）
    m_workerCtx = nullptr;
}

CapabilityBus::TaskSourceHandle CapabilityBus::registerTaskSource(
    const QString &sourceId, std::function<QList<TaskInfo>()> provider)
{
    {
        QMutexLocker lk(&m_mutex);   // D-110：GUI 注册 vs worker 读取（list_tasks）
        // 重复注册则覆盖
        for (auto &entry : m_taskSources) {
            if (entry.sourceId == sourceId) {
                entry.provider = std::move(provider);
                return TaskSourceHandle{sourceId};
            }
        }
        m_taskSources.append(TaskSourceEntry{sourceId, std::move(provider)});
    }
    emit tasksChanged();
    return TaskSourceHandle{sourceId};
}

void CapabilityBus::unregisterTaskSource(const QString &sourceId)
{
    {
        QMutexLocker lk(&m_mutex);
        for (int i = 0; i < m_taskSources.size(); ++i) {
            if (m_taskSources[i].sourceId == sourceId) {
                m_taskSources.removeAt(i);
                break;
            }
        }
    }
    emit tasksChanged();
}

QList<TaskInfo> CapabilityBus::allTasks() const
{
    // D-110：先拷 provider 列表再逐个调用——provider 内部可能回调 bus（emitTasksChanged），
    // 持锁调用会死锁（QMutex 默认非递归）。拷贝在锁内，调用在锁外。
    QList<std::function<QList<TaskInfo>()>> providers;
    {
        QMutexLocker lk(&m_mutex);
        for (const auto &entry : m_taskSources)
            if (entry.provider)
                providers.append(entry.provider);
    }
    QList<TaskInfo> result;
    for (const auto &p : providers)
        result.append(p());
    return result;
}

bool CapabilityBus::hasTaskSources() const
{
    QMutexLocker lk(&m_mutex);
    return !m_taskSources.isEmpty();
}

void CapabilityBus::notify(const QString &extensionId,
                           const QString &title, const QString &body)
{
    emit notificationPosted(extensionId, title, body);
}

void CapabilityBus::postReminder(const QString &id, const QString &title, const QString &body)
{
    emit reminderPosted(id, title, body);
}

void CapabilityBus::clearReminder(const QString &id)
{
    emit reminderCleared(id);
}

void CapabilityBus::emitTasksChanged()
{
    emit tasksChanged();
}

// ---- tools 扩展点（D-92 / T-975）----

void CapabilityBus::registerTool(const ToolSpec &spec)
{
    {
        QMutexLocker lk(&m_mutex);   // D-110
        bool replaced = false;
        for (int i = 0; i < m_tools.size(); ++i) {
            if (m_tools[i].name == spec.name) {
                m_tools[i] = spec;   // 重复 name 覆盖（与 task-source 同语义）
                replaced = true;
                break;
            }
        }
        if (!replaced)
            m_tools.append(spec);
    }
    emit toolsChanged();
}

void CapabilityBus::unregisterTool(const QString &name)
{
    {
        QMutexLocker lk(&m_mutex);
        for (int i = 0; i < m_tools.size(); ++i) {
            if (m_tools[i].name == name) {
                m_tools.removeAt(i);
                break;
            }
        }
    }
    emit toolsChanged();
}

QList<CapabilityBus::ToolSpec> CapabilityBus::tools() const
{
    QMutexLocker lk(&m_mutex);
    return m_tools;   // 返回副本：调用方（GUI/worker）各自持有，不共享迭代器
}

const CapabilityBus::ToolSpec *CapabilityBus::findTool(const QString &name) const
{
    // ⚠ 返回裸指针，调用方不得跨线程长期持有（注册表可能被 GUI 改）。
    // 现有调用方都在 GUI 线程同步用完即弃；worker 路径走 invokeToolAsync 内部拷贝。
    QMutexLocker lk(&m_mutex);
    for (const ToolSpec &t : m_tools) {
        if (t.name == name)
            return &t;
    }
    return nullptr;
}

QJsonObject CapabilityBus::invokeTool(const QString &name, const QJsonObject &args) const
{
    // D-110：拷出 handler 再调用——不持锁执行（handler 可能回调 bus，持锁会死锁）。
    std::function<QJsonObject(const QJsonObject &)> handler;
    {
        QMutexLocker lk(&m_mutex);
        for (const ToolSpec &t : m_tools) {
            if (t.name == name) {
                handler = t.handler;
                break;
            }
        }
    }
    if (!handler) {
        QJsonObject err;
        err.insert(QStringLiteral("ok"), false);
        err.insert(QStringLiteral("error"), Text::Cmd::kUnknownTool.arg(name));
        return err;
    }
    return handler(args);
}

void CapabilityBus::invokeToolAsync(const QString &name, const QJsonObject &args,
                                    std::function<void(const QJsonObject &result)> callback)
{
    // D-110：把「拷 handler + 执行」投到 worker 线程，结果经 QueuedConnection 回调用方线程。
    //
    // 为什么用 QMetaObject::invokeMethod + 上下文对象而不是裸 QtConcurrent::run：
    //   ① 回调必须回到**调用方所在线程**（GUI）才能安全碰 m_toolContext/发信号——
    //      QueuedConnection 以 this（bus，GUI 线程）为上下文自动投递到 GUI；
    //   ② worker 是 bus 自己的 QThread，析构时先 join，回调不会打到已销毁对象。
    //
    // handler 拷贝在投递前（GUI 线程）完成：worker 拿到的是独立副本，
    // 即使 GUI 随后 unregisterTool 也不影响正在执行的这一条。
    std::function<QJsonObject(const QJsonObject &)> handler;
    {
        QMutexLocker lk(&m_mutex);
        for (const ToolSpec &t : m_tools) {
            if (t.name == name) {
                handler = t.handler;
                break;
            }
        }
    }

    // 未知工具：不必进 worker，直接在调用方线程给结果（与同步入口同语义）。
    if (!handler) {
        QJsonObject err;
        err.insert(QStringLiteral("ok"), false);
        err.insert(QStringLiteral("error"), Text::Cmd::kUnknownTool.arg(name));
        if (callback)
            callback(err);
        return;
    }

    // 在 worker 线程执行 handler；完成后把结果投回 bus 所在线程（GUI）调 callback。
    // 上下文用 m_workerCtx（归属 worker 线程）——QThread 对象本身在 GUI 线程，
    // 拿它当上下文会投错线程。回调用 this（bus，GUI 线程）作上下文自动投回 GUI。
    QMetaObject::invokeMethod(m_workerCtx, [this, handler, args, callback]() {
        const QJsonObject result = handler(args);
        if (callback) {
            QMetaObject::invokeMethod(this, [callback, result]() {
                callback(result);
            }, Qt::QueuedConnection);
        }
    }, Qt::QueuedConnection);
}

Qt::HANDLE CapabilityBus::toolWorkerThreadId() const
{
    return m_toolWorker.currentThreadId();
}

QVariantList CapabilityBus::localToolList() const
{
    QVariantList list;
    const QList<ToolSpec> snapshot = tools();   // D-110：锁内拷副本，锁外构建
    for (const ToolSpec &t : snapshot) {
        if (!t.localCallable)
            continue;
        QVariantMap item;
        item.insert(QStringLiteral("name"), t.name);
        item.insert(QStringLiteral("title"), t.title);
        item.insert(QStringLiteral("description"), t.description);
        item.insert(QStringLiteral("usage"), t.slashUsage);
        // D-100：功能页分类 id（与功能页归位同一事实源）
        item.insert(QStringLiteral("category"), t.category);
        // D-95 Ph3：参数占位提示（从 params 派生，菜单/chip 同源）。
        QString hint;
        for (const QJsonValue &pv : t.params) {
            const QJsonObject p = pv.toObject();
            const QString kind = p.value(QStringLiteral("kind")).toString();
            if (kind == QLatin1String("path"))
                hint = QStringLiteral("粘贴或输入文件/目录路径");
            else if (kind == QLatin1String("file"))
                hint = QStringLiteral("输入文件名或路径，如 报告.txt");
            else if (kind == QLatin1String("nl"))
                hint = QStringLiteral("输入内容，如「明天九点 交周报」");
            if (!hint.isEmpty())
                break;
        }
        item.insert(QStringLiteral("paramHint"), hint);
        // D-95：示例话术（examples 派生，菜单卡片用，G-SRC 同源）。
        item.insert(QStringLiteral("example"), t.examples.isEmpty() ? QString() : t.examples.first());
        list.append(item);
    }
    return list;
}

// ---- D-93：通用智能匹配 ----

QString CapabilityBus::resolveCommand(const QString &word) const
{
    const QString w = word.trimmed();
    if (w.isEmpty())
        return QString();
    const QList<ToolSpec> snapshot = tools();   // D-110：锁内拷副本
    // ① title 精确 → ② name 精确 → ③ aliases 精确。只匹配 localCallable。
    for (const ToolSpec &t : snapshot)
        if (t.localCallable && t.title == w)
            return t.name;
    for (const ToolSpec &t : snapshot)
        if (t.localCallable && t.name == w)
            return t.name;
    for (const ToolSpec &t : snapshot)
        if (t.localCallable && t.aliases.contains(w))
            return t.name;
    return QString();
}

QJsonObject CapabilityBus::extractArgs(const ToolSpec &spec, const QString &argStr) const
{
    // 路径 token 正则：盘符路径 / UNC / 引号包裹（支持含空格）。
    // 仅对 kind=path / kind=file 的参数生效；nl 文本里的盘符串不会被误当参数（kind 区分）。
    static const QRegularExpression pathRe(
        QStringLiteral("\"[^\"]+\"|'[^\']+'|(?:[A-Za-z]:[\\\\/]|\\\\\\\\)[^\\s\"<>|]+"));
    // kind=file（T-1037 / D-142）：write_file 等文件能力接受「纯文件名 / 相对路径 / 绝对路径」，
    // 与只认绝对路径的 kind=path（read_file/list_dir）区分。盘符/UNC/引号未命中时，在剩余文本里
    // 找**第一个**像文件名/相对路径的 token（含 / 或 \ 的路径，或「主名.扩展名」且扩展名以字母开头
    // ——排除 1.2 这类小数被误当文件名），把它摘掉作 path，前后剩余文本原样留给 content。
    // 找不到→path 空，handler 如实报错；普通词（「把这段总结」）不满足条件，不会被误当文件名。
    static const QRegularExpression fileTokenRe(
        QStringLiteral("^[^/\\\\\\s:*?\"<>|]+\\.[A-Za-z][A-Za-z0-9]{0,11}$"));

    QJsonObject args;
    QString remaining = argStr.trimmed();

    for (const QJsonValue &pv : spec.params) {
        const QJsonObject p = pv.toObject();
        const QString name = p.value(QStringLiteral("name")).toString();
        const QString kind = p.value(QStringLiteral("kind")).toString();
        if (name.isEmpty())
            continue;
        if (kind == QLatin1String("host")) {
            // T-1017：显式域名只在句首才算（「wiki.example.com 客户配置」）；
            // 无域名 → 空，handler 自动选已配令牌站点，剩余整句归 query。
            static const QRegularExpression hostRe(
                QStringLiteral("^(?:https?://)?[a-z0-9][a-z0-9-]*(?:\\.[a-z0-9][a-z0-9-]*)+(?::[0-9]+)?/?"),
                QRegularExpression::CaseInsensitiveOption);
            const QRegularExpressionMatch m = hostRe.match(remaining);
            if (m.hasMatch()) {
                args.insert(name, m.captured(0));
                remaining.remove(m.capturedStart(0), m.capturedLength(0));
                remaining = remaining.trimmed();
            } else {
                args.insert(name, QString());
            }
        } else if (kind == QLatin1String("path") || kind == QLatin1String("file")) {
            const QRegularExpressionMatch m = pathRe.match(remaining);
            if (m.hasMatch()) {
                QString path = m.captured(0);
                // 去引号包裹
                if ((path.startsWith('"') && path.endsWith('"'))
                    || (path.startsWith('\'') && path.endsWith('\'')))
                    path = path.mid(1, path.length() - 2);
                args.insert(name, path);
                // 从剩余文本里移除已提取的路径，剩下的是问句
                remaining.remove(m.capturedStart(0), m.capturedLength(0));
                remaining = remaining.trimmed();
            } else if (kind == QLatin1String("file")) {
                // T-1037（D-142）：裸文件名 / 相对路径（write_file 支持，kind=path 的
                // read_file/list_dir 仍只认绝对路径）。任意位置找第一个像文件名的 token：
                // 扫空白分隔的 token（首 token 可能是「把这段总结」这类句子），命中条件：
                // 含路径分隔符，或主名.扩展名（扩展名以字母开头）。摘掉该 token，剩余文本
                // 原样保留给后续 nl 参数（content），前后顺序不变。
                QString picked;
                int pickedStart = -1;
                int pickedLen = 0;
                int pos = 0;
                while (pos <= remaining.size()) {
                    while (pos < remaining.size() && remaining.at(pos).isSpace())
                        ++pos;
                    if (pos >= remaining.size())
                        break;
                    int end = pos;
                    while (end < remaining.size() && !remaining.at(end).isSpace())
                        ++end;
                    QString tok = remaining.mid(pos, end - pos);
                    if ((tok.startsWith('"') && tok.endsWith('"') && tok.size() >= 2)
                        || (tok.startsWith('\'') && tok.endsWith('\'') && tok.size() >= 2))
                        tok = tok.mid(1, tok.size() - 2);
                    if (!tok.isEmpty()
                        && (tok.contains(QLatin1Char('/')) || tok.contains(QLatin1Char('\\'))
                            || fileTokenRe.match(tok).hasMatch())) {
                        picked = tok;
                        pickedStart = pos;
                        pickedLen = end - pos;
                        break;
                    }
                    pos = end;
                }
                if (pickedStart >= 0) {
                    args.insert(name, picked);
                    remaining.remove(pickedStart, pickedLen);
                    remaining = remaining.trimmed();
                } else {
                    args.insert(name, QString());   // 没提取到→空，handler 如实报错
                }
            } else {
                args.insert(name, QString());   // 没提取到→空，handler 如实报错
            }
        } else {
            args.insert(name, remaining);
            remaining.clear();
        }
    }

    QJsonObject out;
    out.insert(QStringLiteral("args"), args);
    out.insert(QStringLiteral("leftover"), remaining.trimmed());
    return out;
}

} // namespace DeskMate
