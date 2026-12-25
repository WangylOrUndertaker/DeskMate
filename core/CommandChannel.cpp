// 本地命令通道（E2E 测试支撑 / 排障）。T-937 从 AppCore 抽离（架构 P1-2）：
// 命令协议本质是测试/排障基建，变更不应震动内核生命周期与装配。
// CommandChannel 是 AppCore 的友元，直接访问其扩展指针（保持原分发逻辑不变）。
#include "CommandChannel.h"
#include "interfaces/TextCatalog.h"
#include "AppCore.h"

#include "SettingsStore.h"
#include "CapabilityBus.h"
#include "AppShell.h"
#include "platform/SingleInstanceGuard.h"

#include <QLocalSocket>
#include <QPointer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QDateTime>
#include <QFile>
#include <QUuid>
#include "platform/DataPaths.h"   // T-1011：握手 token 落 saveRoot（B14 收口）

#include "features/workbuddy/WorkBuddyLinkExtension.h"
#include "features/todo/TodoExtension.h"
#include "features/webread/WebReadExtension.h"   // D-101 令牌命令
#include "integration/TodoIntent.h"
#include "features/conversation/ConversationExtension.h"
#include "features/feishu/FeishuExtension.h"
#include "features/manual/FeatureManual.h"
#include "integration/FeishuConnector.h"
#include "integration/ICredentialStore.h"

namespace DeskMate {

CommandChannel::CommandChannel(AppCore *core, QObject *parent)
    : QObject(parent), m_core(core)
{
    registerCommands();
}

// T-1011：握手 token——saveRoot 下仅当前用户可读（Windows 用户目录默认 ACL）。
// 生产写命令须 `auth <token>` 先行握手；selftest 启动信任免 token。
QString CommandChannel::readToken() const
{
    const QString path = DataPaths::saveRoot() + QStringLiteral("/.cmd-token");
    QFile f(path);
    if (f.open(QIODevice::ReadOnly)) {
        const QString t = QString::fromUtf8(f.readAll()).trimmed();
        if (!t.isEmpty())
            return t;
    }
    const QString t = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        f.write(t.toUtf8());
    }
    return t;
}

bool CommandChannel::authorized(const QString &cmd, const QString &arg, QLocalSocket *client)
{
    if (m_trusted)
        return true;   // selftest 启动信任
    if (cmd == QLatin1String("auth")) {
        const bool ok = (arg == readToken());
        if (ok && client) {
            m_authed.insert(client);
            connect(client, &QObject::destroyed, this, [this, client]() { m_authed.remove(client); });
        }
        QJsonObject reply;
        reply["ok"] = ok;
        reply["cmd"] = QStringLiteral("auth");
        if (!ok) reply["error"] = QStringLiteral("握手口令不符");
        m_core->replyTo(reply, client);
        return false;   // auth 已自行回执
    }
    auto it = m_specs.constFind(cmd);
    if (it == m_specs.constEnd())
        return true;    // 未知命令交 dispatch 回错误
    if (it->readonly || m_authed.contains(client))
        return true;    // 只读诊断默认开放；已握手连接放行写命令
    QJsonObject reply;
    reply["ok"] = false;
    reply["cmd"] = cmd;
    reply["error"] = QStringLiteral("写命令需先握手：auth <token>（token 在 saveRoot/.cmd-token）");
    m_core->replyTo(reply, client);
    return false;
}

QHash<QString, bool> CommandChannel::commandSpecs() const
{
    QHash<QString, bool> out;
    for (auto it = m_specs.constBegin(); it != m_specs.constEnd(); ++it)
        out.insert(it.key(), it->readonly);
    return out;
}

void CommandChannel::handleCommand(const QString &line, QLocalSocket *client)
{
    const QString cmd = line.section(' ', 0, 0).trimmed().toLower();
    const QString arg = line.section(' ', 1).trimmed();
    if (cmd.isEmpty()) { dispatch(QStringLiteral("activate"), arg, client); return; }
    if (!authorized(cmd, arg, client)) return;
    dispatch(cmd, arg, client);
}

void CommandChannel::dispatch(const QString &cmd, const QString &arg, QLocalSocket *client)
{
    auto it = m_specs.constFind(cmd);
    if (it != m_specs.constEnd()) { it->handler(arg, client); return; }
    QJsonObject reply;
    reply["ok"] = false;
    reply["cmd"] = cmd;
    reply["error"] = Text::Cmd::kUnknownCmd;
    m_core->replyTo(reply, client);
}

void CommandChannel::registerCommands()
{
    auto reg = [this](const char *name, bool ro, std::function<void(const QString &, QLocalSocket *)> h) {
        m_specs.insert(QString::fromLatin1(name), CommandSpec{ro, std::move(h)});
    };
    // T-1011：握手命令（readonly，生产默认开放；写命令须先 auth 成功）
    reg("auth", true, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("auth");
        reply["ok"] = (arg == readToken());
        m_core->replyTo(reply, client);
    });
    reg("tool-list", true, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("tool-list");
        reply["ok"] = true;
        QJsonArray arr;
        if (m_core->m_bus) {
            for (const CapabilityBus::ToolSpec &t : m_core->m_bus->tools()) {
                QJsonObject o;
                o["name"] = t.name;
                o["title"] = t.title;
                o["localCallable"] = t.localCallable;
                o["directResult"] = t.directResult;
                // D-100：功能页分类 id（与 FeatureManual 归位同一事实源；B9 门禁强制）
                o["category"] = t.category;
                arr.append(o);
            }
        }
        reply["tools"] = arr;
        m_core->replyTo(reply, client);
        return;
    });
    reg("tool-run", false, [this](const QString &arg, QLocalSocket *client) {
        const int bar = arg.indexOf(QLatin1Char('|'));
        const QString name = (bar >= 0 ? arg.left(bar) : arg).trimmed();
        const QString argsStr = bar >= 0 ? arg.mid(bar + 1).trimmed() : QString();
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("tool-run");
        if (!m_core->m_bus) {
            reply["ok"] = false;
            reply["error"] = Text::Cmd::kBusNotReady;
            m_core->replyTo(reply, client);
            return;
        }
        QJsonObject args;
        if (!argsStr.isEmpty()) {
            const QJsonDocument doc = QJsonDocument::fromJson(argsStr.toUtf8());
            if (doc.isObject())
                args = doc.object();
        }
        // D-110：真实 socket 路径（外部 IPC）改异步——工具投 worker 执行，结果回 GUI
        // 再写回 socket，GUI 不被网络工具钉死。进程内测试路径（client==nullptr，
        // handleCommandForTest 需立即拿结果）保持同步：测试在 GUI 线程跑属预期，
        // 且 selftest 直调 handler 不经此命令的异步分支。
        if (client) {
            QPointer<QLocalSocket> guard(client);   // socket 可能先断开销毁，防悬空
            AppCore *core = m_core;
            m_core->m_bus->invokeToolAsync(name, args,
                [core, guard, reply](const QJsonObject &result) mutable {
                    if (!guard)
                        return;   // 客户端已断开，无需写回
                    reply["ok"] = result.value(QStringLiteral("ok")).toBool();
                    reply["result"] = result.value(QStringLiteral("result")).toString();
                    if (result.contains(QStringLiteral("error")))
                        reply["error"] = result.value(QStringLiteral("error")).toString();
                    core->replyTo(reply, guard.data());
                });
            return;
        }
        const QJsonObject result = m_core->m_bus->invokeTool(name, args);
        reply["ok"] = result.value(QStringLiteral("ok")).toBool();
        reply["result"] = result.value(QStringLiteral("result")).toString();
        if (result.contains(QStringLiteral("error")))
            reply["error"] = result.value(QStringLiteral("error")).toString();
        m_core->replyTo(reply, client);
        return;
    });
    reg("status", true, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = QStringLiteral("status");
        // T-288：外壳是唯一业务宿主，status 由它回答。
        // 外壳未注入（app 层还没走到 setShell）时**不报 status 字段**：
        // 原来这里有个 else if (m_engine) 兜底，宠物删掉后兜底不存在了。
        // 宁可少一个字段，也不要编一份"看起来正常"的空状态——
        // 读这份 JSON 的脚本会因为字段缺失立刻发现时序问题。
        if (m_core->m_shell) {
            reply["status"] = m_core->m_shell->statusJson();
            // 提醒横幅的实际几何单独一段：它不是"状态"，是**布局结果**，
            // 只有提醒可见时才有意义。混进 status 会让 status 的字段
            // 随有无提醒而变形，读的人要处理两种形状。
            if (m_core->m_shell->reminderVisible())
                reply["reminderLayout"] = m_core->m_shell->reminderLayoutJson();
        } else {
            reply["ok"] = false;
            reply["error"] = Text::Cmd::kShellNotReady;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("settings-item-rect", true, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("settings-item-rect");
        if (m_core->m_shell)
            reply = m_core->m_shell->settingsItemRect(arg.trimmed());
        else {
            reply["ok"] = false;
            reply["error"] = Text::Cmd::kShellNotReady;
        }
        reply["cmd"] = QStringLiteral("settings-item-rect");
        m_core->replyTo(reply, client);
        return;
    });
    reg("settings-nav", true, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("settings-nav");
        if (m_core->m_shell) {
            reply["ok"] = m_core->m_shell->settingsNavForTest(arg.trimmed());
        } else {
            reply["ok"] = false;
            reply["error"] = Text::Cmd::kShellNotReady;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("settings-ux-state", true, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = QStringLiteral("settings-ux-state");
        if (m_core->m_shell)
            reply["ux"] = m_core->m_shell->settingsUxStateJson();
        else {
            reply["ok"] = false;
            reply["error"] = Text::Cmd::kShellNotReady;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("scroll-state", true, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = QStringLiteral("scroll-state");
        if (m_core->m_shell)
            reply["scroll"] = m_core->m_shell->scrollStateJson();
        else {
            reply["ok"] = false;
            reply["error"] = Text::Cmd::kShellNotReady;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("scroll-to", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("scroll-to");
        const double y = arg.toDouble();
        reply["ok"] = m_core->m_shell ? m_core->m_shell->scrollToForTest(y) : false;
        m_core->replyTo(reply, client);
        return;
    });
    reg("chat-input", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("chat-input");
        reply["ok"] = m_core->m_shell ? m_core->m_shell->setChatInputForTest(arg) : false;
        m_core->replyTo(reply, client);
        return;
    });
    reg("skill-scroll", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("skill-scroll");
        const double y = arg.toDouble();
        reply["ok"] = m_core->m_shell ? m_core->m_shell->skillScrollToForTest(y) : false;
        m_core->replyTo(reply, client);
        return;
    });
    reg("skill-menu-state", true, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = QStringLiteral("skill-menu-state");
        if (m_core->m_shell)
            reply["menu"] = m_core->m_shell->skillMenuStateJson();
        else {
            reply["ok"] = false;
            reply["error"] = Text::Cmd::kShellNotReady;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("pick-skill", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("pick-skill");
        reply["ok"] = m_core->m_shell ? m_core->m_shell->pickSkillForTest(arg.toInt()) : false;
        m_core->replyTo(reply, client);
        return;
    });
    reg("chip-state", true, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = QStringLiteral("chip-state");
        if (m_core->m_shell)
            reply["chip"] = m_core->m_shell->chipStateJson();
        else {
            reply["ok"] = false;
            reply["error"] = Text::Cmd::kShellNotReady;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("quit", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = QStringLiteral("quit");
        m_core->replyTo(reply, client);
        emit m_core->quitRequested();
        return;
    });
    reg("open-todo", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["ok"] = m_core->m_shell != nullptr;
        reply["cmd"] = QStringLiteral("open-todo");
        m_core->replyTo(reply, client);
        if (m_core->m_shell)
            m_core->m_shell->openTodo();
        return;
    });
    reg("open-settings", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["ok"] = m_core->m_shell != nullptr;
        reply["cmd"] = QStringLiteral("open-settings");
        m_core->replyTo(reply, client);
        if (m_core->m_shell)
            m_core->m_shell->openSettings();
        return;
    });
    reg("open-features", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["ok"] = m_core->m_manual != nullptr;
        reply["cmd"] = QStringLiteral("open-features");
        // 把分类与条目数一并返回：截图脚本与自测都要在不打开窗口的情况下
        // 核对"手册里到底有什么"，否则只能靠人眼看截图。
        if (m_core->m_manual) {
            // D-100：分类与条目数必须走**实例**方法（categoriesForUi/totalEntryCount）——
            // 静态版只有飞书是动态的，工具注册表派生的条目全漏，页签数字与页面实际
            // 条数对不上。实例版与 QML 渲染同一份口径（entriesOf 同源）。
            const QVariantList uiCats = m_core->m_manual->categoriesForUi();
            QJsonArray cats;
            for (const QVariant &v : uiCats) {
                const QVariantMap m = v.toMap();
                QJsonObject o;
                o["id"] = m.value(QStringLiteral("id")).toString();
                o["title"] = m.value(QStringLiteral("title")).toString();
                o["count"] = m.value(QStringLiteral("count")).toInt();
                cats.append(o);
            }
            reply["categories"] = cats;
            reply["totalEntries"] = m_core->m_manual->totalEntryCount();
            // T-288：arg（指定分类）在主窗形态下**没有实现**。
            //
            // 原先它走 `emit openFeaturesRequested(category)` → app/main.cpp 里
            // 那个独立的 FeatureManual 窗口按分类打开。宠物删掉后那个窗口没了，
            // FeaturesPage.qml 也不接受分类参数（只有一页滚动列表）。
            // 这里如实回一个 applied=false，而不是默默忽略：
            // 默默忽略的话，截图脚本传 --category feishu 会拿到 ok=true、
            // 拍出一张"默认分类"的图，然后被当成"飞书办公页长这样"。
            if (!arg.isEmpty()) {
                reply["requestedCategory"] = arg;
                reply["categoryApplied"] = false;
            }
            if (m_core->m_shell)
                m_core->m_shell->openFeatures();
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("open-chat", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["ok"] = m_core->m_shell != nullptr || m_core->m_conversation != nullptr;
        reply["cmd"] = QStringLiteral("open-chat");
        if (m_core->m_shell) {
            // 「打开对话」= 切到对话页（对话页本身就是主窗的一页，
            // 不需要再开一个独立面板）。仍然转调一次 conversation->openPanel()：
            // 那是页面内"聚焦输入框"的动作，且 panelRequestCount 是
            // 「QML→C++ 调用链是否通畅」的诊断计数器，探针靠它判活。
            m_core->m_shell->openChat();
            if (m_core->m_conversation) {
                m_core->m_conversation->openPanel();
                reply["panelRequestCount"] = m_core->m_conversation->panelRequestCount();
            }
            reply["page"] = m_core->m_shell->currentPage();
        } else if (m_core->m_conversation) {
            // 外壳没就绪但对话扩展在：仍然转调，便于定位是"外壳没接上"
            // 还是"对话扩展没起来"——两种情况都会让 ok=true 但页面不动。
            m_core->m_conversation->openPanel();
            reply["panelRequestCount"] = m_core->m_conversation->panelRequestCount();
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("cred-probe", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = QStringLiteral("cred-probe");
        if (!m_core->m_credentialProbe) {
            reply["probe"] = QStringLiteral("unavailable");
        } else {
            const auto v = m_core->m_credentialProbe(arg);
            reply["exists"] = v.has_value();
            reply["length"] = v ? v->size() : 0;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("todo-add", false, [this](const QString &arg, QLocalSocket *client) {
        // 参数格式：<标题> | <时间>，用 " | " 分隔以免标题含空格产生歧义
        const int sep = arg.lastIndexOf(QStringLiteral("|"));
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("todo-add");
        if (sep < 0 || !m_core->m_todo) {
            reply["ok"] = false;
            reply["error"] = m_core->m_todo ? Text::Cmd::kTodoFmt
                                    : Text::Cmd::kTodoDisabled;
        } else {
            const QString title = arg.left(sep).trimmed();
            const QString when = arg.mid(sep + 1).trimmed();
            QDateTime due;
            if (when.startsWith(QLatin1String("+")))
                due = QDateTime::currentDateTime().addMSecs(when.mid(1).toLongLong());
            else
                due = QDateTime::fromString(when, Qt::ISODate);
            const QString id = m_core->m_todo->add(title, due);
            reply["ok"] = !id.isEmpty();
            if (id.isEmpty())
                reply["error"] = Text::Cmd::kTodoInvalid;
            else
                reply["id"] = id;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("todo-list", true, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = QStringLiteral("todo-list");
        reply["todos"] = m_core->m_todo ? m_core->m_todo->listJson() : QJsonArray();
        m_core->replyTo(reply, client);
        return;
    });
    reg("todo-remove", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("todo-remove");
        reply["ok"] = true;
        reply["removed"] = m_core->m_todo ? m_core->m_todo->remove(arg) : false;
        m_core->replyTo(reply, client);
        return;
    });
    reg("todo-add-text", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("todo-add-text");
        const QString err = m_core->m_shell
                                ? m_core->m_shell->addTodoFromText(arg)
                                : Text::Cmd::kShellNotReady;
        // 空串 = 建成；非空 = 给用户看的提示（与 QML 里 inputHint 同一份文案）
        reply["ok"] = err.isEmpty();
        reply["error"] = err;
        m_core->replyTo(reply, client);
        return;
    });
    reg("conv-status", true, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = QStringLiteral("conv-status");
        if (m_core->m_conversation) {
            reply["present"] = true;
            reply["panelRequestCount"] = m_core->m_conversation->panelRequestCount();
            reply["configured"] = m_core->m_conversation->configured();
            reply["baseUrl"] = m_core->m_conversation->apiBaseUrl();
            reply["model"] = m_core->m_conversation->apiModel();
            reply["apiKeySet"] = m_core->m_conversation->apiKeySet();
            reply["busy"] = m_core->m_conversation->busy();
            reply["streamingText"] = m_core->m_conversation->streamingText();
            reply["lastError"] = m_core->m_conversation->lastError();
            reply["messageCount"] = m_core->m_conversation->messagesJson().size();
            // D-92：免费通道已删，usingDefault/customEnabled 字段随之删除。
            reply["customReady"] = m_core->m_conversation->customReady();
        } else {
            reply["present"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("web-state", true, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = QStringLiteral("web-state");
        QJsonObject w;
        if (m_core->m_settings) {
            // D-109：去白名单/限额，保留全网开关。报开关状态+搜索服务地址+Key有无。
            w["openNet"] = m_core->m_settings->webOpenNet();
            w["searchEndpoint"] = m_core->m_settings->webSearchEndpoint();
            const auto key = m_core->m_credentialStore
                ? m_core->m_credentialStore->get(QStringLiteral("web.searchKey"))
                : std::nullopt;
            w["searchKeySet"] = key.has_value() && !key->isEmpty();
            // T-997 / D-114：站点令牌元数据（规范 host 键 → 鉴权方式/用途/协议/模板有无；
            // 绝不回传令牌本体）。供自动化验证核对「带协议网址配令牌后能否用纯 host 命中」。
            QJsonObject hosts;
            const QVariantMap th = m_core->m_settings->webTokenHosts();
            for (auto it = th.constBegin(); it != th.constEnd(); ++it) {
                const QString h = it.key();
                QJsonObject one;
                one["scheme"] = it.value().toString();
                one["access"] = m_core->m_settings->webTokenAccess(h);
                one["siteScheme"] = m_core->m_settings->webSiteScheme(h);
                one["apiTemplateSet"] = !m_core->m_settings->webApiTemplate(h).isEmpty();
                one["searchTemplateSet"] = !m_core->m_settings->webSearchTemplate(h).isEmpty();
                hosts.insert(h, one);
            }
            w["tokenHosts"] = hosts;
            // T-998 / D-115：站点模板来自规则目录的规则文档；报该文档的诊断态（路径/错误/站点数）。
            w["siteTemplateDoc"] = QJsonObject::fromVariantMap(m_core->m_settings->siteTemplateDocState());
        }
        reply["web"] = w;
        m_core->replyTo(reply, client);
        return;
    });
    reg("web-search-key-set", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("web-search-key-set");
        if (!m_core->m_credentialStore) {
            reply["ok"] = false;
            reply["error"] = QStringLiteral("凭据存储未就绪");
            m_core->replyTo(reply, client);
            return;
        }
        const QString key = arg.trimmed();
        if (key.isEmpty())
            m_core->m_credentialStore->remove(QStringLiteral("web.searchKey"));
        else
            m_core->m_credentialStore->set(QStringLiteral("web.searchKey"), key);
        reply["ok"] = true;
        m_core->replyTo(reply, client);
        return;
    });
    reg("web-search-endpoint-set", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("web-search-endpoint-set");
        if (!m_core->m_settings) {
            reply["ok"] = false;
            reply["error"] = QStringLiteral("设置未就绪");
            m_core->replyTo(reply, client);
            return;
        }
        m_core->m_settings->setWebSearchEndpoint(arg.trimmed());
        reply["ok"] = true;
        m_core->replyTo(reply, client);
        return;
    });
    reg("web-token-set", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("web-token-set");
        const QStringList parts = arg.split(QLatin1Char('|'));
        if (parts.size() < 3 || !m_core->m_webRead) {
            reply["ok"] = false;
            reply["error"] = QStringLiteral("格式：web-token-set <host>|<scheme>|<secret>（需 webRead 就绪）");
            m_core->replyTo(reply, client);
            return;
        }
        m_core->m_webRead->saveWebToken(parts[0], parts[1], parts.mid(2).join(QLatin1Char('|')));
        reply["ok"] = true;
        m_core->replyTo(reply, client);
        return;
    });
    reg("web-token-remove", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("web-token-remove");
        if (m_core->m_webRead) {
            m_core->m_webRead->removeWebToken(arg.trimmed());
            reply["ok"] = true;
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("path-state", true, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = QStringLiteral("path-state");
        QJsonObject p;
        if (m_core->m_settings) {
            p["saveDir"] = m_core->m_settings->saveDir();
            p["ruleDir"] = m_core->m_settings->ruleDir();
            p["defaultSaveDir"] = SettingsStore::defaultSaveDir();
            p["defaultRuleDir"] = SettingsStore::defaultRuleDir();
        }
        reply["paths"] = p;
        m_core->replyTo(reply, client);
        return;
    });
    reg("path-config", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("path-config");
        if (!m_core->m_settings) {
            reply["ok"] = false;
            reply["error"] = QStringLiteral("设置未就绪");
            m_core->replyTo(reply, client);
            return;
        }
        const QStringList parts = arg.split(QLatin1Char('|'));
        if (parts.size() < 2) {
            reply["ok"] = false;
            reply["error"] = QStringLiteral("格式：path-config <saveDir>|<ruleDir>（空=恢复默认）");
            m_core->replyTo(reply, client);
            return;
        }
        m_core->m_settings->setSaveDir(parts[0].trimmed());
        m_core->m_settings->setRuleDir(parts[1].trimmed());
        reply["ok"] = true;
        m_core->replyTo(reply, client);
        return;
    });
    reg("web-open-net", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("web-open-net");
        if (!m_core->m_settings) {
            reply["ok"] = false;
            reply["error"] = QStringLiteral("设置未就绪");
            m_core->replyTo(reply, client);
            return;
        }
        m_core->m_settings->setWebOpenNet(arg.trimmed() == QLatin1String("1"));
        reply["ok"] = true;
        m_core->replyTo(reply, client);
        return;
    });
    reg("conv-send", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("conv-send");
        reply["ok"] = m_core->m_conversation ? m_core->m_conversation->sendMessage(arg) : false;
        m_core->replyTo(reply, client);
        return;
    });
    reg("conv-send-images", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("conv-send-images");
        QStringList imgs;
        if (m_core->m_conversation) {
            const int sep = arg.indexOf(QLatin1Char('|'));
            const QString text = sep < 0 ? arg : arg.left(sep);
            const QString paths = sep < 0 ? QString() : arg.mid(sep + 1);
            for (const QString &p : paths.split(QLatin1Char(',')))
                if (!p.trimmed().isEmpty())
                    imgs.append(p.trimmed());
            reply["ok"] = m_core->m_conversation->sendMessageWithImages(text, imgs);
            reply["imageCount"] = imgs.size();
            reply["lastError"] = m_core->m_conversation->lastError();
            reply["supportsImages"] = m_core->m_conversation->supportsImages();
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("conv-supports-images", true, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("conv-supports-images");
        reply["ok"] = m_core->m_conversation != nullptr;
        reply["supportsImages"] = m_core->m_conversation ? m_core->m_conversation->supportsImages() : false;
        m_core->replyTo(reply, client);
        return;
    });
    reg("conv-check-model", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("conv-check-model");
        reply["ok"] = m_core->m_conversation != nullptr;
        if (m_core->m_conversation)
            m_core->m_conversation->checkModelConnection();
        m_core->replyTo(reply, client);
        return;
    });
    reg("conn-check-state", true, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("conn-check-state");
        reply["ok"] = m_core->m_conversation != nullptr;
        if (m_core->m_conversation) {
            reply["checking"] = m_core->m_conversation->connChecking();
            reply["lastOkAt"] = m_core->m_conversation->lastModelOkAt();
            reply["failReason"] = m_core->m_conversation->lastModelFailReason();
            reply["text"] = m_core->m_conversation->connCheckText();
            reply["toolCallsSupported"] = m_core->m_conversation->toolCallsSupported();   // T-1033（D-138）
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("conv-set-api", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("conv-set-api");
        if (m_core->m_conversation) {
            const QStringList parts = arg.split(QLatin1Char('|'));
            const QString url = parts.value(0).trimmed();
            const QString model = parts.value(1).trimmed();
            const QString key = parts.value(2).trimmed();
            m_core->m_conversation->saveApiConfig(url, model, key);
            reply["ok"] = true;
            reply["customReady"] = m_core->m_conversation->customReady();
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("conv-save", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("conv-save");
        if (m_core->m_conversation) {
            m_core->m_conversation->saveApiConfig(m_core->m_conversation->apiBaseUrl(), m_core->m_conversation->apiModel(), "");
            reply["ok"] = true;
            reply["customReady"] = m_core->m_conversation->customReady();
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("feishu-status", true, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["ok"] = m_core->m_feishu != nullptr;
        reply["cmd"] = QStringLiteral("feishu-status");
        if (m_core->m_feishu && m_core->m_feishuConnector) {
            reply["present"] = true;
            reply["state"] = static_cast<int>(m_core->m_feishuConnector->state());
            reply["stateText"] = m_core->m_feishu->stateText();
            reply["backend"] = m_core->m_feishuConnector->backendId();
            reply["backendName"] = m_core->m_feishuConnector->backendDisplayName();
            reply["backendAvailable"] = m_core->m_feishuConnector->backendAvailable();
            reply["lastError"] = m_core->m_feishu->lastError();   // 扩展会优先返回授权失败原因
            reply["appId"] = m_core->m_feishu->appId();
            reply["appCredentialsReady"] = m_core->m_feishu->appCredentialsReady();
            reply["authorizedUser"] = m_core->m_feishu->authorizedUser();
            reply["authorizing"] = m_core->m_feishu->isAuthorizing();
            QJsonArray caps;
            for (const QVariant &v : m_core->m_feishu->capabilityList()) {
                const QVariantMap m = v.toMap();
                QJsonObject o;
                o["id"] = m.value(QStringLiteral("id")).toString();
                o["name"] = m.value(QStringLiteral("name")).toString();
                o["scopes"] = m.value(QStringLiteral("scopes")).toString();
                caps.append(o);
            }
            reply["capabilities"] = caps;
        } else {
            reply["present"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("feishu-cred-selftest", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("feishu-cred-selftest");
        const int n = qBound(1, arg.trimmed().toInt(), 200000);
        // 构造含多字节字符的值，顺便验证"按字符切块后字节数仍不超限"
        QString value;
        while (value.size() < n)
            value += QStringLiteral("u-测试ABC0123456789");
        value = value.left(n);

        reply["requestedChars"] = n;
        reply["utf8Bytes"] = value.toUtf8().size();

        const bool wrote = m_core->m_credentialStore->set(QStringLiteral("_credSelfTest"), value);
        reply["writeOk"] = wrote;
        reply["writeErrno"] = static_cast<double>(m_core->m_credentialStore->lastError());

        if (wrote) {
            const auto back = m_core->m_credentialStore->get(QStringLiteral("_credSelfTest"));
            reply["readOk"] = back.has_value();
            reply["roundTripEqual"] = back.has_value() && *back == value;
            reply["readChars"] = back.has_value() ? back->size() : 0;
            m_core->m_credentialStore->remove(QStringLiteral("_credSelfTest"));
            const auto gone = m_core->m_credentialStore->get(QStringLiteral("_credSelfTest"));
            reply["cleanupOk"] = !gone.has_value();
        }
        reply["ok"] = wrote && reply.value("roundTripEqual").toBool()
                      && reply.value("cleanupOk").toBool();
        m_core->replyTo(reply, client);
        return;
    });
    reg("feishu-auth-snapshot-selftest", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("feishu-auth-snapshot-selftest");
        if (m_core->m_feishu) {
            // 先记下真实状态，结束时原样写回
            const QString realSnapshot = m_core->m_feishu->exportAuthState();
            reply["hadRealAuth"] = !realSnapshot.isEmpty();

            // 造一份假授权（含超长 token，顺带覆盖分片路径）
            QString fakeAccess;
            while (fakeAccess.size() < 3000)
                fakeAccess += QStringLiteral("u-fake-test-0123456789");
            fakeAccess = fakeAccess.left(3000);
            const QString fakeRefresh = QStringLiteral("ur-fake-refresh-token");

            QJsonObject fake;
            fake.insert(QStringLiteral("a"), fakeAccess);
            fake.insert(QStringLiteral("r"), fakeRefresh);
            fake.insert(QStringLiteral("s"), QStringLiteral("contact:user.base:readonly"));
            fake.insert(QStringLiteral("ae"), QStringLiteral("9999999999"));
            fake.insert(QStringLiteral("re"), QStringLiteral("9999999999"));
            const QString fakeJson =
                QString::fromUtf8(QJsonDocument(fake).toJson(QJsonDocument::Compact));

            reply["importFakeOk"] = m_core->m_feishu->importAuthState(fakeJson);
            const QString snap = m_core->m_feishu->exportAuthState();
            reply["snapshotLen"] = snap.size();

            // 关键一段：清空后必须真的读不到，否则"还原"什么也没证明
            m_core->m_feishu->disconnectFeishu();
            reply["afterClearEmpty"] = m_core->m_feishu->exportAuthState().isEmpty();

            // 还原，逐字段比对（不只比长度——长度相同、内容不同也算失败）
            const bool restored = m_core->m_feishu->importAuthState(snap);
            const QString backJson = m_core->m_feishu->exportAuthState();
            const QJsonObject back = QJsonDocument::fromJson(backJson.toUtf8()).object();
            reply["restoreOk"] = restored;
            reply["accessTokenRoundTrip"] =
                back.value(QStringLiteral("a")).toString() == fakeAccess;
            reply["refreshTokenRoundTrip"] =
                back.value(QStringLiteral("r")).toString() == fakeRefresh;
            reply["scopeRoundTrip"] =
                back.value(QStringLiteral("s")).toString()
                == QLatin1String("contact:user.base:readonly");

            // 现场还原：有真实授权就写回，本来没有就清干净（别留下测试用的假 token）
            if (realSnapshot.isEmpty()) {
                m_core->m_feishu->disconnectFeishu();
                reply["cleanupOk"] = m_core->m_feishu->exportAuthState().isEmpty();
            } else {
                reply["cleanupOk"] = m_core->m_feishu->importAuthState(realSnapshot)
                                     && m_core->m_feishu->exportAuthState() == realSnapshot;
            }

            reply["ok"] = reply.value("importFakeOk").toBool()
                          && reply.value("afterClearEmpty").toBool()
                          && reply.value("restoreOk").toBool()
                          && reply.value("accessTokenRoundTrip").toBool()
                          && reply.value("refreshTokenRoundTrip").toBool()
                          && reply.value("scopeRoundTrip").toBool();
        } else {
            reply["ok"] = false;
            reply["error"] = "飞书扩展未注册";
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("feishu-inject-auth", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("feishu-inject-auth");
        if (!m_core->m_feishu) {
            reply["ok"] = false;
            reply["error"] = "飞书扩展未注册";
            m_core->replyTo(reply, client);
            return;
        }
        if (arg.trimmed() == QLatin1String("clear")) {
            m_core->m_feishu->disconnectFeishu();
            reply["ok"] = m_core->m_feishu->exportAuthState().isEmpty();
            reply["cleared"] = true;
        } else {
            // 3000 字符：同时覆盖"超 2560 上限必须分片"这条路径
            QString fakeAccess;
            while (fakeAccess.size() < 3000)
                fakeAccess += QStringLiteral("u-injected-fake-0123456789");
            QJsonObject fake;
            fake.insert(QStringLiteral("a"), fakeAccess.left(3000));
            fake.insert(QStringLiteral("r"), QStringLiteral("ur-injected-fake-refresh"));
            fake.insert(QStringLiteral("s"), QStringLiteral("contact:user.base:readonly"));
            fake.insert(QStringLiteral("ae"), QStringLiteral("9999999999"));
            fake.insert(QStringLiteral("re"), QStringLiteral("9999999999"));
            const QString json =
                QString::fromUtf8(QJsonDocument(fake).toJson(QJsonDocument::Compact));
            reply["ok"] = m_core->m_feishu->importAuthState(json);
            reply["injected"] = true;
            reply["snapshotLen"] = m_core->m_feishu->exportAuthState().size();
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("feishu-set-app", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("feishu-set-app");
        if (m_core->m_feishu) {
            const int sep = arg.indexOf(QStringLiteral("|"));
            const QString id = sep < 0 ? arg.trimmed() : arg.left(sep).trimmed();
            const QString sec = sep < 0 ? QString() : arg.mid(sep + 1).trimmed();
            m_core->m_feishu->saveAppCredentials(id, sec);
            reply["ok"] = true;
            reply["appCredentialsReady"] = m_core->m_feishu->appCredentialsReady();
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("feishu-clear-app", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("feishu-clear-app");
        if (m_core->m_feishu) {
            m_core->m_feishu->clearAppCredentials();
            reply["ok"] = true;
            reply["appCredentialsReady"] = m_core->m_feishu->appCredentialsReady();
            reply["appId"] = m_core->m_feishu->appId();
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("feishu-auth-url", true, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("feishu-auth-url");
        if (m_core->m_feishu) {
            QString url;
            QMetaObject::Connection c = QObject::connect(
                m_core->m_feishu, &FeishuExtension::authUrlReady,
                [&url](const QString &u) { url = u; });
            const bool started = m_core->m_feishu->startAuthorization();
            QObject::disconnect(c);
            reply["ok"] = started;
            reply["authUrl"] = url;
            reply["authorizing"] = m_core->m_feishu->isAuthorizing();
            if (!started)
                reply["error"] = m_core->m_feishu->lastError();
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("feishu-check", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("feishu-check");
        if (m_core->m_feishu) {
            reply["ok"] = true;
            reply["result"] = m_core->m_feishu->checkConnection();
            reply["stateText"] = m_core->m_feishu->stateText();
            reply["connected"] = m_core->m_feishu->isConnected();
            reply["lastConnectedAt"] = m_core->m_feishu->lastConnectedAt();
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("feishu-connect", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("feishu-connect");
        if (m_core->m_feishu) {
            m_core->m_feishu->connectFeishu();
            reply["ok"] = true;
            reply["state"] = m_core->m_feishuConnector ? static_cast<int>(m_core->m_feishuConnector->state()) : -1;
            reply["stateText"] = m_core->m_feishu->stateText();
            reply["lastError"] = m_core->m_feishu->lastError();
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("feishu-disconnect", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("feishu-disconnect");
        if (m_core->m_feishu) {
            m_core->m_feishu->disconnectFeishu();
            reply["ok"] = true;
            reply["state"] = m_core->m_feishuConnector ? static_cast<int>(m_core->m_feishuConnector->state()) : -1;
            reply["stateText"] = m_core->m_feishu->stateText();
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("feishu-query", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("feishu-query");
        if (m_core->m_feishu) {
            const QStringList parts = arg.split(QStringLiteral("|"));
            const QVariantMap r = m_core->m_feishu->queryCapability(parts.value(0).trimmed(),
                                                            parts.value(1).trimmed(),
                                                            parts.value(2).trimmed(),
                                                            parts.value(3).trimmed());
            reply["ok"] = r.value(QStringLiteral("ok")).toBool();
            reply["error"] = r.value(QStringLiteral("error")).toString();
            reply["hint"] = r.value(QStringLiteral("hint")).toString();
            reply["data"] = r.value(QStringLiteral("data")).toString();
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("conv-inject", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("conv-inject");
        if (m_core->m_conversation) {
            const int sep = arg.indexOf(QStringLiteral("|"));
            const QString role = (sep < 0 ? QStringLiteral("user") : arg.left(sep).trimmed());
            QString content = (sep < 0 ? arg : arg.mid(sep + 1).trimmed());
            // T-996：命令通道按行读，多行 Markdown 无法直接过管道——转义 `\n` 解码为真换行，
            // 供 verify_markdown_render.py 注入多块 Markdown 回复（纯文本不含 `\n` 字面量，无副作用）。
            content.replace(QStringLiteral("\\n"), QStringLiteral("\n"));
            reply["before"] = m_core->m_conversation->injectMessageForTest(role, content);
            m_core->m_conversation->openPanel();
            reply["ok"] = true;
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("conv-inject-time", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("conv-inject-time");
        if (m_core->m_conversation) {
            const QStringList parts = arg.split(QLatin1Char('|'));
            const QString role = parts.size() > 0 ? parts.at(0).trimmed() : QStringLiteral("user");
            const QString iso = parts.size() > 1 ? parts.at(1).trimmed() : QString();
            QString content = parts.size() > 2 ? parts.mid(2).join(QLatin1Char('|')).trimmed() : QString();
            content.replace(QStringLiteral("\\n"), QStringLiteral("\n"));
            reply["before"] = m_core->m_conversation->injectMessageWithTimeForTest(role, content, iso);
            m_core->m_conversation->openPanel();
            reply["ok"] = true;
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("conv-sim-reasoning", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("conv-sim-reasoning");
        if (m_core->m_conversation) {
            m_core->m_conversation->simulateReasoningForTest(arg);
            reply["ok"] = true;
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("conv-sim-tool", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("conv-sim-tool");
        if (m_core->m_conversation) {
            const QStringList parts = arg.split(QLatin1Char('|'));
            const QString name = parts.size() > 0 ? parts.at(0).trimmed() : QString();
            const QString args = parts.size() > 1 ? parts.at(1).trimmed() : QString();
            const QString result = parts.size() > 2 ? parts.at(2).trimmed() : QString();
            const bool ok = parts.size() > 3 ? parts.at(3).trimmed() == QStringLiteral("1") : true;
            m_core->m_conversation->simulateToolStepForTest(name, args, result, ok);
            reply["ok"] = true;
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("conv-finish", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("conv-finish");
        if (m_core->m_conversation) {
            QString text = arg.trimmed();
            text.replace(QStringLiteral("\\n"), QStringLiteral("\n"));
            m_core->m_conversation->simulateFinishedForTest(text.isEmpty()
                ? QStringLiteral("ok") : text);
            reply["ok"] = true;
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("conv-page-state", true, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = QStringLiteral("conv-page-state");
        if (m_core->m_conversation) {
            ConversationExtension *c = m_core->m_conversation;
            reply["total"] = c->totalCount();
            reply["loadedStart"] = c->loadedStart();
            reply["loadedCount"] = c->loadedCount();
            reply["hasMoreOlder"] = c->hasMoreOlder();
            // 模型行数即 loadedCount（= m_model->count()），与 loadedStart 对照即可。
            reply["messageCount"] = c->messagesJson().size();
            // 可见窗口各行的关键元数据（供跨天/时间/折叠卡片断言）。
            const QVariantList vis = c->visibleMessages();
            QJsonArray metas;
            for (const QVariant &v : vis) {
                const QVariantMap m = v.toMap();
                QJsonObject o;
                o["role"] = m.value(QStringLiteral("role")).toString();
                o["time"] = m.value(QStringLiteral("time")).toString();
                o["timeLabel"] = m.value(QStringLiteral("timeLabel")).toString();
                o["dateLabel"] = m.value(QStringLiteral("dateLabel")).toString();
                o["hasReasoning"] = !m.value(QStringLiteral("reasoning")).toString().isEmpty();
                o["toolCount"] = m.value(QStringLiteral("tools")).toList().size();
                metas.append(o);
            }
            reply["visible"] = metas;
        } else {
            reply["ok"] = false;
        }
        if (m_core->m_shell)
            reply["scroll"] = m_core->m_shell->scrollStateJson();
        m_core->replyTo(reply, client);
        return;
    });
    reg("conv-html", true, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("conv-html");
        if (m_core->m_conversation) {
            const QVariantList list = m_core->m_conversation->messages();
            int idx = arg.trimmed().isEmpty() ? list.size() - 1 : arg.trimmed().toInt();
            if (idx < 0)
                idx += list.size();
            if (idx >= 0 && idx < list.size()) {
                const QVariantMap m = list.at(idx).toMap();
                reply["ok"] = true;
                reply["index"] = idx;
                reply["role"] = m.value(QStringLiteral("role")).toString();
                reply["format"] = m.value(QStringLiteral("format")).toString();
                reply["content"] = m.value(QStringLiteral("content")).toString();
                reply["html"] = m_core->m_conversation->renderMessageHtml(
                    m.value(QStringLiteral("content")).toString(),
                    m.value(QStringLiteral("format")).toString(), QVariantMap());
            } else {
                reply["ok"] = false;
                reply["error"] = QStringLiteral("下标越界");
            }
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("conv-search", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("conv-search");
        if (m_core->m_conversation) {
            const QStringList parts = arg.split(QLatin1Char('|'));
            const QString kw = parts.size() > 0 ? parts.at(0).trimmed() : QString();
            const QString fromD = parts.size() > 1 ? parts.at(1).trimmed() : QString();
            const QString toD = parts.size() > 2 ? parts.at(2).trimmed() : QString();
            const QVariantMap r = m_core->m_conversation->searchMessages(kw, fromD, toD);
            reply["ok"] = true;
            reply["dateInvalid"] = r.value(QStringLiteral("dateInvalid")).toBool();
            QJsonArray arr;
            for (const QVariant &v : r.value(QStringLiteral("results")).toList()) {
                const QVariantMap m = v.toMap();
                QJsonObject o;
                o["index"] = m.value(QStringLiteral("index")).toInt();
                o["role"] = m.value(QStringLiteral("role")).toString();
                o["snippet"] = m.value(QStringLiteral("snippet")).toString();
                o["timeLabel"] = m.value(QStringLiteral("timeLabel")).toString();
                o["dateText"] = m.value(QStringLiteral("dateText")).toString();
                arr.append(o);
            }
            reply["results"] = arr;
            reply["count"] = arr.size();
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("conv-reveal", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("conv-reveal");
        if (m_core->m_conversation) {
            const int idx = arg.trimmed().toInt();
            const int row = m_core->m_conversation->revealMessage(idx);
            reply["ok"] = row >= 0;
            reply["index"] = idx;
            reply["row"] = row;
            reply["loadedStart"] = m_core->m_conversation->loadedStart();
            reply["loadedCount"] = m_core->m_conversation->loadedCount();
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("chat-ux-state", true, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = QStringLiteral("chat-ux-state");
        if (m_core->m_shell)
            reply["ux"] = m_core->m_shell->chatUxStateJson();
        else {
            reply["ok"] = false;
            reply["error"] = Text::Cmd::kShellNotReady;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("chat-more-open", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("chat-more-open");
        reply["ok"] = m_core->m_shell
            ? m_core->m_shell->chatMoreOpenForTest(arg.trimmed() != QStringLiteral("0")) : false;
        m_core->replyTo(reply, client);
        return;
    });
    reg("chat-search-open", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("chat-search-open");
        reply["ok"] = m_core->m_shell
            ? m_core->m_shell->chatSearchOpenForTest(arg.trimmed() != QStringLiteral("0"))
            : false;
        m_core->replyTo(reply, client);
        return;
    });
    reg("chat-search-do", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("chat-search-do");
        const QStringList parts = arg.split(QLatin1Char('|'));
        const QString kw = parts.size() > 0 ? parts.at(0).trimmed() : QString();
        const QString fromD = parts.size() > 1 ? parts.at(1).trimmed() : QString();
        const QString toD = parts.size() > 2 ? parts.at(2).trimmed() : QString();
        reply["ok"] = m_core->m_shell
            ? m_core->m_shell->chatSearchForTest(kw, fromD, toD) : false;
        m_core->replyTo(reply, client);
        return;
    });
    reg("chat-search-pick", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("chat-search-pick");
        reply["ok"] = m_core->m_shell
            ? m_core->m_shell->chatSearchPickForTest(arg.trimmed().toInt()) : false;
        m_core->replyTo(reply, client);
        return;
    });
    // T-1022（D-132）：流式「思考中」面板收起/展开（arg "1" 收起、"0" 展开）。
    reg("chat-stream-think", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("chat-stream-think");
        reply["ok"] = m_core->m_shell
            ? m_core->m_shell->chatStreamThinkForTest(arg.trimmed() == QStringLiteral("1")) : false;
        m_core->replyTo(reply, client);
        return;
    });
    reg("chat-stream-steps", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("chat-stream-steps");
        reply["ok"] = m_core->m_shell
            ? m_core->m_shell->chatStreamStepsForTest(arg.trimmed() == QStringLiteral("1")) : false;
        m_core->replyTo(reply, client);
        return;
    });
    reg("conv-session-state", true, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("conv-session-state");
        if (m_core->m_conversation) {
            const QVariantMap st = m_core->m_conversation->sessionState();
            const QVariantList sess = st.value(QStringLiteral("sessions")).toList();
            reply["ok"] = true;
            reply["activeId"] = st.value(QStringLiteral("activeId")).toString();
            reply["activeTitle"] = st.value(QStringLiteral("activeTitle")).toString();
            reply["sessionCount"] = st.value(QStringLiteral("sessionCount")).toInt();
            reply["activeMessageCount"] = st.value(QStringLiteral("activeMessageCount")).toInt();
            reply["activeLoadedCount"] = st.value(QStringLiteral("activeLoadedCount")).toInt();
            reply["activeLoadedStart"] = st.value(QStringLiteral("activeLoadedStart")).toInt();
            reply["activeRowCount"] = st.value(QStringLiteral("activeRowCount")).toInt();
            reply["activeRowsInModel"] = st.value(QStringLiteral("activeRowsInModel")).toInt();
            QJsonArray arr;
            for (const QVariant &v : sess) {
                const QVariantMap m = v.toMap();
                QJsonObject o;
                o["id"] = m.value(QStringLiteral("id")).toString();
                o["title"] = m.value(QStringLiteral("title")).toString();
                o["createdAt"] = m.value(QStringLiteral("createdAt")).toString();
                o["updatedAt"] = m.value(QStringLiteral("updatedAt")).toString();
                o["updatedLabel"] = m.value(QStringLiteral("updatedLabel")).toString();
                o["count"] = m.value(QStringLiteral("count")).toInt();
                o["active"] = m.value(QStringLiteral("active")).toBool();
                arr.append(o);
            }
            reply["sessions"] = arr;
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("conv-session-list", true, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("conv-session-list");
        if (m_core->m_conversation) {
            QJsonArray arr;
            for (const QVariant &v : m_core->m_conversation->sessionList()) {
                const QVariantMap m = v.toMap();
                QJsonObject o;
                o["id"] = m.value(QStringLiteral("id")).toString();
                o["title"] = m.value(QStringLiteral("title")).toString();
                o["count"] = m.value(QStringLiteral("count")).toInt();
                o["active"] = m.value(QStringLiteral("active")).toBool();
                o["updatedLabel"] = m.value(QStringLiteral("updatedLabel")).toString();
                arr.append(o);
            }
            reply["ok"] = true;
            reply["sessions"] = arr;
            reply["count"] = arr.size();
            reply["activeId"] = m_core->m_conversation->activeSessionId();
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("conv-session-new", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("conv-session-new");
        if (m_core->m_conversation) {
            const QString id = m_core->m_conversation->newSession();
            reply["ok"] = !id.isEmpty();
            reply["id"] = id;
            reply["activeId"] = m_core->m_conversation->activeSessionId();
            reply["messageCount"] = m_core->m_conversation->messagesJson().size();
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("conv-session-switch", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("conv-session-switch");
        if (m_core->m_conversation) {
            const bool ok = m_core->m_conversation->switchSession(arg.trimmed());
            reply["ok"] = ok;
            reply["activeId"] = m_core->m_conversation->activeSessionId();
            reply["activeTitle"] = m_core->m_conversation->activeSessionTitle();
            reply["messageCount"] = m_core->m_conversation->messagesJson().size();
            reply["loadedCount"] = m_core->m_conversation->loadedCount();
            reply["loadedStart"] = m_core->m_conversation->loadedStart();
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("conv-session-rename", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("conv-session-rename");
        const QStringList parts = arg.split(QLatin1Char('|'));
        const QString id = parts.size() > 0 ? parts.at(0).trimmed() : QString();
        const QString title = parts.size() > 1 ? parts.mid(1).join(QLatin1Char('|')) : QString();
        if (m_core->m_conversation) {
            reply["ok"] = m_core->m_conversation->renameSession(id, title);
            reply["activeTitle"] = m_core->m_conversation->activeSessionTitle();
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("conv-session-delete", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("conv-session-delete");
        if (m_core->m_conversation) {
            reply["ok"] = m_core->m_conversation->deleteSession(arg.trimmed());
            reply["activeId"] = m_core->m_conversation->activeSessionId();
            reply["sessionCount"] = m_core->m_conversation->sessionList().size();
            reply["messageCount"] = m_core->m_conversation->messagesJson().size();
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("conv-session-search", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("conv-session-search");
        if (m_core->m_conversation) {
            QJsonArray arr;
            for (const QVariant &v : m_core->m_conversation->searchSessions(arg)) {
                const QVariantMap m = v.toMap();
                QJsonObject o;
                o["id"] = m.value(QStringLiteral("id")).toString();
                o["title"] = m.value(QStringLiteral("title")).toString();
                o["titleMatch"] = m.value(QStringLiteral("titleMatch")).toBool();
                o["matchCount"] = m.value(QStringLiteral("matchCount")).toInt();
                o["firstIndex"] = m.value(QStringLiteral("firstIndex")).toInt();
                o["snippet"] = m.value(QStringLiteral("snippet")).toString();
                o["count"] = m.value(QStringLiteral("count")).toInt();
                o["updatedLabel"] = m.value(QStringLiteral("updatedLabel")).toString();
                arr.append(o);
            }
            reply["ok"] = true;
            reply["results"] = arr;
            reply["count"] = arr.size();
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("chat-sessions-open", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("chat-sessions-open");
        reply["ok"] = m_core->m_shell
            ? m_core->m_shell->chatSessionsOpenForTest(arg.trimmed() != QStringLiteral("0")) : false;
        m_core->replyTo(reply, client);
        return;
    });
    reg("chat-session-pick", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("chat-session-pick");
        reply["ok"] = m_core->m_shell
            ? m_core->m_shell->chatSessionPickForTest(arg.trimmed().toInt()) : false;
        m_core->replyTo(reply, client);
        return;
    });
    reg("chat-session-new", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("chat-session-new");
        reply["ok"] = m_core->m_shell ? m_core->m_shell->chatSessionNewForTest() : false;
        m_core->replyTo(reply, client);
        return;
    });
    reg("chat-session-search", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("chat-session-search");
        reply["ok"] = m_core->m_shell ? m_core->m_shell->chatSessionSearchForTest(arg) : false;
        m_core->replyTo(reply, client);
        return;
    });
    reg("chat-session-rename", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("chat-session-rename");
        const int sep = arg.indexOf(QLatin1Char('|'));
        const int row = sep < 0 ? arg.trimmed().toInt() : arg.left(sep).trimmed().toInt();
        const QString title = sep < 0 ? QString() : arg.mid(sep + 1);
        reply["ok"] = m_core->m_shell
            ? m_core->m_shell->chatSessionRenameForTest(row, title) : false;
        m_core->replyTo(reply, client);
        return;
    });
    reg("chat-session-delete-ask", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("chat-session-delete-ask");
        reply["ok"] = m_core->m_shell
            ? m_core->m_shell->chatSessionDeleteAskForTest(arg.trimmed().toInt()) : false;
        m_core->replyTo(reply, client);
        return;
    });
    reg("chat-session-delete-do", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("chat-session-delete-do");
        reply["ok"] = m_core->m_shell
            ? m_core->m_shell->chatSessionDeleteDoForTest(arg.trimmed() != QStringLiteral("0")) : false;
        m_core->replyTo(reply, client);
        return;
    });
    reg("conv-tool-state", true, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("conv-tool-state");
        if (m_core->m_conversation) {
            ConversationExtension *c = m_core->m_conversation;
            reply["ok"] = true;
            reply["toolLimitReached"] = c->toolLimitReached();
            reply["toolLimitReason"] = c->toolLimitReason();   // T-1033（D-138）：rounds/repeat
            reply["maxToolRounds"] = c->maxToolRounds();
            reply["busy"] = c->busy();
            reply["lastError"] = c->lastError();
            reply["messageCount"] = c->messagesJson().size();
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("conv-tool-limit-sim", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("conv-tool-limit-sim");
        if (m_core->m_conversation) {
            m_core->m_conversation->injectToolLimitForTest(arg.trimmed() != QStringLiteral("0"));
            reply["ok"] = true;
            reply["toolLimitReached"] = m_core->m_conversation->toolLimitReached();
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("conv-tool-continue", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("conv-tool-continue");
        if (m_core->m_conversation) {
            reply["ok"] = m_core->m_conversation->continueToolLoop();
            reply["toolLimitReached"] = m_core->m_conversation->toolLimitReached();
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("conv-tool-stop", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("conv-tool-stop");
        if (m_core->m_conversation) {
            m_core->m_conversation->stopToolLoop();
            reply["ok"] = true;
            reply["toolLimitReached"] = m_core->m_conversation->toolLimitReached();
            reply["messageCount"] = m_core->m_conversation->messagesJson().size();
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("conv-truncate", false, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["cmd"] = QStringLiteral("conv-truncate");
        if (m_core->m_conversation) {
            m_core->m_conversation->truncateHistoryForTest(arg.trimmed().toInt());
            reply["ok"] = true;
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    });
    reg("activate", true, [this](const QString &arg, QLocalSocket *client) {
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = QStringLiteral("activate");
        m_core->replyTo(reply, client);
        m_core->onActivationRequested();
        return;
    });
}

} // namespace DeskMate
