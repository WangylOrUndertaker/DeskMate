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

#include "features/workbuddy/WorkBuddyLinkExtension.h"
#include "features/todo/TodoExtension.h"
#include "features/webread/WebReadExtension.h"   // D-101 令牌命令
#include "features/todo/TodoIntent.h"
#include "features/conversation/ConversationExtension.h"
#include "features/feishu/FeishuExtension.h"
#include "features/manual/FeatureManual.h"
#include "integration/FeishuConnector.h"
#include "integration/ICredentialStore.h"

namespace DeskMate {

CommandChannel::CommandChannel(AppCore *core, QObject *parent)
    : QObject(parent), m_core(core)
{
}

void CommandChannel::handleCommand(const QString &line, QLocalSocket *client)
{
    const QString cmd = line.section(' ', 0, 0).trimmed().toLower();
    const QString arg = line.section(' ', 1).trimmed();

    // ---- D-92：工具注册表命令（替代已删的 todo-say / tasks-say）----
    // tool-list：列出已注册工具（诊断 + /菜单数据源核对）。
    if (cmd == QStringLiteral("tool-list")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    // tool-run <name>|<argsJson>：执行一个工具（/菜单与断言共用同一 handler）。
    // 参数用 `|` 分隔：命令按空格切分，而 argsJson 可能含空格。
    if (cmd == QStringLiteral("tool-run")) {
        const int bar = arg.indexOf(QLatin1Char('|'));
        const QString name = (bar >= 0 ? arg.left(bar) : arg).trimmed();
        const QString argsStr = bar >= 0 ? arg.mid(bar + 1).trimmed() : QString();
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    if (cmd == QStringLiteral("status")) {
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = cmd;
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
    }

    // scroll-state（D-90 / T-973）：读当前页 ScrollArea 的滚动几何。
    // 只读诊断，供验证脚本断言"置底后最后一条可见""静置不漂移"。
    if (cmd == QStringLiteral("scroll-state")) {
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = cmd;
        if (m_core->m_shell)
            reply["scroll"] = m_core->m_shell->scrollStateJson();
        else {
            reply["ok"] = false;
            reply["error"] = Text::Cmd::kShellNotReady;
        }
        m_core->replyTo(reply, client);
        return;
    }

    // scroll-to <y>（D-90 / T-973）：测试用，把当前页 ScrollArea 滚到指定 contentY。
    // 模拟用户滚动，供 verify_scroll_reply.py 复现"回复后滚动是否被程序抢占"。
    if (cmd == QStringLiteral("scroll-to")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        const double y = arg.toDouble();
        reply["ok"] = m_core->m_shell ? m_core->m_shell->scrollToForTest(y) : false;
        m_core->replyTo(reply, client);
        return;
    }

    // chat-input <text>（D-92 / T-975）：测试用，往对话页输入框写文本。
    // 触发 onTextChanged（输入 "/" 弹技能菜单），供 verify_plugin_tools.py 复现真实输入。
    if (cmd == QStringLiteral("chat-input")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        reply["ok"] = m_core->m_shell ? m_core->m_shell->setChatInputForTest(arg) : false;
        m_core->replyTo(reply, client);
        return;
    }

    // skill-scroll <y>（T-996）：测试用，把 /技能菜单内滚动区滚到指定 contentY。
    // 模拟用户滚动长菜单，供 E64 / verify_markdown_render.py 断言"固定高度+可滚动"。
    if (cmd == QStringLiteral("skill-scroll")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        const double y = arg.toDouble();
        reply["ok"] = m_core->m_shell ? m_core->m_shell->skillScrollToForTest(y) : false;
        m_core->replyTo(reply, client);
        return;
    }

    // skill-menu-state（D-92 / T-975）：读 /技能菜单状态（是否弹出/技能数/输入框文本）。
    if (cmd == QStringLiteral("skill-menu-state")) {
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = cmd;
        if (m_core->m_shell)
            reply["menu"] = m_core->m_shell->skillMenuStateJson();
        else {
            reply["ok"] = false;
            reply["error"] = Text::Cmd::kShellNotReady;
        }
        m_core->replyTo(reply, client);
        return;
    }

    // pick-skill <idx>（D-95 Ph3 / T-978）：测试用，调对话页 pickSkill 插入命令 chip。
    if (cmd == QStringLiteral("pick-skill")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        reply["ok"] = m_core->m_shell ? m_core->m_shell->pickSkillForTest(arg.toInt()) : false;
        m_core->replyTo(reply, client);
        return;
    }

    // chip-state（D-95 Ph3 / T-978）：读命令 chip 状态（命令名/缺参/可见性/输入框文本）。
    if (cmd == QStringLiteral("chip-state")) {
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = cmd;
        if (m_core->m_shell)
            reply["chip"] = m_core->m_shell->chipStateJson();
        else {
            reply["ok"] = false;
            reply["error"] = Text::Cmd::kShellNotReady;
        }
        m_core->replyTo(reply, client);
        return;
    }

    // ---- 以下四条命令随宠物窗一起消失（T-288）--------------------------
    // set-clickthrough / snapshot / open-menu / 以及 status 里的 bubble/skin/petSize：
    // 它们操作的对象是**宠物窗**——点击穿透、窗口截图、右键菜单、气泡窗几何。
    // 主窗是普通应用窗口，没有这些概念：没有"穿透"因为它能被正常点击，
    // 没有"右键菜单"因为导航就在窗口里，截图改用 tools/test/capture_shell.py
    //（走 PrintWindow，不依赖进程内命令）。
    //
    // 删掉而不是留空实现：留着 `reply["ok"]=true` 的空壳会让
    // probe_shell_cmd.py 里那类"命令成功即通过"的断言永远绿——
    // 命令成功但什么也没发生，是最难发现的一类假通过。

    if (cmd == QStringLiteral("quit")) {
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = cmd;
        m_core->replyTo(reply, client);
        emit m_core->quitRequested();
        return;
    }

    // open-todo：打开待办页（T-970 补）。
    // 为什么必须有：待办页原先**没有**切页命令，自动化只能点导航，
    // 而注入的鼠标消息在本环境不稳定（同坐标两次结果不同）。
    // 后果实测发生过两次：脚本以为进了待办页、实际停在对话页，
    // 于是把输入打进了聊天输入框、把"选中态"比对做在对话页上，
    // 得出一串**假通过**。有确定入口才不会重犯。
    if (cmd == QStringLiteral("open-todo")) {
        QJsonObject reply;
        reply["ok"] = m_core->m_shell != nullptr;
        reply["cmd"] = cmd;
        m_core->replyTo(reply, client);
        if (m_core->m_shell)
            m_core->m_shell->openTodo();
        return;
    }

    // open-settings：打开设置页（自动化截图/验证用；等价于导航栏点「设置」）
    if (cmd == QStringLiteral("open-settings")) {
        QJsonObject reply;
        reply["ok"] = m_core->m_shell != nullptr;
        reply["cmd"] = cmd;
        m_core->replyTo(reply, client);
        if (m_core->m_shell)
            m_core->m_shell->openSettings();
        return;
    }

    // open-features：打开功能手册页（T-277 / REQ-277）。
    // 与 open-settings / open-chat 同一模式：命令通道只切页，窗口由主窗持有。
    if (cmd == QStringLiteral("open-features")) {
        QJsonObject reply;
        reply["ok"] = m_core->m_manual != nullptr;
        reply["cmd"] = cmd;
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
    }

    // open-chat：打开对话页（自动化验证用；等价于导航栏点「对话」）。
    if (cmd == QStringLiteral("open-chat")) {
        QJsonObject reply;
        reply["ok"] = m_core->m_shell != nullptr || m_core->m_conversation != nullptr;
        reply["cmd"] = cmd;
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
    }

    // cred-probe <key>：读取由组合根注入的凭据读取器（不暴露 secret 本身，只报告存在性与长度）。
    // 供 E2E 验证"进程 A 写入 → 进程 B（宠物）可读"的跨进程持久化。
    if (cmd == QStringLiteral("cred-probe")) {
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = cmd;
        if (!m_core->m_credentialProbe) {
            reply["probe"] = QStringLiteral("unavailable");
        } else {
            const auto v = m_core->m_credentialProbe(arg);
            reply["exists"] = v.has_value();
            reply["length"] = v ? v->size() : 0;
        }
        m_core->replyTo(reply, client);
        return;
    }

    // ---- 待办提醒命令（REQ-204 / T-204）----
    // todo-add <title> <+ms|ISO时间>：添加待办，返回 {ok, id}
    // todo-list：返回 {ok, todos:[{id,title,dueAt,reminded}]}
    // todo-remove <id>：删除待办，返回 {ok, removed}
    if (cmd == QStringLiteral("todo-add")) {
        // 参数格式：<标题> | <时间>，用 " | " 分隔以免标题含空格产生歧义
        const int sep = arg.lastIndexOf(QStringLiteral("|"));
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    if (cmd == QStringLiteral("todo-list")) {
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = cmd;
        reply["todos"] = m_core->m_todo ? m_core->m_todo->listJson() : QJsonArray();
        m_core->replyTo(reply, client);
        return;
    }

    if (cmd == QStringLiteral("todo-remove")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        reply["ok"] = true;
        reply["removed"] = m_core->m_todo ? m_core->m_todo->remove(arg) : false;
        m_core->replyTo(reply, client);
        return;
    }

    // todo-add-text <一句话>：与待办页输入框**完全同一条**解析链路
    // （appShell->addTodoFromText → parseTodoIntent）。
    // T-970 补：原来只有结构化的 todo-add（必须带 "|时间"），
    // "没有时间的待办"这条新行为**无法被自动化验证**——
    // 只能靠注入鼠标去点输入框，而注入在本环境不稳定，
    // 于是这个功能等于"没人测过"。补一个入口，让它可验证。
    if (cmd == QStringLiteral("todo-add-text")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        const QString err = m_core->m_shell
                                ? m_core->m_shell->addTodoFromText(arg)
                                : Text::Cmd::kShellNotReady;
        // 空串 = 建成；非空 = 给用户看的提示（与 QML 里 inputHint 同一份文案）
        reply["ok"] = err.isEmpty();
        reply["error"] = err;
        m_core->replyTo(reply, client);
        return;
    }

    // conv-status：对话扩展诊断（点击宠物是否触发 openPanel / 配置是否就绪）
    if (cmd == QStringLiteral("conv-status")) {
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = cmd;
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
    }

    // web-state：联网查询配置诊断（D-101 / T-984；D-109 去白名单/限额，自动化验证用）
    if (cmd == QStringLiteral("web-state")) {
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = cmd;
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
    }

    // web-search-key-set <key>：写全网搜索 API Key（D-109；只进凭据管理器，空=清除）
    if (cmd == QStringLiteral("web-search-key-set")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    // web-search-endpoint-set <url>：写全网搜索服务地址（D-109；空=恢复默认）
    if (cmd == QStringLiteral("web-search-endpoint-set")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    // web-token-set <host>|<scheme>|<secret>：写站点令牌（自动化验证用；令牌只进凭据管理器）
    if (cmd == QStringLiteral("web-token-set")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    // T-998 / D-115：站点模板改为在规则目录的规则文档里配置，命令通道不再提供写模板命令。

    // web-token-remove <host>：移除站点令牌
    if (cmd == QStringLiteral("web-token-remove")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        if (m_core->m_webRead) {
            m_core->m_webRead->removeWebToken(arg.trimmed());
            reply["ok"] = true;
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    }

    // path-state：本地路径配置诊断（D-103 / T-986，自动化验证用）
    if (cmd == QStringLiteral("path-state")) {
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = cmd;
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
    }

    // path-config <saveDir>|<ruleDir>：写本地路径（自动化验证用；空=恢复默认）
    if (cmd == QStringLiteral("path-config")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    // web-open-net <0/1>：写全网开关（D-109；自动化验证用，默认关）
    if (cmd == QStringLiteral("web-open-net")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    // conv-send <text>：经对话扩展发送一条消息（自动化验证真实 LLM 交互）
    if (cmd == QStringLiteral("conv-send")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        reply["ok"] = m_core->m_conversation ? m_core->m_conversation->sendMessage(arg) : false;
        m_core->replyTo(reply, client);
        return;
    }

    // conv-send-images <text>|<path1>,<path2>：带图片发送（T-240 自动化验证用）
    if (cmd == QStringLiteral("conv-send-images")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    // conv-supports-images：当前通道是否支持图片输入（T-240；D-92 起恒 true，
    // 免费通道已删，是否支持由付费服务端如实报错）
    if (cmd == QStringLiteral("conv-supports-images")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        reply["ok"] = m_core->m_conversation != nullptr;
        reply["supportsImages"] = m_core->m_conversation ? m_core->m_conversation->supportsImages() : false;
        m_core->replyTo(reply, client);
        return;
    }

    // conv-check-model：触发一次模型连通性自检（T-243 自动化验证用）。
    // 注意它是**异步**的：命令立即返回，真实结果要稍后读 conn-check-state。
    if (cmd == QStringLiteral("conv-check-model")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        reply["ok"] = m_core->m_conversation != nullptr;
        if (m_core->m_conversation)
            m_core->m_conversation->checkModelConnection();
        m_core->replyTo(reply, client);
        return;
    }

    // conn-check-state：读连通性自检的结果（含上次成功时间与失败原因）
    if (cmd == QStringLiteral("conn-check-state")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        reply["ok"] = m_core->m_conversation != nullptr;
        if (m_core->m_conversation) {
            reply["checking"] = m_core->m_conversation->connChecking();
            reply["lastOkAt"] = m_core->m_conversation->lastModelOkAt();
            reply["failReason"] = m_core->m_conversation->lastModelFailReason();
            reply["text"] = m_core->m_conversation->connCheckText();
        }
        m_core->replyTo(reply, client);
        return;
    }

    // D-92：conv-custom 已删除——免费通道没了，配置齐全即生效，无需开关。
    // T-237：conv-import 已删除（拖放/文件导入功能按用户要求砍掉，只剩手动输入）。
    // 自动化验证仍可用 conv-set-api 直接写三项配置 + conv-save 落盘。

    // conv-set-api <baseUrl>|<model>|<key>：直接写入自定义接口三项配置（自动化验证用）。
    // 存在的理由：手动输入的界面路径无法在无鼠标环境合成，需要一条等价的程序入口。
    if (cmd == QStringLiteral("conv-set-api")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    // conv-save：把当前内存中的自定义配置落盘（等价于设置页的"立即保存"；自动化验证用）
    if (cmd == QStringLiteral("conv-save")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        if (m_core->m_conversation) {
            m_core->m_conversation->saveApiConfig(m_core->m_conversation->apiBaseUrl(), m_core->m_conversation->apiModel(), "");
            reply["ok"] = true;
            reply["customReady"] = m_core->m_conversation->customReady();
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    }

    // ---- 飞书连接命令（REQ-232）----
    // feishu-status：连接状态 + 后端 + 能力清单（自动化断言与用户排查都用它）
    if (cmd == QStringLiteral("feishu-status")) {
        QJsonObject reply;
        reply["ok"] = m_core->m_feishu != nullptr;
        reply["cmd"] = cmd;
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
    }

    // feishu-cred-selftest <字符数>：验证凭据存储的超长值分片读写（T-248）
    //
    // 为什么要留这个命令（而不是只在测试脚本里模拟）：
    // 分片逻辑在 C++ 侧实现，Python 只能模拟同样的约定，不能证明**真实代码**
    // 走通了。这个命令直接调 WindowsCredentialStore::set/get/remove，
    // 是唯一能证明"程序自己的凭据层能存超长 token"的手段。
    // 会写一个临时键 DeskMate/_credSelfTest，结束后删除，不动真实凭证。
    if (cmd == QStringLiteral("feishu-cred-selftest")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    // feishu-auth-snapshot-selftest：验证「授权快照 → 清空 → 还原」这条链路（T-249）
    //
    // 为什么需要它：自测 E20 为了造"未连接"状态会调 disconnectFeishu()，而它按语义
    // 会连 token 一起清掉（对用户点"断开"来说这是正确的）。修法是断言前快照、断言后
    // 还原——但**如果本机当前没有授权，E20 只会打印「无需还原」，等于什么也没验**。
    // 2026-12-13 就正好是这个情况：E20 之前已经把真实 token 删掉了，自测全绿却证明不了
    // 还原有效。所以这条命令自己造一份假 token 来验，不依赖用户状态。
    //
    // 与 feishu-cred-selftest 的分工：那条验"凭据层能不能存超长值"，
    // 这条验"授权状态能不能原样往返"。两者都会还原现场，不动真实凭证。
    if (cmd == QStringLiteral("feishu-auth-snapshot-selftest")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    // feishu-inject-auth：往凭据管理器写一份**假**授权，专供"自测会不会删授权"的验证（T-249）
    //
    // 为什么必须能注入：验证"跑自测不删授权"需要先有授权。真实授权要人点浏览器同意，
    // 自动化跑不出来；而 `feishu-auth-snapshot-selftest` 那条命令验完就清理，不能当前置。
    // 这里只写假 token，配合 `feishu-inject-auth clear` 清除，别让假数据留在用户机器上。
    if (cmd == QStringLiteral("feishu-inject-auth")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    // feishu-set-app <appId>|<appSecret>：写入飞书应用凭证（存凭据管理器）
    if (cmd == QStringLiteral("feishu-set-app")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    // feishu-clear-app：清空 App 凭证与授权（用户换飞书应用 / 彻底断开时用）
    if (cmd == QStringLiteral("feishu-clear-app")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    // feishu-auth-url：发起授权并返回授权链接（不自动开浏览器，便于自动化/无桌面环境取链接）
    if (cmd == QStringLiteral("feishu-auth-url")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    // feishu-check：轻量连通性自检，返回可直接展示的中文结论（T-243）
    if (cmd == QStringLiteral("feishu-check")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    // feishu-connect：发起连接（真实探测，可能较慢）
    if (cmd == QStringLiteral("feishu-connect")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    // feishu-disconnect：断开
    if (cmd == QStringLiteral("feishu-disconnect")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    // feishu-query <capability> [from] [to]：查询一个能力（不依赖真实授权也可验证拒绝路径）
    if (cmd == QStringLiteral("feishu-query")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        if (m_core->m_feishu) {
            const QStringList parts = arg.split(QStringLiteral("|"));
            const QVariantMap r = m_core->m_feishu->queryCapability(parts.value(0).trimmed(),
                                                            parts.value(1).trimmed(),
                                                            parts.value(2).trimmed());
            reply["ok"] = r.value(QStringLiteral("ok")).toBool();
            reply["error"] = r.value(QStringLiteral("error")).toString();
            reply["hint"] = r.value(QStringLiteral("hint")).toString();
            reply["data"] = r.value(QStringLiteral("data")).toString();
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    }

    // conv-inject <role> | <content>：注入一条消息（不经网络、不消耗额度），仅用于自动化截图验证界面。
    // 同时打开对话面板。返回注入前的历史长度，调用方可经 conv-truncate 恢复现场。
    if (cmd == QStringLiteral("conv-inject")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    // conv-inject-time <role> | <isoTime> | <content>（T-999 / D-116）：注入带指定时间的
    // 消息，供分页/日期分隔/消息时间验证构造跨天历史。同时打开对话页。
    if (cmd == QStringLiteral("conv-inject-time")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    // conv-sim-reasoning <text>（T-999 / D-116）：模拟本轮回答的思考过程增量（折叠卡片数据源）。
    if (cmd == QStringLiteral("conv-sim-reasoning")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        if (m_core->m_conversation) {
            m_core->m_conversation->simulateReasoningForTest(arg);
            reply["ok"] = true;
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    }

    // conv-sim-tool <name>|<args>|<result>|<0/1>（T-999 / D-116）：模拟本轮一次工具调用步骤。
    if (cmd == QStringLiteral("conv-sim-tool")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    // conv-finish <text>（T-999 / D-116）：走真实 onFinished 路径落一条 assistant 回复
    //（把上面累积的思考过程/工具步骤随消息落盘，供折叠卡片截图/断言）。
    if (cmd == QStringLiteral("conv-finish")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    // conv-page-state（T-999 / D-116）：只读诊断——分页窗口/模型行数/滚动条可见性。
    if (cmd == QStringLiteral("conv-page-state")) {
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = cmd;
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
    }

    // conv-html <index>（T-996 / D-113）：只读诊断——返回第 index 条消息的
    // format 与按当前规则渲染出的 HTML（与 QML 气泡同一渲染入口 renderMessageHtml）。
    // 供 verify_markdown_render.py 经 IPC 断言"Markdown 真被解析成标签、原文 HTML 被转义"。
    if (cmd == QStringLiteral("conv-html")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    // conv-search <keyword>|<fromDate>|<toDate>（T-916 / D-117）：只读诊断——按
    // 关键词 + 日期起止筛历史（与页内搜索弹窗同一 C++ 入口），返回结果列表与日期非法标记。
    if (cmd == QStringLiteral("conv-search")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    // conv-reveal <index>（T-916 / D-117）：定位到第 index 条历史（全量下标）——窗口扩到包含它，
    // 返回它在当前窗口模型中的行号（越界 -1）。
    if (cmd == QStringLiteral("conv-reveal")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    // chat-ux-state（T-916 / D-117）：只读诊断——分页提示条显隐/更多菜单/搜索弹窗/定位高亮。
    if (cmd == QStringLiteral("chat-ux-state")) {
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = cmd;
        if (m_core->m_shell)
            reply["ux"] = m_core->m_shell->chatUxStateJson();
        else {
            reply["ok"] = false;
            reply["error"] = Text::Cmd::kShellNotReady;
        }
        m_core->replyTo(reply, client);
        return;
    }

    // chat-more-open <1|0>（T-916 / D-117）：测试用，打开/关闭「更多」菜单（等价点右上「更多」按钮）。
    if (cmd == QStringLiteral("chat-more-open")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        reply["ok"] = m_core->m_shell
            ? m_core->m_shell->chatMoreOpenForTest(arg.trimmed() != QStringLiteral("0")) : false;
        m_core->replyTo(reply, client);
        return;
    }

    // chat-search-open <1|0>（T-916 / D-117）：测试用，打开/关闭页内搜索弹窗。
    if (cmd == QStringLiteral("chat-search-open")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        reply["ok"] = m_core->m_shell
            ? m_core->m_shell->chatSearchOpenForTest(arg.trimmed() != QStringLiteral("0"))
            : false;
        m_core->replyTo(reply, client);
        return;
    }

    // chat-search-do <keyword>|<fromDate>|<toDate>（T-916 / D-117）：测试用，往搜索弹窗
    // 写三项输入并执行搜索（走真实 QML → C++ searchMessages 链路）。
    if (cmd == QStringLiteral("chat-search-do")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        const QStringList parts = arg.split(QLatin1Char('|'));
        const QString kw = parts.size() > 0 ? parts.at(0).trimmed() : QString();
        const QString fromD = parts.size() > 1 ? parts.at(1).trimmed() : QString();
        const QString toD = parts.size() > 2 ? parts.at(2).trimmed() : QString();
        reply["ok"] = m_core->m_shell
            ? m_core->m_shell->chatSearchForTest(kw, fromD, toD) : false;
        m_core->replyTo(reply, client);
        return;
    }

    // chat-search-pick <resultIndex>（T-916 / D-117）：测试用，触发点结果行——
    // 关闭弹窗 → 对话页定位（revealMessage/滚动/高亮）。
    if (cmd == QStringLiteral("chat-search-pick")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        reply["ok"] = m_core->m_shell
            ? m_core->m_shell->chatSearchPickForTest(arg.trimmed().toInt()) : false;
        m_core->replyTo(reply, client);
        return;
    }

    // ---- T-914（D-118）：多会话管理命令 ----
    // conv-session-state：只读诊断——当前激活会话/会话数/激活会话窗口几何/元数据列表
    //（懒加载口径：只含元数据与激活会话几何，不含其它会话正文）。
    if (cmd == QStringLiteral("conv-session-state")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    // conv-session-list：只读——会话元数据列表（按最近更新降序）。
    if (cmd == QStringLiteral("conv-session-list")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    // conv-session-new：新建会话并切换为激活会话（返回新 id）。
    if (cmd == QStringLiteral("conv-session-new")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    // conv-session-switch <id>：切换激活会话（先存后载）。
    if (cmd == QStringLiteral("conv-session-switch")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    // conv-session-rename <id>|<title>：重命名会话（空标题拒绝）。
    if (cmd == QStringLiteral("conv-session-rename")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    // conv-session-delete <id>：删除会话（删激活则切到其它会话；删最后一个自动建默认会话）。
    if (cmd == QStringLiteral("conv-session-delete")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    // conv-session-search <keyword>：会话搜索（标题 + 各会话消息；非激活会话按需读文件后释放）。
    if (cmd == QStringLiteral("conv-session-search")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    // chat-sessions-open <1|0>：测试用——打开/关闭会话面板。
    if (cmd == QStringLiteral("chat-sessions-open")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        reply["ok"] = m_core->m_shell
            ? m_core->m_shell->chatSessionsOpenForTest(arg.trimmed() != QStringLiteral("0")) : false;
        m_core->replyTo(reply, client);
        return;
    }

    // chat-session-pick <row>：测试用——点击会话面板列表第 row 行（切换会话）。
    if (cmd == QStringLiteral("chat-session-pick")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        reply["ok"] = m_core->m_shell
            ? m_core->m_shell->chatSessionPickForTest(arg.trimmed().toInt()) : false;
        m_core->replyTo(reply, client);
        return;
    }

    // chat-session-new：测试用——点会话面板「新建会话」。
    if (cmd == QStringLiteral("chat-session-new")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        reply["ok"] = m_core->m_shell ? m_core->m_shell->chatSessionNewForTest() : false;
        m_core->replyTo(reply, client);
        return;
    }

    // chat-session-search <keyword>：测试用——往面板搜索框写关键词并立即搜索。
    if (cmd == QStringLiteral("chat-session-search")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        reply["ok"] = m_core->m_shell ? m_core->m_shell->chatSessionSearchForTest(arg) : false;
        m_core->replyTo(reply, client);
        return;
    }

    // chat-session-rename <row>|<title>：测试用——重命名列表第 row 项。
    if (cmd == QStringLiteral("chat-session-rename")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        const int sep = arg.indexOf(QLatin1Char('|'));
        const int row = sep < 0 ? arg.trimmed().toInt() : arg.left(sep).trimmed().toInt();
        const QString title = sep < 0 ? QString() : arg.mid(sep + 1);
        reply["ok"] = m_core->m_shell
            ? m_core->m_shell->chatSessionRenameForTest(row, title) : false;
        m_core->replyTo(reply, client);
        return;
    }

    // chat-session-delete-ask <row>：测试用——对列表第 row 项发起删除（弹出确认框）。
    if (cmd == QStringLiteral("chat-session-delete-ask")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        reply["ok"] = m_core->m_shell
            ? m_core->m_shell->chatSessionDeleteAskForTest(arg.trimmed().toInt()) : false;
        m_core->replyTo(reply, client);
        return;
    }

    // chat-session-delete-do <1|0>：测试用——确认（1）/取消（0）删除确认框。
    if (cmd == QStringLiteral("chat-session-delete-do")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        reply["ok"] = m_core->m_shell
            ? m_core->m_shell->chatSessionDeleteDoForTest(arg.trimmed() != QStringLiteral("0")) : false;
        m_core->replyTo(reply, client);
        return;
    }

    // conv-tool-state（T-916 / D-117）：只读诊断——工具循环是否达上限暂停/上限次数/忙碌/错误。
    if (cmd == QStringLiteral("conv-tool-state")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        if (m_core->m_conversation) {
            ConversationExtension *c = m_core->m_conversation;
            reply["ok"] = true;
            reply["toolLimitReached"] = c->toolLimitReached();
            reply["maxToolRounds"] = c->maxToolRounds();
            reply["busy"] = c->busy();
            reply["lastError"] = c->lastError();
            reply["messageCount"] = c->messagesJson().size();
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    }

    // conv-tool-limit-sim <1|0>（T-916 / D-117）：测试钩子——模拟/清除「达上限暂停」态
    //（供 QML 提示条与「继续/停止」链路断言，不依赖真实模型）。
    if (cmd == QStringLiteral("conv-tool-limit-sim")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        if (m_core->m_conversation) {
            m_core->m_conversation->injectToolLimitForTest(arg.trimmed() != QStringLiteral("0"));
            reply["ok"] = true;
            reply["toolLimitReached"] = m_core->m_conversation->toolLimitReached();
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    }

    // conv-tool-continue（T-916 / D-117）：工具循环达上限后选「继续」（保留上下文续问模型）。
    if (cmd == QStringLiteral("conv-tool-continue")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        if (m_core->m_conversation) {
            reply["ok"] = m_core->m_conversation->continueToolLoop();
            reply["toolLimitReached"] = m_core->m_conversation->toolLimitReached();
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    }

    // conv-tool-stop（T-916 / D-117）：工具循环达上限后选「停止」（已成功工具结果直呈）。
    if (cmd == QStringLiteral("conv-tool-stop")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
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
    }

    // conv-truncate <n>：把对话历史截断到前 n 条（配合 conv-inject 恢复用户真实对话记录）
    if (cmd == QStringLiteral("conv-truncate")) {
        QJsonObject reply;
        reply["cmd"] = cmd;
        if (m_core->m_conversation) {
            m_core->m_conversation->truncateHistoryForTest(arg.trimmed().toInt());
            reply["ok"] = true;
        } else {
            reply["ok"] = false;
        }
        m_core->replyTo(reply, client);
        return;
    }

    // activate：把窗口唤到前台。第二次启动 exe 时 SingleInstanceGuard 发的就是它。
    //
    // T-288 修正：原来这里是**无差别兜底**——任何不认识的命令都走这条，
    // 并回 ok=true。后果是删掉一条命令后它仍然"成功"：
    // probe 里 open-menu / snapshot / set-clickthrough 全部回 ok=true，
    // 而实际什么都没做（那三个窗口早就不存在了）。
    // 这类假通过比报错危险得多——脚本会以为被测能力还在。
    // 现在只认 activate 本身，其余未知命令如实报 ok=false。
    if (cmd.isEmpty() || cmd == QStringLiteral("activate")) {
        QJsonObject reply;
        reply["ok"] = true;
        reply["cmd"] = QStringLiteral("activate");
        m_core->replyTo(reply, client);
        m_core->onActivationRequested();
        return;
    }

    // 未知命令：明确失败，并把命令名原样带回（便于脚本指出是哪个拼错了）。
    QJsonObject reply;
    reply["ok"] = false;
    reply["cmd"] = cmd;
    reply["error"] = Text::Cmd::kUnknownCmd;
    m_core->replyTo(reply, client);

}

} // namespace DeskMate
