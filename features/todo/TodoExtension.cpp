#include "TodoExtension.h"

#include <QMutexLocker>
#include "interfaces/TextCatalog.h"

#include "core/CapabilityBus.h"
#include "platform/DataPaths.h"   // D-111：运行时文件一律进保存根

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QJsonDocument>
#include <QUuid>

namespace DeskMate {

TodoExtension::TodoExtension(CapabilityBus *bus,
                             IScheduler *scheduler,
                             QObject *parent)
    : QObject(parent)
    , m_bus(bus)
    , m_scheduler(scheduler)
{
}

TodoExtension::~TodoExtension()
{
    // shutdown() 已由 ExtensionManager 在内核对象销毁前调用；此处指针已为空，安全
    setEnabled(false);
}

QString TodoExtension::storagePath()
{
    // 静态方法：保存根下 todos.json（D-111），不碰成员，无需锁。
    return DataPaths::todosFile();
}

FeatureManifest TodoExtension::manifest() const
{
    QMutexLocker lk(&m_mutex);   // D-110：worker 工具 vs GUI 待办页/定时器
    FeatureManifest m;
    m.id = QStringLiteral("todo");
    m.name = Text::Todo::kReminderTitle;
    m.version = QStringLiteral("0.1.0");
    m.apiVersion = 1;
    return m;
}

void TodoExtension::initialize()
{
    QMutexLocker lk(&m_mutex);   // D-110：worker 工具 vs GUI 待办页/定时器
    if (m_initialized)
        return;
    m_initialized = true;
    load();
}

void TodoExtension::setEnabled(bool enabled)
{
    QMutexLocker lk(&m_mutex);   // D-110：worker 工具 vs GUI 待办页/定时器
    if (m_enabled == enabled)
        return;
    m_enabled = enabled;

    if (enabled) {
        initialize();
        // 启动时立即补触发"已过期但未提醒"的待办（休眠/关机期间错过的提醒）
        const QDateTime now = QDateTime::currentDateTime();
        const QStringList overdue = [this]() {
            QStringList ids;
            for (auto it = m_todos.constBegin(); it != m_todos.constEnd(); ++it) {
                // ⚠ T-970：必须先判 isValid()。
                // 无效 QDateTime 在比较里等于"最小时间"，`dueAt <= now`
                // **永远为真** —— 无期限待办会在每次启动时被当成"已逾期"，
                // 立刻弹提醒。这是引入"无时间待办"时最容易踩的一脚：
                // 类型允许无效值，但比较运算不会替你把无效值挡掉。
                if (!it->dueAt.isValid())
                    continue;
                if (!it->reminded && it->dueAt <= QDateTime::currentDateTime())
                    ids << it.key();
            }
            return ids;
        }();
        for (const QString &id : overdue)
            onDue(id);
        scheduleAll();
    } else {
        cancelAll();
    }
}

void TodoExtension::shutdown()
{
    QMutexLocker lk(&m_mutex);   // D-110：worker 工具 vs GUI 待办页/定时器
    setEnabled(false);
    // 解除对内核/集成层对象的引用：此后本对象不再持有任何悬空指针
    m_bus = nullptr;
    m_scheduler = nullptr;
}

void TodoExtension::load()
{
    QMutexLocker lk(&m_mutex);   // D-110：worker 工具 vs GUI 待办页/定时器
    m_todos.clear();
    m_nextId = 1;

    QFile file(storagePath());
    if (!file.open(QIODevice::ReadOnly))
        return;   // 文件不存在：空列表，正常路径

    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isArray()) {
        qWarning("TodoExtension: 待办文件损坏，从空列表启动 (%s)", qPrintable(err.errorString()));
        return;
    }

    for (const QJsonValue &v : doc.array()) {
        const QJsonObject o = v.toObject();
        Todo t;
        t.id = o.value(QStringLiteral("id")).toString();
        t.title = o.value(QStringLiteral("title")).toString();
        t.dueAt = QDateTime::fromString(o.value(QStringLiteral("dueAt")).toString(), Qt::ISODate);
        t.reminded = o.value(QStringLiteral("reminded")).toBool(false);
        // T-970：**无时间的待办也要能读回来**。
        // 原来是 `if (t.id.isEmpty() || !t.dueAt.isValid()) continue;`——
        // 少了 dueAt 的条目会被静默丢弃。那正是"存进去立刻就消失"的形态：
        // 用户看着它出现在列表里，重启后不见了，且**没有任何提示**。
        // 现在 dueAt 无效是合法状态（无期限），只拦 id 缺失。
        if (t.id.isEmpty())
            continue;
        m_todos.insert(t.id, t);
        // 保持 id 单调递增，避免复用已删除条目的 id
        bool ok = false;
        const int n = t.id.toInt(&ok);
        if (ok && n >= m_nextId)
            m_nextId = n + 1;
    }
}

void TodoExtension::save()
{
    QMutexLocker lk(&m_mutex);   // D-110：worker 工具 vs GUI 待办页/定时器
    QJsonArray arr;
    for (auto it = m_todos.constBegin(); it != m_todos.constEnd(); ++it) {
        const Todo &t = it.value();
        QJsonObject o;
        o["id"] = t.id;
        o["title"] = t.title;
        o["dueAt"] = t.dueAt.toString(Qt::ISODate);
        o["reminded"] = t.reminded;
        arr.append(o);
    }

    QDir().mkpath(QFileInfo(storagePath()).absolutePath());
    QSaveFile file(storagePath());
    if (!file.open(QIODevice::WriteOnly)) {
        qWarning("TodoExtension: 待办文件写入失败（磁盘/权限）");
        return;
    }
    file.write(QJsonDocument(arr).toJson(QJsonDocument::Indented));
    if (!file.commit())
        qWarning("TodoExtension: 待办文件提交失败");
}

void TodoExtension::scheduleAll()
{
    QMutexLocker lk(&m_mutex);   // D-110：worker 工具 vs GUI 待办页/定时器
    if (!m_scheduler)
        return;
    cancelAll();

    const QDateTime now = QDateTime::currentDateTime();
    for (auto it = m_todos.begin(); it != m_todos.end(); ++it) {
        Todo &t = it.value();
        if (t.reminded)
            continue;
        // ⚠ T-970：无期限待办（dueAt 无效）不参与调度。
        // 不判这一行的话 `now.msecsTo(无效)` 会得到极大负值，
        // 经 qMax(0,·) 变 0 → 定时器立刻到期 → 启动就弹提醒。
        // 与上面 overdue 那段是同一个坑的两个入口，两处都要挡。
        if (!t.dueAt.isValid())
            continue;
        // 按绝对到期时刻计算剩余毫秒：休眠唤醒后仍按真实时间触发
        const qint64 ms = now.msecsTo(t.dueAt);
        const int timerId = m_scheduler->scheduleDelay([this, id = it.key()]() { onDue(id); },
                                                       static_cast<int>(qMax<qint64>(0, ms)));
        m_timerIds.insert(it.key(), timerId);
    }
}

void TodoExtension::cancelAll()
{
    QMutexLocker lk(&m_mutex);   // D-110：worker 工具 vs GUI 待办页/定时器
    if (!m_scheduler)
        return;
    for (const int timerId : m_timerIds)
        m_scheduler->cancel(timerId);
    m_timerIds.clear();
}

void TodoExtension::onDue(const QString &id)
{
    QMutexLocker lk(&m_mutex);   // D-110：worker 工具 vs GUI 待办页/定时器
    auto it = m_todos.find(id);
    if (it == m_todos.end())
        return;
    if (it->reminded)
        return;

    it->reminded = true;
    m_timerIds.remove(id);
    save();

    // 只弹**自家气泡**，不再发系统通知（T-281，用户 2026-12-14）。
    //
    // 改之前这里是两路并发：postReminder 弹自绘气泡，m_sink->notify 再发一条
    // Shell_NotifyIconW 的系统通知。用户截图里"很难看"的那个就是后者——它是
    // Windows 传统 balloon tip，样式由系统锁死（改不了字体/圆角/按钮），
    // 且因从未设置 AppUserModelID，标题只能显示 exe 名 "DeskMate.exe"。
    // 同一个到点事件弹两个东西，难看的那一个还盖在好看的那一个上面。
    //
    // 现在只留气泡：DeskMate本身就在桌面上，气泡贴着它出现，这条链路已经是"用户
    // 看得见的通知"，再叠一条系统通知属于同一件事说两遍（用户选方案 A）。
    // 「任务完成系统通知」是另一条语义（完成时触发，T-934 接通），见 complete()。
    if (m_bus)
        m_bus->postReminder(it->id, Text::Todo::kReminderTitle, it->title);
}

QString TodoExtension::add(const QString &title, const QDateTime &dueAt)
{
    QMutexLocker lk(&m_mutex);   // D-110：worker 工具 vs GUI 待办页/定时器
    // T-970：**允许没有时间的待办**。用户原话：
    //   「添加代办不一定需要时间限制，有时间就写时间，没有时间就不管它」。
    // 原来这里要求 dueAt.isValid()，没时间就直接返回空串 → 上层报
    // "时间没解析出来"，用户想记一件"没有截止时间的事"记不进去。
    //
    // 用 invalid QDateTime 表示"无期限"，**不编一个假时间**：
    //   · 编 max 时间：会进调度器，虽然几百年不触发，但列表里会显示
    //     "9999-12-31"，看起来像日期算错了；
    //   · 编 now+1h：那正是 T-925 被投诉的行为（"我说1分钟后，它显示一小时"）。
    // 无效值在下面的分支里自然跳过调度与到期判定，语义最干净。
    if (!m_enabled || title.trimmed().isEmpty())
        return QString();

    Todo t;
    t.id = QString::number(m_nextId++);
    t.title = title.trimmed();
    t.dueAt = dueAt;                 // 可能无效 = 无期限
    t.reminded = false;
    m_todos.insert(t.id, t);
    save();

    // 无时间待办：不参与到期/调度，只是列表里的一个条目。
    if (!dueAt.isValid())
        return t.id;

    // 已过期的时间直接视为立即到期
    if (dueAt <= QDateTime::currentDateTime()) {
        onDue(t.id);
    } else if (m_scheduler) {
        const qint64 ms = QDateTime::currentDateTime().msecsTo(dueAt);
        const int timerId = m_scheduler->scheduleDelay([this, id = t.id]() { onDue(id); },
                                                       static_cast<int>(qMax<qint64>(0, ms)));
        m_timerIds.insert(t.id, timerId);
    }
    return t.id;
}

bool TodoExtension::remove(const QString &id)
{
    QMutexLocker lk(&m_mutex);   // D-110：worker 工具 vs GUI 待办页/定时器
    auto it = m_todos.find(id);
    if (it == m_todos.end())
        return false;
    if (m_scheduler && m_timerIds.contains(id))
        m_scheduler->cancel(m_timerIds.value(id));
    m_timerIds.remove(id);
    m_todos.erase(it);
    save();
    if (m_bus)
        m_bus->clearReminder(id);
    return true;
}

bool TodoExtension::complete(const QString &id)
{
    QMutexLocker lk(&m_mutex);   // D-110：worker 工具 vs GUI 待办页/定时器
    // 与 remove 的区别只在语义与日志，不复制一份删除逻辑：
    // 复制的代价是将来"删除时还要做别的事"两处都要改，迟早漏一处。
    // T-934：完成时经总线发「任务完成」系统通知（用户拍板接通，D-78）。
    // 先取标题再 remove——remove 之后条目就没了。抑制规则在外壳侧
    // （开关关 → 静默），这里只管触发，不重复判断开关。
    QString title;
    auto it = m_todos.constFind(id);
    if (it != m_todos.constEnd())
        title = it->title;
    const bool ok = remove(id);
    if (ok) {
        qInfo("TodoExtension: 待办 %s 已标记完成", qPrintable(id));
        if (m_bus && !title.isEmpty())
            m_bus->notify(QStringLiteral("todo"), Text::Todo::kDoneTitle, title);
    }
    return ok;
}

QJsonArray TodoExtension::listJson() const
{
    QMutexLocker lk(&m_mutex);   // D-110：worker 工具 vs GUI 待办页/定时器
    QJsonArray arr;
    for (auto it = m_todos.constBegin(); it != m_todos.constEnd(); ++it) {
        const Todo &t = it.value();
        QJsonObject o;
        o["id"] = t.id;
        o["title"] = t.title;
        o["dueAt"] = t.dueAt.toString(Qt::ISODate);
        o["reminded"] = t.reminded;
        arr.append(o);
    }
    return arr;
}

int TodoExtension::count() const
{
    QMutexLocker lk(&m_mutex);   // D-110：worker 工具 vs GUI 待办页/定时器
    return m_todos.size();
}

} // namespace DeskMate
