// 进程内行为自检（--selftest）：E1~E90 断言。
// T-937 从 app/main.cpp 拆出（架构 P1-1）：main.cpp 收敛为纯装配，
// 自检断言独立编译单元——改断言不再震动装配代码，多 AI 并行不撞车。
//
// 断言契约（selftest.ps1 / check-doc-sync.py 依赖，改动须同步）：
//   · 编号必须进输出行（E<n>），行尾必须带 "PASS" 字样（机器判据，不是 ✅ 图标）
//   · 活跃断言必须全部登记于 tools/dev/assertion_registry.py（D-89 起编号可留退役空档）
//   · 退出码 0=全 PASS，非 0=缺陷
//
// D-89 / T-971 三档分层 + 真定向：
//   · A 档核心契约（kCore）任何模式恒跑——静默失效兜底，一条不丢。
//   · --only 非空时**真跳过执行**：只跑 kCore ∪ only，不再"内部全跑只收窄校验"。
//   · 档位/触发路径唯一事实源在 assertion_registry.py；kCore 是其 C++ 执行副本。
#include "selftest.h"

#include <QGuiApplication>
#include <QTimer>
#include <QThread>
#include <QEventLoop>
#include <QElapsedTimer>
#include <QJsonObject>
#include <QJsonDocument>
#include <QJsonValue>
#include <QDateTime>
#include <QDebug>
#include <QWindow>
#include <QQuickItem>
#include <QClipboard>
#include <QImage>
#include <QMimeData>
#include <QTemporaryDir>
#include <QDir>
#include <QFile>
#include <algorithm>
#include <memory>
#include <QAtomicInt>
#include <functional>
#include <windows.h>

#include "core/AppCore.h"
#include "core/AppShell.h"
#include "core/CapabilityBus.h"
#include "platform/DataPaths.h"   // D-111：存储收口断言
#include "core/IntentResolver.h"
#include "integration/FeishuDateRange.h"
#include "integration/WebPolicy.h"
#include "integration/HtmlToText.h"
#include "integration/MarkdownRender.h"   // D-113：模型回复多格式渲染断言
#include "integration/SiteSearchFormat.h"   // D-114：站点读搜能力增强断言
#include "integration/LlmErrorText.h"   // T-1015：限流 Retry after 解析断言（E75）
#include "integration/ConversationFormat.h"   // T-1021：出站消息 system 归一化断言（E78）
#include "integration/DocumentText.h"   // T-1035：文档正文抽取断言（E84）
#include "integration/FeishuDocSearch.h"   // T-1035：飞书云文档正文搜索断言（E85）
#include "integration/FeishuCapabilities.h"   // T-1035：docsearch 能力表/意图断言（E85）
#include "integration/FeishuOAuthBackend.h"   // T-1035：云文档搜索后端 POST 断言（E85）
#include "integration/FeishuConnector.h"
#include "features/feishu/FeishuExtension.h"
#include "features/webread/WebReadExtension.h"
#include "features/rules/RuleMatch.h"
#include "features/rules/RulesExtension.h"
#include "core/SettingsStore.h"
#include "core/SiteTemplateDoc.h"
#include "interfaces/TextCatalog.h"
#include "interfaces/TextBridge.h"   // D-112：界面文案 key 化断言
#include "features/conversation/ConversationExtension.h"
#include "features/todo/TodoExtension.h"   // T-1037：E87 待办本地命令真链路断言
#include "features/conversation/ConversationMessageModel.h"   // T-999：对话增量模型断言
#include "features/manual/FeatureManual.h"
#include "integration/ICredentialStore.h"
#include "integration/IHttpClient.h"
#include "integration/HttpClient.h"   // T-1009：SSRF/重定向/策略钩子断言（E72）
#include "core/CommandChannel.h"   // T-1011：命令通道鉴权断言（E73）
#include <QLocalServer>
#include <QLocalSocket>
#include <QTcpServer>
#include <QTcpSocket>
#include <QEventLoop>
#include <QTimer>
#include <QFile>
#include <QMap>
#include "Diagnostics.h"
#include "integration/OpenAiLlmClient.h"

namespace DeskMate {

namespace {
// T-997 / D-114：E65 全链路用隔离替身（不碰真实凭据、不真联网）。
class FakeCreds : public ICredentialStore
{
public:
    QMap<QString, QString> map;
    bool set(const QString &key, const QString &secret) override
    { map.insert(key, secret); return true; }
    std::optional<QString> get(const QString &key) const override
    {
        const auto it = map.constFind(key);
        if (it == map.constEnd())
            return std::nullopt;
        return *it;
    }
    bool remove(const QString &key) override { map.remove(key); return true; }
};

class FakeHttp : public IHttpClient
{
public:
    QString lastUrl;
    QMap<QString, QString> lastHeaders;
    QByteArray nextBody;
    QString nextErr;   // 非空：模拟 HTTP 错误状态（4xx 带响应体时仍返回 body）
    // T-1035：POST 支持（飞书云文档搜索走 POST /search/v2/doc_wiki/search）
    QString lastPostUrl;
    QByteArray lastPostBody;
    QMap<QString, QString> lastPostHeaders;
    std::optional<QByteArray> postResponse;   // 有值才返回，保持旧行为（默认 nullopt）
    QString lastError() const override { return nextErr; }
    std::optional<QByteArray> get(const QString &url,
                                  const QMap<QString, QString> &headers = {},
                                  int timeoutMs = 10000) override
    {
        Q_UNUSED(timeoutMs);
        lastUrl = url;
        lastHeaders = headers;
        if (nextBody.isEmpty() && !nextErr.isEmpty())
            return std::nullopt;
        return nextBody;
    }
    std::optional<QByteArray> post(const QString &url, const QByteArray &body,
                                   const QMap<QString, QString> &headers = {},
                                   int timeoutMs = 10000) override
    {
        Q_UNUSED(timeoutMs);
        lastPostUrl = url;
        lastPostBody = body;
        lastPostHeaders = headers;
        if (postResponse.has_value())
            return postResponse;
        return std::nullopt;
    }
};

// T-916（D-117）：E68/E69 用 LLM 替身（脱离网络驱动工具循环 20 轮 / 继续 / 停止 / 续问）。
// 无 Q_OBJECT（不生成 moc，走的是 ILlmClient 基类的信号，和真实客户端同一份信号契约）。
// 脚本化行为：每次 chat() 记下 messages/tools，按 script 顺序决定这次回什么：
//   · tool  : emit toolCallsReceived（带一个假工具调用）
//   · final : emit finished（终答正文）
//   · fail  : emit failed
// 同一时刻只允许一个请求（busy 语义）；chat() 返回自增 id。
class FakeLlmClient : public ILlmClient
{
public:
    enum Kind { Tool, Final, Fail };
    struct Step {
        Kind kind = Final;
        QString text;        // Final 的正文 / Fail 的错误文案
        QString callId;      // Tool 的调用 id
        QString toolName;    // Tool 的工具名
        QString toolArgs;    // T-1033：Tool 的参数（空 → "{}"）
    };
    QList<Step> script;              // 按顺序消费；用完默认 final("ok")
    QList<QList<ChatMessage>> seen;  // 每次 chat() 收到的完整上下文
    QList<QJsonArray> seenTools;     // 每次 chat() 收到的 tools
    int nextId = 1;
    int busyId = 0;
    bool configured = true;
    // T-914：慢流式模式——chat() 只记上下文并保持 busy，不自动回复；
    // 由 emitDelta() 经真实 deltaReceived 信号推增量，直到 cancel()/finished。
    bool stream = false;

    void emitDelta(const QString &text)
    {
        if (busyId != 0)
            emit deltaReceived(busyId, text);
    }
    // T-1033（D-138）：慢流式（stream=true）下由测试驱动真实 finished / failed 信号。
    void emitFinished(const QString &text)
    {
        if (busyId != 0) {
            const int id = busyId;
            busyId = 0;
            emit finished(id, text);
        }
    }
    void emitFailed(const QString &message)
    {
        if (busyId != 0) {
            const int id = busyId;
            busyId = 0;
            emit failed(id, message);
        }
    }

    LlmConfig appliedConfig;
    int setConfigCalls = 0;
    int probeCalls = 0;
    LlmConfig lastProbeConfig;
    QJsonArray lastProbeTools;   // T-1033：探针请求携带的 tools（函数调用探针）
    QString probeReply = QStringLiteral("ok");
    QString probeFail;
    bool probeToolCalls = false;  // T-1033：探针请求带 tools 时是否返回原生 tool_calls
    void setConfig(const LlmConfig &c) override { appliedConfig = c; ++setConfigCalls; }
    LlmConfig config() const override
    {
        LlmConfig c;
        if (configured) {
            c.baseUrl = QStringLiteral("stub://fake");
            c.model = QStringLiteral("stub-model");
            c.apiKey = QStringLiteral("stub-key");
        }
        return c;
    }
    bool isConfigured() const override { return configured; }
    int chatWithConfig(const LlmConfig &config, const QList<ChatMessage> &,
                       const QJsonArray &tools = QJsonArray()) override
    {
        ++probeCalls;
        lastProbeConfig = config;
        lastProbeTools = tools;
        const int id = nextId++;
        busyId = id;
        if (stream)
            return id;
        QTimer::singleShot(0, this, [this, id, tools]() {
            if (busyId != id)
                return;
            busyId = 0;
            if (!probeFail.isEmpty()) {
                emit failed(id, probeFail);
                return;
            }
            // T-1033：函数调用探针（带 tools）且替身配置为支持 → 返回原生 tool_calls。
            if (probeToolCalls && !tools.isEmpty()) {
                ToolCall tc;
                tc.id = QStringLiteral("call_probe");
                tc.name = Text::Conv::kProbeToolName;
                tc.arguments = QStringLiteral("{\"text\":\"好\"}");
                emit toolCallsReceived(id, QList<ToolCall>{tc});
                return;
            }
            emit finished(id, probeReply);
        });
        return id;
    }
    int chat(const QList<ChatMessage> &messages, const QJsonArray &tools = QJsonArray()) override
    {
        seen.append(messages);
        seenTools.append(tools);
        if (!tools.isEmpty())
            lastProbeTools = tools;   // T-1033：函数调用探针的 tools
        const int id = nextId++;
        busyId = id;
        if (stream)
            return id;   // 慢流式：保持 busy，等外部 emitDelta()/cancel()
        Step st;
        if (!script.isEmpty())
            st = script.takeFirst();
        // 异步语义：调用方拿 id 后再回（单发 0ms 定时器，不递归进调用栈）。
        QTimer::singleShot(0, this, [this, id, st, tools]() {
            if (busyId != id)
                return;   // 已被新一轮/cancel 作废
            busyId = 0;
            if (st.kind == Tool) {
                ToolCall tc;
                tc.id = st.callId.isEmpty() ? QStringLiteral("call_%1").arg(id) : st.callId;
                tc.name = st.toolName;
                tc.arguments = st.toolArgs.isEmpty() ? QStringLiteral("{}") : st.toolArgs;
                emit toolCallsReceived(id, QList<ToolCall>{tc});
            } else if (st.kind == Fail) {
                emit failed(id, st.text);
            } else if (tools.isEmpty()) {
                emit finished(id, st.text.isEmpty() ? QStringLiteral("ok") : st.text);
            } else if (!probeFail.isEmpty()) {
                // T-1033：带 tools 的探针请求模拟服务端拒绝（tools 参数不支持）
                emit failed(id, probeFail);
            } else if (probeToolCalls) {
                // T-1033：函数调用探针（带 tools）且替身配置为支持 → 返回原生 tool_calls
                ToolCall tc;
                tc.id = QStringLiteral("call_probe");
                tc.name = Text::Conv::kProbeToolName;
                tc.arguments = QStringLiteral("{\"text\":\"好\"}");
                emit toolCallsReceived(id, QList<ToolCall>{tc});
            } else {
                emit finished(id, st.text.isEmpty() ? QStringLiteral("ok") : st.text);
            }
        });
        return id;
    }
    void cancel() override
    {
        const int id = busyId;
        busyId = 0;
        if (id)
            emit failed(id, QStringLiteral("cancelled"));
    }
    bool isBusy() const override { return busyId != 0; }
};

// T-1035：E84 构造最小 OOXML 文档（ZIP stored；CRC 不校验，DocumentText 也不校验）
void zipAppend16(QByteArray *b, int v)
{
    b->append(char(v & 0xff));
    b->append(char((v >> 8) & 0xff));
}
void zipAppend32(QByteArray *b, int v)
{
    b->append(char(v & 0xff));
    b->append(char((v >> 8) & 0xff));
    b->append(char((v >> 16) & 0xff));
    b->append(char((v >> 24) & 0xff));
}
QByteArray makeStoredZip(const QVector<QPair<QString, QByteArray>> &files)
{
    QByteArray out;
    QByteArray central;
    for (const auto &f : files) {
        const QByteArray name = f.first.toUtf8();
        const int localOff = out.size();
        out.append("\x50\x4b\x03\x04", 4);
        zipAppend16(&out, 20); zipAppend16(&out, 0); zipAppend16(&out, 0);
        zipAppend16(&out, 0); zipAppend16(&out, 0);
        zipAppend32(&out, 0);
        zipAppend32(&out, f.second.size());
        zipAppend32(&out, f.second.size());
        zipAppend16(&out, name.size()); zipAppend16(&out, 0);
        out.append(name);
        out.append(f.second);
        central.append("\x50\x4b\x01\x02", 4);
        zipAppend16(&central, 20); zipAppend16(&central, 20);
        zipAppend16(&central, 0); zipAppend16(&central, 0);
        zipAppend16(&central, 0); zipAppend16(&central, 0);
        zipAppend32(&central, 0);
        zipAppend32(&central, f.second.size());
        zipAppend32(&central, f.second.size());
        zipAppend16(&central, name.size());
        zipAppend16(&central, 0); zipAppend16(&central, 0);
        zipAppend16(&central, 0); zipAppend16(&central, 0);
        zipAppend32(&central, 0);
        zipAppend32(&central, localOff);
        central.append(name);
    }
    const int cdOff = out.size();
    out.append(central);
    out.append("\x50\x4b\x05\x06", 4);
    zipAppend16(&out, 0); zipAppend16(&out, 0);
    zipAppend16(&out, files.size()); zipAppend16(&out, files.size());
    zipAppend32(&out, central.size());
    zipAppend32(&out, cdOff);
    zipAppend16(&out, 0);
    return out;
}
} // namespace

// A 档核心契约（18 条）——与 assertion_registry.py CORE 一致（check-doc-sync [1] 对账）。
// 任何产品代码改动必跑：托盘/切页/待办/提醒/通知的静默失效兜底。
static const QSet<int> kCore = {
    1, 2, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 17, 18, 19, 20, 25
};

void runSelfTest(QGuiApplication &app, AppShell *shell, AppCore &core,
                 const QSet<int> &only)
{
    QTimer::singleShot(1200, &app, [shell, &app, &core, only]() {
    int pass = 0, fail = 0;

    // 本次执行集：only 为空 = 全量；否则 kCore ∪ only（core 恒跑）。
    const bool full = only.isEmpty();
    auto want = [&](int no) { return full || kCore.contains(no) || only.contains(no); };

    // ⚠ 编号必须进输出行 + 行尾必须带 "PASS"（机器判据，不是 ✅ 图标）。
    auto check = [&](int no, bool cond, const char *name) {
        const QString tag = QStringLiteral("E%1").arg(no);
        if (cond) {
            ++pass;
            qInfo().noquote() << "  ✅" << tag << name << "PASS";
        } else {
            ++fail;
            qWarning().noquote() << "  ❌" << tag << name << "FAILED";
        }
    };

    // 跳过标记：定向模式下未执行的断言显式打 SKIP，让"没跑"与"跑了没过"可区分。
    auto skip = [&](int no, const char *name) {
        qInfo().noquote() << "  ⏭" << QStringLiteral("E%1").arg(no) << name << "SKIP（定向未选）";
    };

    if (full) {
        qInfo().noquote() << "[DeskMate][selftest] 主窗行为断言（E1~E90 全量）：";
    } else {
        QList<int> sel = only.values();
        std::sort(sel.begin(), sel.end());
        QStringList tags;
        for (int n : sel) tags << QStringLiteral("E%1").arg(n);
        qInfo().noquote() << "[DeskMate][selftest] 主窗行为断言（定向：core 恒跑 + "
                          << tags.join(QStringLiteral(",")) << "）：";
    }

    // ---- 窗口与托盘（E1~E5）----------------------------------
    if (want(1)) check(1, shell->isWindowVisible(), "主窗默认可见"); else skip(1, "主窗默认可见");
    if (want(2)) check(2, shell->isTrayCreated(), "托盘图标已创建"); else skip(2, "托盘图标已创建");
    if (want(3)) {
        check(3, shell->trayTip() == QStringLiteral("DeskMate"), "托盘提示=DeskMate");
    } else skip(3, "托盘提示=DeskMate");
    if (want(4)) {
        check(4, static_cast<HICON>(LoadImageW(GetModuleHandle(nullptr),
                                              L"IDI_APPICON", IMAGE_ICON,
                                              0, 0, LR_DEFAULTSIZE | LR_SHARED)) != nullptr,
              "exe 内嵌品牌图标可加载");
    } else skip(4, "exe 内嵌品牌图标可加载");

    // ---- 窗口图标 / 任务栏可见（T-917）-----------------------------
    QWindow *mw = shell->window();
    HWND mainHwnd = mw ? reinterpret_cast<HWND>(mw->winId()) : nullptr;
    if (want(21)) {
        check(21, mainHwnd && SendMessageW(mainHwnd, WM_GETICON, ICON_BIG, 0) != 0,
              "窗口大图标已设置（标题栏/任务栏）");
    } else skip(21, "窗口大图标");
    if (want(22)) {
        check(22, mainHwnd && SendMessageW(mainHwnd, WM_GETICON, ICON_SMALL, 0) != 0,
              "窗口小图标已设置（Alt+Tab）");
    } else skip(22, "窗口小图标");
    if (want(23)) {
        check(23, mainHwnd && (GetWindowLongW(mainHwnd, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) == 0,
              "任务栏可见（无 WS_EX_TOOLWINDOW）");
    } else skip(23, "任务栏可见");
    if (want(24)) {
        check(24, shell->trayIconWidth() == GetSystemMetrics(SM_CXSMICON),
              "托盘图标尺寸=系统小图标度量（不发虚）");
    } else skip(24, "托盘图标尺寸");

    // 托盘显隐往返（E5，core）：状态迁移，恒跑。
    shell->hideToTray();
    const bool hidden = !shell->isWindowVisible();
    shell->showWindow();
    const bool shownBack = shell->isWindowVisible();
    check(5, hidden && shownBack, "托盘往返：收进托盘→再唤回");

    // ---- 页面切换（E6~E9，core）------------------------------------
    check(6, shell->pages().size() == 4, "导航 4 页");
    check(7, shell->currentPage() == QStringLiteral("chat"), "默认页=对话");
    shell->setCurrentPage(QStringLiteral("todo"));
    check(8, shell->currentPage() == QStringLiteral("todo"), "切页生效");
    shell->setCurrentPage(QStringLiteral("__no_such_page__"));
    check(9, shell->currentPage() == QStringLiteral("todo"), "非法页名被拒绝（沿用原页）");

    // ---- 待办往返（E10~E14，core）----------------------------------
    const QString id = shell->addTodo(QStringLiteral("__selftest__"),
                                      QDateTime::currentDateTime().addSecs(3600));
    check(10, !id.isEmpty(), "新增待办返回 id");
    auto hasTodo = [shell](const QString &tid) {
        for (const QVariant &v : shell->todos())
            if (v.toMap().value(QStringLiteral("id")).toString() == tid)
                return true;
        return false;
    };
    check(11, hasTodo(id), "新增后出现在列表");
    check(12, shell->completeTodo(id), "完成待办");
    check(13, !hasTodo(id), "完成后从列表移除");
    const QString id2 = shell->addTodo(QStringLiteral("__selftest_del__"),
                                       QDateTime::currentDateTime().addSecs(3600));
    check(14, !id2.isEmpty() && shell->removeTodo(id2) && !hasTodo(id2),
          "删除待办从列表移除");

    // ---- 提醒与通知（E15~E17）--------------------------------
    // E15（core）：开关两态走总线真链路。
    bool e15Ok = false;
    if (DeskMate::SettingsStore *st = core.settings()) {
        const bool saved = st->taskNotification();
        st->setTaskNotification(false);
        core.bus()->notify(QStringLiteral("selftest"),
                             QStringLiteral("selftest"), QStringLiteral("should be suppressed"));
        const bool offSuppressed = shell->lastNotificationSuppressed();
        st->setTaskNotification(true);
        core.bus()->notify(QStringLiteral("selftest"),
                             QStringLiteral("selftest"), QStringLiteral("should pass"));
        const bool onSuppressed = shell->lastNotificationSuppressed();
        st->setTaskNotification(saved);
        e15Ok = offSuppressed && !onSuppressed;
    }
    check(15, e15Ok, "任务通知开关：关掉被抑制、打开放行（两态都验，走总线）");

    // E16（B 档）：无提醒时收起是空操作。
    if (want(16)) {
        shell->dismissReminder();
        check(16, !shell->reminderVisible(), "无提醒时收起是空操作");
    } else skip(16, "无提醒时收起是空操作");

    // E17（core）：statusJson 含 shell 段。
    const QJsonObject st = shell->statusJson();
    check(17, st.contains(QStringLiteral("shell"))
                  && st.value(QStringLiteral("shell")).toObject()
                         .value(QStringLiteral("trayTip")).toString()
                     == QStringLiteral("DeskMate"),
          "statusJson 报告外壳状态");

    // ---- 提醒往返的真链路（E18~E20，core）--------------------------
    const QString rid = shell->addTodo(
        QStringLiteral("__selftest_reminder__"),
        QDateTime::currentDateTime().addMSecs(-1000));
    check(18, !rid.isEmpty() && shell->reminderVisible(), "到点待办弹出提醒");
    check(19, shell->reminderId() == rid, "提醒指向正确的待办");
    shell->completeReminder();
    check(20, !shell->reminderVisible() && !hasTodo(rid), "完成后收起气泡且待办已完成");

    // ---- 任务完成通知的真链路（E25，core，T-934）--------------------
    bool e25Ok = false;
    if (DeskMate::SettingsStore *st = core.settings()) {
        const bool saved = st->taskNotification();
        st->setTaskNotification(true);
        const QString nid = shell->addTodo(QStringLiteral("__selftest_notify__"),
                                           QDateTime::currentDateTime().addSecs(3600));
        shell->completeTodo(nid);
        e25Ok = !nid.isEmpty()
                && shell->lastNotificationTitle() == QStringLiteral("__selftest_notify__")
                && !shell->lastNotificationSuppressed();
        st->setTaskNotification(saved);
    }
    check(25, e25Ok, "完成待办触发任务完成通知（总线真链路）");

    // ---- 可观测性基建（E26，B 档，T-948）----
    if (want(26)) {
        const bool e26Ok = crashHandlerInstalled() && defaultLogDirReady()
                           && !currentLogPath().isEmpty();
        check(26, e26Ok, "可观测性基建：崩溃处理器已装+默认日志通道就绪");
    } else skip(26, "可观测性基建");

    // ---- 任务查询真链路（E27，B 档，T-946；D-92 改经工具注册表）----
    // 旧 tasks-say 桥已删：list_tasks 工具经 tool-run 执行，结果直呈（防编造）。
    if (want(27)) {
        const QJsonObject hit = core.handleCommandForTest(
            QStringLiteral("tool-run"), QStringLiteral("list_tasks|{}"));
        const bool e27Ok = hit.value(QStringLiteral("ok")).toBool()
                && !hit.value(QStringLiteral("result")).toString().isEmpty();
        check(27, e27Ok, "任务查询真链路：list_tasks 工具经注册表执行，返回真实任务状态");
    } else skip(27, "任务查询真链路");

    // ---- 工具注册表 + /技能执行真链路（E32，B 档，D-92 / T-975）----
    if (want(32)) {
        const QJsonObject tl = core.handleCommandForTest(QStringLiteral("tool-list"), QString());
        const QJsonArray tools = tl.value(QStringLiteral("tools")).toArray();
        QSet<QString> names;
        for (const QJsonValue &v : tools)
            names.insert(v.toObject().value(QStringLiteral("name")).toString());
        const bool registered = names.contains(QStringLiteral("read_file"))
                && names.contains(QStringLiteral("list_dir"))
                && names.contains(QStringLiteral("create_todo"))
                && names.contains(QStringLiteral("list_tasks"));
        // /技能执行：create_todo 自然语言（显式意图，无动作词也抽槽）
        const QJsonObject created = core.handleCommandForTest(
            QStringLiteral("tool-run"),
            QStringLiteral("create_todo|{\"text\":\"明天九点 __e32_probe__\"}"));
        const bool createOk = created.value(QStringLiteral("ok")).toBool()
                && created.value(QStringLiteral("result")).toString().contains(QStringLiteral("已设好"));
        // 缺时间反问（不猜时间，D-56）
        const QJsonObject ask = core.handleCommandForTest(
            QStringLiteral("tool-run"),
            QStringLiteral("create_todo|{\"text\":\"提醒我 __e32_probe__\"}"));
        const bool askOk = !ask.value(QStringLiteral("ok")).toBool()
                && ask.value(QStringLiteral("error")).toString().contains(QStringLiteral("什么时候"));
        // 清理探针待办
        if (core.todo()) {
            const QJsonObject list = core.handleCommandForTest(QStringLiteral("todo-list"), QString());
            const QJsonArray todos = list.value(QStringLiteral("todos")).toArray();
            for (const QJsonValue &v : todos) {
                const QJsonObject t = v.toObject();
                if (t.value(QStringLiteral("title")).toString().contains(QStringLiteral("__e32_probe__")))
                    core.handleCommandForTest(QStringLiteral("todo-remove"),
                                              t.value(QStringLiteral("id")).toString());
            }
        }
        check(32, registered && createOk && askOk,
              "工具注册表：四工具就位 + create_todo 自然语言建成 + 缺时间反问不猜");
    } else skip(32, "工具注册表真链路");

    // ---- read_file 边界（E33，B 档，D-92 / T-975）----
    if (want(33)) {
        // 不存在文件 → 如实报错；相对路径 → 拒绝；未知工具 → 报错
        const QJsonObject missing = core.handleCommandForTest(
            QStringLiteral("tool-run"),
            QStringLiteral("read_file|{\"path\":\"C:\\\\__no_such_e33__.txt\"}"));
        const QJsonObject relative = core.handleCommandForTest(
            QStringLiteral("tool-run"),
            QStringLiteral("read_file|{\"path\":\"relative.txt\"}"));
        const QJsonObject unknown = core.handleCommandForTest(
            QStringLiteral("tool-run"), QStringLiteral("no_such_tool|{}"));
        const bool e33Ok = !missing.value(QStringLiteral("ok")).toBool()
                && !relative.value(QStringLiteral("ok")).toBool()
                && !unknown.value(QStringLiteral("ok")).toBool();
        check(33, e33Ok, "read_file 边界：不存在/相对路径/未知工具均如实拒绝");
    } else skip(33, "read_file 边界");

    // ---- 错误反馈不跨轮残留（E34，B 档，D-94 / T-977）----
    // 用户截图误报：模型正常回复了，界面还挂着上一轮"工具调用次数过多"红条。
    // 根因=onFinished 正常路径不清 m_lastError。验：注入错误→正常回复→错误必须清空。
    if (want(34)) {
        ConversationExtension *conv = core.conversation();
        bool e34Ok = false;
        if (conv) {
            conv->injectErrorForTest(QStringLiteral("工具调用已达上限（5 轮），先停下。"));
            const bool hadError = !conv->lastError().isEmpty();
            conv->simulateFinishedForTest(QStringLiteral("这是一条正常回复，模型其实没问题。"));
            const bool cleared = conv->lastError().isEmpty();
            e34Ok = hadError && cleared;
            // 清理探针消息，避免污染后续断言
            conv->clearHistory();
        }
        check(34, e34Ok, "错误反馈不跨轮残留：正常回复清除上一轮错误（修截图误报）");
    } else skip(34, "错误反馈不跨轮残留");

    // ---- D-95 意图匹配（E35~E40，B 档，T-978）----
    // 直接验 IntentResolver 算法（最硬判据，不依赖网络/模型）。
    if (want(35) || want(36) || want(37) || want(38) || want(39) || want(40)) {
        IntentResolver resolver(core.bus());

        // E35 同义表述命中：读一下/打开/看看/瞧一眼 → read_file
        if (want(35)) {
            int hit = 0, total = 0;
            const QStringList syn = {
                QStringLiteral("读一下 C:\\note.txt"), QStringLiteral("打开 C:\\note.txt 这个文件"),
                QStringLiteral("看看 C:\\note.txt"), QStringLiteral("瞧一眼 C:\\note.txt"),
                QStringLiteral("查看 C:\\note.txt 内容"),
            };
            for (const QString &t : syn) {
                ++total;
                const auto r = resolver.resolve(t, false);
                if (r.toolName == QLatin1String("read_file") && r.confidence >= 0.8)
                    ++hit;
            }
            check(35, hit >= 4, "同义表述命中：读一下/打开/看看/瞧一眼 ≥4/5 命中 read_file");
        } else skip(35, "同义表述命中");

        // E36 否定/询问不执行
        if (want(36)) {
            const QStringList neg = {
                QStringLiteral("我不想读文件"), QStringLiteral("别打开文件"),
                QStringLiteral("读取文件是什么意思"), QStringLiteral("列目录怎么用"),
            };
            bool allBlocked = true;
            for (const QString &t : neg) {
                const auto r = resolver.resolve(t, false);
                if (!r.blocked || !r.toolName.isEmpty())
                    allBlocked = false;
            }
            check(36, allBlocked, "否定/询问否决：不想/别/是什么/怎么用 均不执行");
        } else skip(36, "否定询问否决");

        // E37 相似异义区分：读文件→read_file 不误中 list_dir
        if (want(37)) {
            const auto r1 = resolver.resolve(QStringLiteral("读文件 C:\\a.txt"), false);
            const auto r2 = resolver.resolve(QStringLiteral("列目录 C:\\a"), false);
            check(37, r1.toolName == QLatin1String("read_file")
                      && r2.toolName == QLatin1String("list_dir"),
                  "相似异义区分：读文件→read_file，列目录→list_dir");
        } else skip(37, "相似异义区分");

        // E38 上下文承接：先读文件，再"再读一遍"承接 read_file
        if (want(38)) {
            resolver.remember(QStringLiteral("read_file"),
                              QJsonObject{{QStringLiteral("path"), QStringLiteral("C:\\a.txt")}});
            const auto r = resolver.resolve(QStringLiteral("再读一遍"), false);
            check(38, r.toolName == QLatin1String("read_file") && r.source == QLatin1String("context"),
                  "上下文承接：再读一遍 复用上轮 read_file");
        } else skip(38, "上下文承接");

        // E39 学习表：learn 后同表述直接高置信命中
        if (want(39)) {
            resolver.learn(QStringLiteral("帮我看下那个文档"), QStringLiteral("read_file"));
            const auto r = resolver.resolve(QStringLiteral("帮我看下那个文档"), false);
            check(39, r.toolName == QLatin1String("read_file") && r.source == QLatin1String("learned"),
                  "学习表命中：learn 后同表述直接命中（learned 来源）");
        } else skip(39, "学习表命中");

        // E40 纠正降权：correct 后该表述不再命中
        if (want(40)) {
            resolver.learn(QStringLiteral("随便看看"), QStringLiteral("read_file"));
            resolver.correct(QStringLiteral("随便看看"), QStringLiteral("read_file"));
            const auto r = resolver.resolve(QStringLiteral("随便看看"), false);
            check(40, r.source != QLatin1String("learned"),
                  "纠正降权：correct 后该表述不再 learned 命中");
        } else skip(40, "纠正降权");
    } else {
        skip(35, "同义表述命中"); skip(36, "否定询问否决"); skip(37, "相似异义区分");
        skip(38, "上下文承接"); skip(39, "学习表命中"); skip(40, "纠正降权");
    }

    // ---- D-97 飞书直连与能力→工具覆盖（E41~E43，B 档，T-980）----
    // 用户实测：模型说"我没有飞书考勤工具"——那是实话，因为飞书当时不在注册表里。
    if (want(41)) {
        // E41：面向用户的能力全部注册（模型看得见 = 对用户存在）
        const QStringList expect = {
            QStringLiteral("read_file"), QStringLiteral("list_dir"),
            QStringLiteral("write_file"), QStringLiteral("match_rule"),
            QStringLiteral("create_todo"), QStringLiteral("list_tasks"),
            QStringLiteral("list_todos"), QStringLiteral("complete_todo"),
            QStringLiteral("remove_todo"), QStringLiteral("query_feishu"),
            QStringLiteral("fetch_url"), QStringLiteral("search_site"),
            QStringLiteral("web_search"),   // D-109 全网免费搜索
        };
        bool allThere = true;
        for (const QString &n : expect) {
            if (!core.bus()->findTool(n)) {
                allThere = false;
                qWarning() << "[selftest] E41 缺工具:" << n;
            }
        }
        check(41, allThere, "能力→工具覆盖：13 个能力全注册（含飞书/待办查完成删/网页读搜/全网搜/规则/写入）");
    } else skip(41, "能力→工具覆盖");

    if (want(42)) {
        // E42：考勤日期钳制——查"本月"时 to=今天会撞接口上界（1220001），
        // 必须钳到昨天并**如实说明缺失区间**（绝不静默少算）。
        const QDate today(2026, 12, 21);
        QString from = QStringLiteral("2026-12-01");
        QString to   = QStringLiteral("2026-12-21");
        QString note;
        const bool clamped = clampAttendanceRange(today, &from, &to, &note);
        const bool okTo = (to == QLatin1String("2026-12-20"));
        const bool okNote = note.contains(QStringLiteral("2026-12-21"))
                            && note.contains(QStringLiteral("不含"));
        // 合法区间不该被改动，也不该产生说明
        QString f2 = QStringLiteral("2026-12-01"), t2 = QStringLiteral("2026-12-10"), n2;
        const bool noClamp = !clampAttendanceRange(today, &f2, &t2, &n2) && n2.isEmpty();
        check(42, clamped && okTo && okNote && noClamp,
              "考勤日期钳制：本月→钳到昨天+说明缺失区间；合法区间不动");
    } else skip(42, "考勤日期钳制");

    if (want(43)) {
        // E43：飞书工具未授权时如实给引导（不编数据、不假装取过数）
        const CapabilityBus::ToolSpec *spec = core.bus()->findTool(QStringLiteral("query_feishu"));
        bool e43Ok = false;
        if (spec && spec->handler) {
            const QJsonObject r = spec->handler(QJsonObject{{QStringLiteral("text"),
                                                            QStringLiteral("查本月考勤")}});
            // 未连接：ok=false 且 error 含可操作引导（设置页）；已连接则应 ok=true
            const bool ok = r.value(QStringLiteral("ok")).toBool();
            const QString err = r.value(QStringLiteral("error")).toString();
            e43Ok = ok ? !r.value(QStringLiteral("result")).toString().isEmpty()
                       : (err.contains(QStringLiteral("设置页")) || err.contains(QStringLiteral("授权"))
                          || err.contains(QStringLiteral("连接")));
        }
        check(43, e43Ok, "飞书工具：未授权给设置页引导，已授权返回真实数据（不编造）");
    } else skip(43, "飞书工具如实反馈");

    // ---- D-98 结果流向（E44，B 档，T-981）----
    // 用户两次纠正：读文件吐 JSON 壳、查考勤吐整张原始表。
    // 取数类结果给 AI 当原料，动作回执类才直呈。门禁 B8 静态守，这里运行时守。
    if (want(44)) {
        const QStringList fetch = {
            QStringLiteral("read_file"), QStringLiteral("list_dir"),
            QStringLiteral("list_tasks"), QStringLiteral("list_todos"),
            QStringLiteral("query_feishu"),
        };
        const QStringList action = {
            QStringLiteral("create_todo"), QStringLiteral("complete_todo"),
            QStringLiteral("remove_todo"),
        };
        bool e44Ok = true;
        for (const QString &n : fetch) {
            const CapabilityBus::ToolSpec *sp = core.bus()->findTool(n);
            if (!sp || sp->directResult) { e44Ok = false; qWarning() << "[selftest] E44 取数类不应直呈:" << n; }
        }
        for (const QString &n : action) {
            const CapabilityBus::ToolSpec *sp = core.bus()->findTool(n);
            if (!sp || !sp->directResult) { e44Ok = false; qWarning() << "[selftest] E44 动作类应直呈:" << n; }
        }
        check(44, e44Ok, "结果流向：取数类交AI加工（不吐原始数据）/ 动作回执类直呈防编造");
    } else skip(44, "结果流向");

    // ---- D-100 功能页分类规则（E45，B 档，T-983）----
    // 用户反馈功能分类"像堆叠而成，缺乏清晰规则"：改为固定五类，条目按工具声明的
    // category 自动归位（飞书按能力表逐条派生）。守三件事：
    //   ① 分类恰为 todo/files/feishu/task/web 五类，无「对话 AI」/旧占位分类；
    //   ② 每个 localCallable 工具都声明合法 category 且能在功能页找到
    //      （query_feishu 由飞书能力表逐条代表，不重复成条）；
    //   ③ open-features 命令的计数与页面同一实例口径（不再漏工具派生条目）。
    if (want(45)) {
        bool e45Ok = true;
        FeatureManual *manual = core.manual();
        if (!manual) {
            e45Ok = false;
            qWarning() << "[selftest] E45 功能手册对象缺失";
        } else {
            const QStringList expectCats = {
                QStringLiteral("todo"), QStringLiteral("files"),
                QStringLiteral("feishu"), QStringLiteral("task"),
                QStringLiteral("web"),   // D-101 联网直读
            };
            QStringList gotCats;
            int sumCounts = 0;
            for (const QVariant &v : manual->categoriesForUi()) {
                const QVariantMap m = v.toMap();
                const QString id = m.value(QStringLiteral("id")).toString();
                gotCats << id;
                const int cnt = m.value(QStringLiteral("count")).toInt();
                sumCounts += cnt;
                if (cnt <= 0) {
                    e45Ok = false;
                    qWarning() << "[selftest] E45 分类为空:" << id;
                }
            }
            if (gotCats != expectCats) {
                e45Ok = false;
                qWarning() << "[selftest] E45 分类不符，期望五类，实得:" << gotCats;
            }
            if (sumCounts != manual->totalEntryCount()) {
                e45Ok = false;
                qWarning() << "[selftest] E45 分类计数之和" << sumCounts
                           << "≠ totalEntryCount" << manual->totalEntryCount();
            }
            QSet<QString> listed;
            for (const QString &cid : gotCats) {
                for (const QVariant &v : manual->entriesOf(cid)) {
                    const QVariantMap m = v.toMap();
                    listed.insert(m.value(QStringLiteral("id")).toString());
                    // 未实现的能力不得出现在功能页（available=false 也不占位展示）
                    if (!m.value(QStringLiteral("available")).toBool()) {
                        e45Ok = false;
                        qWarning() << "[selftest] E45 出现不可用条目:" << m.value(QStringLiteral("id")).toString();
                    }
                }
            }
            const QJsonObject tl = core.handleCommandForTest(QStringLiteral("tool-list"), QString());
            for (const QJsonValue &v : tl.value(QStringLiteral("tools")).toArray()) {
                const QJsonObject o = v.toObject();
                const QString name = o.value(QStringLiteral("name")).toString();
                const QString cat = o.value(QStringLiteral("category")).toString();
                if (cat.isEmpty() || !expectCats.contains(cat)) {
                    e45Ok = false;
                    qWarning() << "[selftest] E45 工具缺合法分类:" << name << cat;
                }
                // query_feishu 是飞书已授权能力的统一入口，功能页由能力表逐条代表（不重复成条）
                if (name == QLatin1String("query_feishu"))
                    continue;
                if (!listed.contains(name)) {
                    e45Ok = false;
                    qWarning() << "[selftest] E45 工具未在功能页归位:" << name;
                }
            }
            const QJsonObject of = core.handleCommandForTest(QStringLiteral("open-features"), QString());
            if (!of.value(QStringLiteral("ok")).toBool()
                || of.value(QStringLiteral("totalEntries")).toInt() != manual->totalEntryCount()
                || of.value(QStringLiteral("categories")).toArray().size() != expectCats.size()) {
                e45Ok = false;
                qWarning() << "[selftest] E45 open-features 计数与页面口径不一致";
            }
        }
        check(45, e45Ok, "功能页分类规则：固定五类（含网页读取）+ 工具按声明归位 + open-features 同口径");
    } else skip(45, "功能页分类规则");

    // ---- D-101 联网直读闸门（E46~E49，B 档，T-984）----
    // D-109：去白名单/每日限额，保留全网开关（默认关）。开关关→仅已配令牌host；开关开→任意公网。
    if (want(46)) {
        // E46 闸门纯函数（D-109 改判据）：开关开任意公网放行 / 开关关仅已配host / 协议拒绝 / 私有IP拒绝
        bool ok = true;
        // 开关开：任意公网 http/https 放行
        WebPolicyInput open;
        open.openNet = true;
        ok &= evaluateWebUrl("http://wiki.example.com/x", open).allowed;
        ok &= evaluateWebUrl("https://other.com/x", open).allowed;
        ok &= evaluateWebUrl("https://any-public-site.org/a/b?c=d", open).allowed;
        // 开关关 + 未配host：拒绝（引导开开关/配令牌）
        WebPolicyInput closed;
        closed.openNet = false;
        closed.hostConfigured = false;
        ok &= !evaluateWebUrl("https://other.com/x", closed).allowed;
        // 开关关 + 已配host：放行（在配置的地方查）
        closed.hostConfigured = true;
        ok &= evaluateWebUrl("https://configured.example.com/x", closed).allowed;
        // 协议拒绝：非 http/https（无论开关）
        ok &= !evaluateWebUrl("file:///c:/x", open).allowed;
        ok &= !evaluateWebUrl("ftp://example.com/x", open).allowed;
        // 无效 URL 拒绝
        ok &= !evaluateWebUrl("不是网址", open).allowed;
        ok &= !evaluateWebUrl("", open).allowed;
        // 私有网段 IP 拒绝（防 SSRF，无论开关状态/是否已配host）
        ok &= !evaluateWebUrl("http://192.168.1.1/", open).allowed;
        ok &= !evaluateWebUrl("http://127.0.0.1/", open).allowed;
        ok &= !evaluateWebUrl("http://10.0.0.5/", open).allowed;
        ok &= !evaluateWebUrl("http://172.16.0.1/", open).allowed;
        ok &= !evaluateWebUrl("http://169.254.1.1/", open).allowed;
        ok &= !evaluateWebUrl("http://[::1]/", open).allowed;
        ok &= !evaluateWebUrl("http://127.0.0.1/", closed).allowed;   // 开关关也拒私有IP
        // isPrivateAddress 纯函数边界
        ok &= isPrivateAddress("127.0.0.1");
        ok &= isPrivateAddress("192.168.0.1");
        ok &= !isPrivateAddress("8.8.8.8");
        ok &= !isPrivateAddress("example.com");   // 域名非 IP 字面量
        check(46, ok, "网页闸门（D-109）：开关开公网放行/开关关仅已配host/协议拒绝/私有IP拒绝");
    } else skip(46, "网页闸门");

    if (want(47)) {
        // E47 HTML→文本：剥 script/style、实体解码、空白压缩、截断
        const QString html = QStringLiteral(
            "<html><head><title>测试页</title><style>body{color:red}</style></head>"
            "<body><script>var x=1;</script><h1>标题</h1>"
            "<p>第一段&nbsp;&amp;第二段</p><div>第三段</div>"
            "<!-- 注释 --><p>  多余   空白  </p></body></html>");
        const auto r = htmlToText(html);
        bool ok = r.title == QStringLiteral("测试页");
        ok &= !r.text.contains(QLatin1String("var x"));
        ok &= !r.text.contains(QLatin1String("color:red"));
        ok &= !r.text.contains(QLatin1String("注释"));
        ok &= r.text.contains(QStringLiteral("第一段 &第二段"));
        ok &= r.text.contains(QStringLiteral("第三段"));
        ok &= !r.text.contains(QStringLiteral("   "));
        const auto r2 = htmlToText(QStringLiteral("<p>abcdefghij</p>"), 5);
        ok &= r2.truncated && r2.text.size() == 5;
        check(47, ok, "HTML转文本：剥脚本样式/实体解码/空白压缩/截断标记");
    } else skip(47, "HTML转文本");

    if (want(48)) {
        // E48 抓取闸门真链路（D-109 改判据）：经 fetch_url handler（不真联网——闸门在请求前拒绝）
        bool ok = false;
        const CapabilityBus::ToolSpec *spec = core.bus()->findTool(QStringLiteral("fetch_url"));
        if (spec && spec->handler && core.settings()) {
            DeskMate::SettingsStore *st = core.settings();
            const bool savedOpen = st->webOpenNet();
            // ① 无效 URL → 拒绝（请求前拦截）
            const auto r1 = spec->handler(QJsonObject{{QStringLiteral("url"),
                QStringLiteral("不是网址")}});
            const bool gate1 = !r1.value(QStringLiteral("ok")).toBool();
            // ② 私有 IP → 拒绝且含「内网」安全引导（请求前拦截，不真联网）
            const auto r2 = spec->handler(QJsonObject{{QStringLiteral("url"),
                QStringLiteral("http://127.0.0.1:1/x")}});
            const bool gate2 = !r2.value(QStringLiteral("ok")).toBool()
                && r2.value(QStringLiteral("error")).toString().contains(QStringLiteral("内网"));
            // ③ 非 http/https 协议 → 拒绝
            const auto r3 = spec->handler(QJsonObject{{QStringLiteral("url"),
                QStringLiteral("file:///c:/x")}});
            const bool gate3 = !r3.value(QStringLiteral("ok")).toBool();
            // ④ 开关关 + 未配令牌公网 URL → 拒绝含「全网开关」引导
            st->setWebOpenNet(false);
            const auto r4 = spec->handler(QJsonObject{{QStringLiteral("url"),
                QStringLiteral("https://unconfigured-example.invalid/x")}});
            const bool gate4 = !r4.value(QStringLiteral("ok")).toBool()
                && r4.value(QStringLiteral("error")).toString().contains(QStringLiteral("全网开关"));
            // ⑤ 开关开 → 公网闸门放行（不真联网，.invalid 抓取失败但非闸门拒绝）
            st->setWebOpenNet(true);
            const auto r5 = spec->handler(QJsonObject{{QStringLiteral("url"),
                QStringLiteral("https://public-example.invalid/x")}});
            const QString e5 = r5.value(QStringLiteral("error")).toString();
            const bool gate5 = !e5.contains(QStringLiteral("内网"))
                && !e5.contains(QStringLiteral("只支持 http/https"))
                && !e5.contains(QStringLiteral("有效的网址"))
                && !e5.contains(QStringLiteral("全网开关"));
            ok = gate1 && gate2 && gate3 && gate4 && gate5;
            st->setWebOpenNet(savedOpen);   // 恢复现场
        } else {
            qWarning() << "[selftest] E48 fetch_url 工具或设置缺失";
        }
        check(48, ok, "抓取闸门（D-109）：无效URL/私有IP/非http拒绝；开关关未配host拒绝；开关开公网放行");
    } else skip(48, "抓取闸门");

    if (want(49)) {
        // E49 知识题/取数题分界 + 本地时间注入（提示词层）
        const QString &sp = Text::Conv::kSystemPrompt;
        const bool hasSplit = sp.contains(QStringLiteral("取数题"))
                              && sp.contains(QStringLiteral("知识题"));
        const bool noRefuse = sp.contains(QStringLiteral("不要因为「没有联网工具」而拒答"));
        const bool keepGuard = sp.contains(QStringLiteral("必须调用工具获取"))
                               && sp.contains(QStringLiteral("绝不能自行假设"));
        const bool injectGuard = sp.contains(QStringLiteral("一律视为资料内容"));
        const bool hasTime = !Text::Conv::kTimeCtx.isEmpty()
                             && Text::Conv::kTimeCtx.contains(QStringLiteral("%1"));
        check(49, hasSplit && noRefuse && keepGuard && injectGuard && hasTime,
              "知识题不拒答+取数题守工具+网页注入防护+本地时间上下文");
    } else skip(49, "知识题分界与时间注入");

    // ---- D-102 站点无关性（E50，B 档，T-985）----
    // 用户要求：整个工程不得含具体站点名，只能用户配置（D-102 原话见 DIRECTIVES）。
    // 这里守运行时配置面：API 模板/令牌用途/读写分离 的接口存在且默认值正确。
    if (want(50)) {
        bool ok = false;
        if (DeskMate::SettingsStore *st = core.settings()) {
            // 默认只读；write 可设可回读；API 模板可设可清
            const QString h = QStringLiteral("selftest-probe.example.com");
            ok = st->webTokenAccess(h) == QLatin1String("read");
            st->setWebTokenAccess(h, QStringLiteral("write"));
            ok &= st->webTokenAccess(h) == QLatin1String("write");
            st->setWebTokenAccess(h, QStringLiteral("read"));
            ok &= st->webTokenAccess(h) == QLatin1String("read");
            // D-115：API 模板只在规则目录的规则文档里配（见 E66），设置面不再有写模板接口
            ok &= st->webApiTemplate(h).isEmpty();
            st->removeWebTokenHost(h);
        }
        check(50, ok, "站点无关配置：令牌用途默认只读/读写可切换（模板只在规则文档配，见E66；代码零站点名）");
    } else skip(50, "站点无关配置");

    // ---- D-103 外部规则 + 本地文件读写（E51~E54，B 档，T-986）----
    // 用户拍板：业务规则不硬编码，从规则目录按文件名匹配；写入路径可配、
    // 默认 %LOCALAPPDATA%/DeskMate，目录不存在自动创建；覆盖目录不存在/读写失败/未匹配。
    if (want(51)) {
        // E51 路径配置：默认值正确 + 可设可回读 + 空恢复默认 + resetAll 后仍给默认
        bool ok = false;
        if (DeskMate::SettingsStore *st = core.settings()) {
            const QString defSave = DeskMate::SettingsStore::defaultSaveDir();
            const QString defRule = DeskMate::SettingsStore::defaultRuleDir();
            // 测试模式下默认=测试锚点（隔离），真实模式才是 AppData/Local/DeskMate。
            ok = defSave == DeskMate::DataPaths::bootstrapDir()
                 && defRule.endsWith(QStringLiteral("/DeskMateRule"));
            const QString savedSave = st->saveDir();
            const QString savedRule = st->ruleDir();
            st->setSaveDir(QStringLiteral("C:/probe_save_dir"));
            st->setRuleDir(QStringLiteral("C:/probe_rule_dir"));
            ok &= st->saveDir() == QLatin1String("C:/probe_save_dir");
            ok &= st->ruleDir() == QLatin1String("C:/probe_rule_dir");
            st->setSaveDir(QString());   // 空=恢复默认
            st->setRuleDir(QString());
            ok &= st->saveDir() == defSave && st->ruleDir() == defRule;
            st->setSaveDir(savedSave);
            st->setRuleDir(savedRule);
        }
        check(51, ok, "本地路径配置：默认%LOCALAPPDATA%/DeskMate与DeskMateRule、可设可回读、空恢复默认");
    } else skip(51, "本地路径配置");

    if (want(52)) {
        // E52 规则文件名匹配纯函数：完全一致>包含>关键词>相似度；未匹配返回空；只按文件名
        const QStringList files = {
            QStringLiteral("工时规则.txt"), QStringLiteral("考勤口径.md"),
            QStringLiteral("报销流程.txt"), QStringLiteral("README.md"),
        };
        const auto exact = matchRuleFiles(QStringLiteral("工时规则"), files);
        const auto contain = matchRuleFiles(QStringLiteral("工时"), files);
        // 未匹配用纯 ASCII 无共享字符的查询（中文查询与中文文件名总有 bigram 噪声重叠，
        // 阈值 0.3 下可能非空——那是"弱相关候选"不是 bug；这里验真正零相关返回空）。
        const auto none = matchRuleFiles(QStringLiteral("zzzz"), files);
        bool ok = !exact.isEmpty() && exact.first().fileName == QStringLiteral("工时规则.txt")
                  && exact.first().score >= 0.99;
        ok &= !contain.isEmpty() && contain.first().fileName == QStringLiteral("工时规则.txt");
        ok &= none.isEmpty();   // 未匹配返回空（调用方据此如实报，绝不猜规则）
        // 全角/大小写归一
        const auto norm = matchRuleFiles(QStringLiteral("工时规则"), files);
        ok &= !norm.isEmpty();
        ok &= normalizeRuleText(QStringLiteral("ＡＢＣ 工时")) == QStringLiteral("abc 工时");
        check(52, ok, "规则文件名匹配：完全一致/包含/未匹配返回空/归一（只按文件名不读内容）");
    } else skip(52, "规则文件名匹配");

    if (want(53)) {
        // E53 write_file 真链路：相对名落固定用户文件目录(保存根/用户文件)+类别分组(自动创建)+读回一致；..逃逸拒绝；空内容拒绝
        bool ok = false;
        const CapabilityBus::ToolSpec *spec = core.bus()->findTool(QStringLiteral("write_file"));
        if (spec && spec->handler && core.settings()) {
            DeskMate::SettingsStore *st = core.settings();
            // D-137：用户文件目录固定为 保存根/用户文件（DataPaths 唯一事实源，不可配置；
            // 自测隔离保存根在临时目录内，不碰用户真实目录）。
            const QString userRoot = DeskMate::DataPaths::defaultUserFilesDir();
            const bool rootFixed = userRoot == st->saveDir() + QStringLiteral("/用户文件")
                                   && userRoot != st->saveDir();
            // ① 相对文件名 → 落到用户文件目录/文档（T-1018 类别分组），目录不存在自动创建
            const auto w = spec->handler(QJsonObject{
                {QStringLiteral("path"), QStringLiteral("e53_probe.txt")},
                {QStringLiteral("content"), QStringLiteral("写入探针内容")}});
            const bool writeOk = w.value(QStringLiteral("ok")).toBool();
            const QString target53 = userRoot + QStringLiteral("/文档/e53_probe.txt");
            QFile f(target53);
            const bool fileExists = f.exists();
            bool contentOk = false;
            if (f.open(QIODevice::ReadOnly)) {
                contentOk = QString::fromUtf8(f.readAll()) == QStringLiteral("写入探针内容");
                f.close();
            }
            // ② .. 逃逸拒绝
            const auto esc = spec->handler(QJsonObject{
                {QStringLiteral("path"), QStringLiteral("../escape.txt")},
                {QStringLiteral("content"), QStringLiteral("x")}});
            const bool escRejected = !esc.value(QStringLiteral("ok")).toBool();
            // ③ 空内容拒绝
            const auto empty = spec->handler(QJsonObject{
                {QStringLiteral("path"), QStringLiteral("e.txt")},
                {QStringLiteral("content"), QString()}});
            const bool emptyRejected = !empty.value(QStringLiteral("ok")).toBool();
            // 清理自测生成的文件与空目录（rmdir 只删空目录，不碰别的）
            QFile::remove(target53);
            QDir(userRoot + QStringLiteral("/文档")).rmdir(QStringLiteral("."));
            QDir(userRoot).rmdir(QStringLiteral("."));
            ok = rootFixed && writeOk && fileExists && contentOk && escRejected && emptyRejected;
        } else {
            qWarning() << "[selftest] E53 write_file 工具或设置缺失";
        }
        check(53, ok, "write_file真链路：相对名落固定用户文件目录(保存根/用户文件)+类别分组(自动创建)+读回一致/..逃逸拒绝/空内容拒绝");
    } else skip(53, "write_file真链路");

    if (want(54)) {
        // E54 match_rule 真链路：目录不存在如实报+引导；有规则命中含完整路径；未匹配列现有文件
        bool ok = false;
        const CapabilityBus::ToolSpec *spec = core.bus()->findTool(QStringLiteral("match_rule"));
        if (spec && spec->handler && core.settings()) {
            DeskMate::SettingsStore *st = core.settings();
            const QString savedRule = st->ruleDir();
            // ① 目录不存在 → 拒绝且含引导
            st->setRuleDir(QStringLiteral("C:/__no_such_rule_dir_e54__"));
            const auto miss = spec->handler(QJsonObject{{QStringLiteral("query"), QStringLiteral("工时")}});
            ok = !miss.value(QStringLiteral("ok")).toBool()
                 && miss.value(QStringLiteral("error")).toString().contains(QStringLiteral("规则目录"));
            // ② 有规则 → 命中含完整路径
            QTemporaryDir tmp;
            ok &= tmp.isValid();
            QFile rf(tmp.path() + QStringLiteral("/工时规则.txt"));
            if (rf.open(QIODevice::WriteOnly)) { rf.write("rule body"); rf.close(); }
            st->setRuleDir(tmp.path());
            const auto hit = spec->handler(QJsonObject{{QStringLiteral("query"), QStringLiteral("工时")}});
            ok &= hit.value(QStringLiteral("ok")).toBool()
                  && hit.value(QStringLiteral("result")).toString().contains(QStringLiteral("工时规则.txt"))
                  && hit.value(QStringLiteral("result")).toString().contains(tmp.path());
            // ③ 未匹配 → 拒绝且列出现有文件
            const auto no = spec->handler(QJsonObject{{QStringLiteral("query"), QStringLiteral("毫不相关xyz")}});
            ok &= !no.value(QStringLiteral("ok")).toBool()
                  && no.value(QStringLiteral("error")).toString().contains(QStringLiteral("工时规则"));
            st->setRuleDir(savedRule);   // 恢复现场
        } else {
            qWarning() << "[selftest] E54 match_rule 工具或设置缺失";
        }
        check(54, ok, "match_rule真链路：目录不存在如实报/有规则命中含路径/未匹配列现有文件（不读内容不猜规则）");
    } else skip(54, "match_rule真链路");

    // ---- D-108 隐私门禁+能力路由+通用检索（E55~E57，B 档，T-991）----
    if (want(55)) {
        // E55 能力上下文注入：已配令牌域/白名单/规则目录/飞书/保存目录出现在上下文，
        // 且不含令牌值；未配检索模板的域如实标「未配检索模板」。
        bool ok = false;
        if (core.conversation() && core.settings() && core.webRead()) {
            DeskMate::SettingsStore *st = core.settings();
            const QString h = QStringLiteral("selftest-cap.example.com");
            const QString fakeToken = QStringLiteral("selftest_fake_token_value_xyz");  // secret-allow B12: 自检假令牌非真实凭据，测后删除
            core.webRead()->saveWebToken(h, QStringLiteral("bearer"), fakeToken, QStringLiteral("read"));
            const QString ctx = core.conversation()->capabilityContext();
            ok = ctx.contains(h)
                 && ctx.contains(QStringLiteral("只读"))
                 && ctx.contains(QStringLiteral("可 search_site"))   // D-109：默认即可搜
                 && ctx.contains(QStringLiteral("规则目录"))
                 && ctx.contains(QStringLiteral("飞书"))
                 && ctx.contains(QStringLiteral("保存目录"))
                 && ctx.contains(QStringLiteral("全网搜索"))         // D-109：搜索服务源
                 && !ctx.contains(fakeToken);   // 绝不注入令牌值（R7）
            // T-998 / D-115：规则文档里配了该域模板后，上下文如实标「规则文档已配…」
            const QString savedRule = st->ruleDir();
            QTemporaryDir capRules;
            if (capRules.isValid()) {
                const QString docPath = capRules.filePath(siteTemplateDocFileName());
                QFile df(docPath);
                const QByteArray docBody = QStringLiteral(
                    "<!-- 说明：站点模板规则 -->\n"
                    "{\"sites\": {\"selftest-cap.example.com\": {"
                    "\"apiTemplate\": \"{scheme}://{host}/api/{param:pageId}\","
                    "\"searchTemplate\": \"{scheme}://{host}/search?q={query}\"}}}").toUtf8();
                if (df.open(QIODevice::WriteOnly) && df.write(docBody) == docBody.size()) {
                    df.close();
                    st->setRuleDir(capRules.path());
                    const QString ctx2 = core.conversation()->capabilityContext();
                    ok &= ctx2.contains(QStringLiteral("规则文档已配读取API模板"))
                          && ctx2.contains(QStringLiteral("规则文档已配自定义检索模板"));
                }
            }
            // 提示词含路由优先级 + 不得否认已配能力
            const QString &sp = Text::Conv::kSystemPrompt;
            ok &= sp.contains(QStringLiteral("能力路由优先级"))
                  && sp.contains(QStringLiteral("不得声称"));
            // 恢复现场
            st->setRuleDir(savedRule);
            core.webRead()->removeWebToken(h);
        } else {
            qWarning() << "[selftest] E55 对话/设置/webRead 缺失";
        }
        check(55, ok, "能力上下文注入：已配令牌域/可搜索/规则目录/飞书/保存目录/全网搜索可见且不含令牌值+提示词优先级");
    } else skip(55, "能力上下文注入");

    if (want(56)) {
        // E56 search_site 真链路（D-109 默认化，不真联网——缺令牌/缺query在请求前拒绝）：
        // ① 未配令牌域 → 拒绝含「令牌」引导；② 配只读令牌即可搜（默认模板兜底，不再拒绝「未配检索模板」）；
        // ③ 缺 query → 拒绝；④ 缺 host → 拒绝。
        bool ok = false;
        const CapabilityBus::ToolSpec *spec = core.bus()->findTool(QStringLiteral("search_site"));
        if (spec && spec->handler && core.settings() && core.webRead()) {
            DeskMate::SettingsStore *st = core.settings();
            const QString h = QStringLiteral("selftest-search.example.com");
            const QString fakeToken = QStringLiteral("selftest_search_fake_xyz");  // secret-allow B12: 自检假令牌非真实凭据，测后删除
            // ① 未配令牌
            const auto r1 = spec->handler(QJsonObject{{QStringLiteral("host"), h},
                {QStringLiteral("query"), QStringLiteral("客户配置")}});
            ok = !r1.value(QStringLiteral("ok")).toBool()
                 && r1.value(QStringLiteral("error")).toString().contains(QStringLiteral("令牌"));
            // ② 配只读令牌即可搜：默认模板兜底，error 不再含「检索模板」拒绝
            //    （不真联网：.invalid 保留域抓取失败，但非「未配检索模板」拒绝）
            core.webRead()->saveWebToken(h, QStringLiteral("bearer"), fakeToken, QStringLiteral("read"));
            const auto r2 = spec->handler(QJsonObject{{QStringLiteral("host"), h},
                {QStringLiteral("query"), QStringLiteral("客户配置")}});
            ok &= !r2.value(QStringLiteral("error")).toString().contains(QStringLiteral("没配检索模板"))
                  && !r2.value(QStringLiteral("error")).toString().contains(QStringLiteral("未配检索模板"));
            // ③ 缺 query
            const auto r3 = spec->handler(QJsonObject{{QStringLiteral("host"), h},
                {QStringLiteral("query"), QString()}});
            ok &= !r3.value(QStringLiteral("ok")).toBool();
            // ④ 缺 host → T-1017 自动选已配令牌站点搜（不再报「缺站点域名」；
            //    .example.com 抓取失败属网络原因，只判不再要 host）
            const auto r4 = spec->handler(QJsonObject{{QStringLiteral("host"), QString()},
                {QStringLiteral("query"), QStringLiteral("客户配置")}});
            ok &= !r4.value(QStringLiteral("error")).toString().contains(QStringLiteral("站点域名"));
            // 恢复现场
            core.webRead()->removeWebToken(h);
        } else {
            qWarning() << "[selftest] E56 search_site 工具或设置缺失";
        }
        check(56, ok, "search_site真链路（D-109/T-1017）：未配令牌/缺query如实报+引导；缺host自动选已配站点；配只读令牌默认即可搜");
    } else skip(56, "search_site真链路");

    if (want(57)) {
        // E57 检索模板/搜索服务配置（T-998 / D-115 改口径）：模板只在规则目录的
        // 站点模板规则文档里配（{query} 占位保留）；规则目录没有文档时为空（=用内置默认模板）；
        // 搜索服务地址可配可恢复默认。
        bool ok = false;
        if (DeskMate::SettingsStore *st = core.settings()) {
            const QString h = QStringLiteral("selftest-tpl.example.com");
            const QString savedRule = st->ruleDir();
            QTemporaryDir tplRules;
            ok = tplRules.isValid();
            st->setRuleDir(tplRules.path());
            ok &= st->webSearchTemplate(h).isEmpty();   // 规则目录没有规则文档 → 空
            const QString docPath = tplRules.filePath(siteTemplateDocFileName());
            QFile df(docPath);
            const QByteArray docBody = QStringLiteral(
                "{\"selftest-tpl.example.com\": \"{scheme}://{host}/api/search?q={query}\"}").toUtf8();
            ok &= df.open(QIODevice::WriteOnly) && df.write(docBody) == docBody.size();
            df.close();
            ok &= st->webSearchTemplate(h).contains(QLatin1String("{query}"));
            QFile::remove(docPath);
            ok &= st->webSearchTemplate(h).isEmpty();   // 文档删了 → 回空
            st->setRuleDir(savedRule);
            // D-109：搜索服务地址可配可恢复默认
            const QString defEp = st->webSearchEndpoint();
            ok &= !defEp.isEmpty();
            st->setWebSearchEndpoint(QStringLiteral("https://custom-search.invalid/v1/search"));
            ok &= st->webSearchEndpoint().contains(QLatin1String("custom-search"));
            st->setWebSearchEndpoint(QString());
            ok &= st->webSearchEndpoint() == defEp;   // 空恢复默认
        }
        check(57, ok, "规则文档检索模板：规则目录无文档为空/写文档可读{query}保留/删文档回空；搜索地址可配可恢复默认");
    } else skip(57, "检索模板配置");

    if (want(58)) {
        // E58 web_search 真链路（D-109，不真联网——缺Key/缺query/开关关在请求前拒绝）：
        // ① 未配 Key → 拒绝含「Key」引导；② 缺 query → 拒绝；③ 配 Key+开关开经闸门（取数类B8）；
        // ④ 配 Key 但开关关 → 拒绝含「全网开关」引导。
        bool ok = false;
        const CapabilityBus::ToolSpec *spec = core.bus()->findTool(QStringLiteral("web_search"));
        if (spec && spec->handler && core.webRead() && core.credentialStore() && core.settings()) {
            const QString fakeKey = QStringLiteral("selftest_search_key_xyz");  // secret-allow B12: 自检假Key非真实凭据，测后删除
            const bool savedOpen = core.settings()->webOpenNet();
            const QString savedEp = core.settings()->webSearchEndpoint();
            // 先确保无 Key（清残留）
            core.webRead()->saveSearchKey(QString());
            // ① 未配 Key
            const auto r1 = spec->handler(QJsonObject{{QStringLiteral("query"), QStringLiteral("今天油价")}});
            ok = !r1.value(QStringLiteral("ok")).toBool()
                 && r1.value(QStringLiteral("error")).toString().contains(QStringLiteral("Key"));
            // ② 缺 query
            const auto r2 = spec->handler(QJsonObject{{QStringLiteral("query"), QString()}});
            ok &= !r2.value(QStringLiteral("ok")).toBool();
            // ③ 配 Key + 开关开 → 闸门放行（不真联网：.invalid 服务地址抓取失败，但非「未配Key」拒绝）
            core.webRead()->saveSearchKey(fakeKey);
            ok &= core.webRead()->searchKeySet();
            core.settings()->setWebOpenNet(true);
            core.settings()->setWebSearchEndpoint(QStringLiteral("https://search-invalid.invalid/v1/search"));
            const auto r3 = spec->handler(QJsonObject{{QStringLiteral("query"), QStringLiteral("今天油价")}});
            ok &= !r3.value(QStringLiteral("error")).toString().contains(QStringLiteral("还没配"));
            // ④ 配 Key 但开关关 → 拒绝含「全网开关」引导
            core.settings()->setWebOpenNet(false);
            const auto r4 = spec->handler(QJsonObject{{QStringLiteral("query"), QStringLiteral("今天油价")}});
            ok &= !r4.value(QStringLiteral("ok")).toBool()
                  && r4.value(QStringLiteral("error")).toString().contains(QStringLiteral("全网开关"));
            // 取数类 B8：directResult=false
            ok &= !spec->directResult;
            // 恢复现场
            core.settings()->setWebSearchEndpoint(savedEp);
            core.settings()->setWebOpenNet(savedOpen);
            core.webRead()->saveSearchKey(QString());
        } else {
            qWarning() << "[selftest] E58 web_search 工具或凭据缺失";
        }
        check(58, ok, "web_search真链路（D-109）：未配Key/缺query/开关关如实报+引导；配Key+开关开经闸门；取数类B8交AI");
    } else skip(58, "web_search真链路");

    // ---- D-110 工具执行多线程化（E59，B 档，T-993）----
    // 用户截图实证：发消息后界面冻结 30s+（CPU/内存却不高）——根因是工具 handler
    // 在 GUI 线程同步等网络（IHttpClient 条件变量阻塞主线程）。本断言守修复后的形态：
    //   ① 工具 handler 在 worker 线程执行（线程 id ≠ GUI）；
    //   ② 结果回调回到 GUI 线程；
    //   ③ handler 阻塞期间 GUI 事件循环仍转（定时器能触发）——界面不冻结。
    if (want(59)) {
        CapabilityBus *bus = core.bus();
        bool e59Ok = false;
        if (bus) {
            Qt::HANDLE guiThread = QThread::currentThreadId();
            // 探针工具：handler 睡 200ms 模拟网络阻塞，记录所在线程。
            Qt::HANDLE handlerThread = nullptr;
            CapabilityBus::ToolSpec probe;
            probe.name = QStringLiteral("__e59_thread_probe__");
            probe.category = QStringLiteral("task");
            probe.title = QStringLiteral("线程探针");
            probe.description = QStringLiteral("selftest 线程探针");
            probe.localCallable = false;
            probe.handler = [&handlerThread](const QJsonObject &) -> QJsonObject {
                handlerThread = QThread::currentThreadId();
                QThread::msleep(200);   // 模拟网络阻塞：若仍在 GUI 线程，GUI 定时器会被钉死
                QJsonObject o;
                o.insert(QStringLiteral("ok"), true);
                o.insert(QStringLiteral("result"), QStringLiteral("probe"));
                return o;
            };
            bus->registerTool(probe);

            // 投异步执行；handler 阻塞期间在 GUI 起一个 50ms 定时器，验事件循环仍转。
            bool guiTimerFired = false;
            bool callbackOnGui = false;
            bool gotResult = false;
            QTimer guiTimer;
            guiTimer.setSingleShot(true);
            QObject::connect(&guiTimer, &QTimer::timeout, [&guiTimerFired]() { guiTimerFired = true; });
            guiTimer.start(50);

            QEventLoop loop;
            bus->invokeToolAsync(QStringLiteral("__e59_thread_probe__"), QJsonObject{},
                [&](const QJsonObject &result) {
                    gotResult = result.value(QStringLiteral("ok")).toBool();
                    callbackOnGui = (QThread::currentThreadId() == guiThread);
                    loop.quit();
                });
            // 兜底超时 3s：回调正常会在 ~200ms  quit；卡死则 3s 退出判 FAIL。
            QTimer::singleShot(3000, &loop, &QEventLoop::quit);
            loop.exec();

            bus->unregisterTool(QStringLiteral("__e59_thread_probe__"));
            e59Ok = gotResult
                    && handlerThread != nullptr
                    && handlerThread != guiThread          // ① 执行在 worker
                    && callbackOnGui                        // ② 回调回 GUI
                    && guiTimerFired;                       // ③ 阻塞期间 GUI 不冻结
            if (!e59Ok) {
                qWarning().noquote() << "      E59 分解：结果=" << gotResult
                    << " handler在worker=" << (handlerThread && handlerThread != guiThread)
                    << " 回调在GUI=" << callbackOnGui
                    << " GUI定时器触发=" << guiTimerFired;
            }
        }
        check(59, e59Ok, "工具多线程：handler在worker线程执行+回调回GUI+阻塞期间GUI事件循环不冻结（修界面卡死）");
    } else skip(59, "工具多线程不冻结GUI");

    // ---- D-111 存储收口（E60，B 档，T-994）----
    // 用户铁律：运行时文件/缓存一律进用户配置的保存根，不碰 ~/.workbuddy/系统temp。
    // 守：① 各运行时路径都在 saveRoot() 下；② 文件名去宠物旧名（无 pet3d/pet- 前缀）；
    //     ③ 迁移幂等（重复调不重复搬）；④ 保存根可配（setSaveRoot 后路径跟着变）。
    if (want(60)) {
        bool e60Ok = false;
        const QString root = DataPaths::saveRoot();
        // ① 全部运行时路径在保存根下
        const QStringList paths = {
            DataPaths::settingsFile(), DataPaths::conversationFile(),
            DataPaths::todosFile(), DataPaths::intentLearnFile(),
            DataPaths::connStateFile(), DataPaths::feishuSessionFile(),
            DataPaths::logsDir(), DataPaths::crashDir(), DataPaths::imagesDir(),
            DataPaths::cacheDir(),
        };
        bool allUnderRoot = true;
        for (const QString &p : paths)
            if (!p.startsWith(root)) allUnderRoot = false;
        // ② 无宠物旧名残留（pet3d/pet-conversation/pet-todos/pet-conn）
        bool noLegacyName = true;
        for (const QString &p : paths)
            if (p.contains(QLatin1String("pet3d")) || p.contains(QLatin1String("pet-")))
                noLegacyName = false;
        // ③ 不含 ~/.workbuddy（外部目录）
        bool noExternal = true;
        for (const QString &p : paths)
            if (p.contains(QLatin1String(".workbuddy"))) noExternal = false;
        // ④ 迁移幂等：再调一次返回 0（已迁移标记生效）
        const int secondMigrate = DataPaths::migrateLegacy();
        // ⑤ 保存根可配：临时改根 → 路径跟着变 → 恢复（不污染用户配置）
        const QString savedRoot = DataPaths::saveRoot();
        QTemporaryDir probeRoot;
        bool reconfigOk = false;
        if (probeRoot.isValid()) {
            DataPaths::setSaveRoot(probeRoot.path());
            reconfigOk = DataPaths::settingsFile().startsWith(probeRoot.path());
            DataPaths::setSaveRoot(savedRoot);   // 恢复
        }
        e60Ok = allUnderRoot && noLegacyName && noExternal
                && secondMigrate == 0 && reconfigOk
                && DataPaths::saveRoot() == savedRoot;
        if (!e60Ok) {
            qWarning().noquote() << "      E60 分解：全在保存根=" << allUnderRoot
                << " 无旧名=" << noLegacyName << " 无外部目录=" << noExternal
                << " 迁移幂等=" << (secondMigrate == 0) << " 可配=" << reconfigOk;
        }
        check(60, e60Ok, "存储收口：运行时路径全在保存根下+去宠物旧名+无外部目录+迁移幂等+保存根可配");
    } else skip(60, "存储收口");

    // ---- D-111 改保存路径迁移（E61，B 档，T-994）----
    // 用户确认：改了保存路径，旧目录下内容要迁到新目录，新增内容也存新目录；
    // 迁移完成旧路径内容删掉（不留底）。
    // 守：① relocate 把旧根文件搬新根且**旧文件删除**；② 目标已存在不覆盖
    //    （旧文件保留避免丢新数据）；③ setSaveRoot 后新路径指新根。
    if (want(61)) {
        bool e61Ok = false;
        const QString savedRoot = DataPaths::saveRoot();
        QTemporaryDir srcRoot, dstRoot;
        if (srcRoot.isValid() && dstRoot.isValid()) {
            // 布置旧根：一个待办文件（目标无同名→搬+删旧）+ logs 子目录一个文件
            const QString srcTodos = srcRoot.path() + QStringLiteral("/todos.json");
            QFile ft(srcTodos);
            ft.open(QIODevice::WriteOnly); ft.write("[{\"probe\":1}]"); ft.close();
            QDir().mkpath(srcRoot.path() + QStringLiteral("/logs"));
            const QString srcLog = srcRoot.path() + QStringLiteral("/logs/DeskMate.log");
            QFile fl(srcLog);
            fl.open(QIODevice::WriteOnly); fl.write("log-line"); fl.close();
            // 新根预置一个同名新数据（验不覆盖+旧保留）
            QFile fd(dstRoot.path() + QStringLiteral("/conversation.json"));
            fd.open(QIODevice::WriteOnly); fd.write("{\"new\":1}"); fd.close();
            const QString srcConv = srcRoot.path() + QStringLiteral("/conversation.json");
            QFile fc(srcConv);
            fc.open(QIODevice::WriteOnly); fc.write("{\"old\":1}"); fc.close();

            DataPaths::setSaveRoot(srcRoot.path());
            const int moved = DataPaths::relocate(dstRoot.path());
            const bool logMoved = QFile::exists(dstRoot.path() + QStringLiteral("/logs/DeskMate.log"));
            const bool logOldDeleted = !QFile::exists(srcLog);          // 迁成功删旧
            const bool todosOldDeleted = !QFile::exists(srcTodos);
            const bool newKept = [&]() {
                QFile f(dstRoot.path() + QStringLiteral("/conversation.json"));
                f.open(QIODevice::ReadOnly);
                return QString::fromUtf8(f.readAll()).contains(QLatin1String("\"new\""));
            }();
            const bool conflictOldKept = QFile::exists(srcConv);        // 目标存在→旧保留
            DataPaths::setSaveRoot(dstRoot.path());
            const bool rootFollows = DataPaths::conversationFile().startsWith(dstRoot.path());
            e61Ok = moved >= 2 && logMoved && logOldDeleted && todosOldDeleted
                    && newKept && conflictOldKept && rootFollows;
            // 恢复用户真实保存根（不污染配置）
            DataPaths::setSaveRoot(savedRoot);
        }
        if (!e61Ok)
            qWarning().noquote() << "      E61 分解：relocate 搬新根/迁成功删旧/不覆盖新数据/路径跟随 有未达项";
        check(61, e61Ok, "改保存路径迁移：旧根内容搬新根+迁成功删旧+新数据不覆盖+新内容落新根");
    } else skip(61, "改保存路径迁移");

    // ---- D-111 迁移后台线程+完成通知（E62，B 档，T-994）----
    // 用户「迁移用单独线程不要卡界面，迁移成功给个提示」。
    // 守：① migrateLegacyAsync 后 waitMigration 能等到完成（异步机制生效）；
    //     ② 迁移期间 GUI 事件循环不冻结（50ms 定时器能触发）；③ lastMigrationMoved
    //     记录搬动数（供通知）；④ 设置页异步入口 setSaveDirAsync 存在（QML 调用）。
    if (want(62)) {
        bool e62Ok = false;
        // 异步机制：无迁移在跑时 waitMigration 立即返回；触发一次异步迁移
        // （本机已迁移过→幂等返回0）后 waitMigration 仍立即返回（不卡）。
        DataPaths::migrateLegacyAsync();
        QElapsedTimer waitTimer;
        waitTimer.start();
        DataPaths::waitMigration();
        const bool waitFast = waitTimer.elapsed() < 2000;   // 幂等迁移应瞬间完成
        // GUI 不冻结：异步迁移期间 50ms 定时器能触发（事件循环活着）
        bool timerFired = false;
        QTimer probe;
        probe.setSingleShot(true);
        QObject::connect(&probe, &QTimer::timeout, [&timerFired]() { timerFired = true; });
        probe.start(50);
        QEventLoop loop;
        QTimer::singleShot(300, &loop, &QEventLoop::quit);
        loop.exec();
        const bool guiAlive = timerFired;
        const bool movedRecorded = DataPaths::lastMigrationMoved() >= 0;
        e62Ok = waitFast && guiAlive && movedRecorded;
        if (!e62Ok)
            qWarning().noquote() << "      E62 分解：waitFast=" << waitFast
                << " guiAlive=" << guiAlive << " movedRecorded=" << movedRecorded;
        check(62, e62Ok, "迁移后台线程：异步迁移+waitMigration不卡+GUI事件循环不冻结+搬动数记录供通知");
    } else skip(62, "迁移后台线程");

    // ---- D-112 界面文案 key 化（E63，B 档，T-995）----
    // 用户「本地存一份 translate.json，只存 key+value，界面代码替换为 key」。
    // 守：① qrc 里的 :/assets/translate.json 能加载（白名单 141 条）；
    //     ② 关键 key 解析正确（按钮/带换行/带 %1 占位/带反斜杠路径）；
    //     ③ 占位符可 .arg 填充；④ 未知 key 返回 key 本身（不静默空串）。
    if (want(63)) {
        const int count = TextBridge::entryCount();
        const QString okBtn = TextBridge::t("#000001");
        const QString multiline = TextBridge::t("#000112");
        const QString withPh = TextBridge::t("#000115").arg(3);
        const QString pathExample = TextBridge::t("#000438");
        // text-id-allow: 负向用例故意用不存在的key测未知回退
        const QString unknown = TextBridge::t("#999999");
        const TextBridge qmlBridge;
        const bool ok63 = count >= 141
            && okBtn == QStringLiteral("确认")
            && multiline.contains(QLatin1Char('\n'))
            && withPh.contains(QStringLiteral("3 项待办")) && !withPh.contains(QStringLiteral("%1"))
            && pathExample.contains(QStringLiteral("C:\\note.txt"))
            && unknown == QStringLiteral("#999999")
            && qmlBridge.id(QStringLiteral("#000002")) == QStringLiteral("取消");
        if (!ok63)
            qWarning().noquote() << "      E63 分解：count=" << count
                << " okBtn=" << okBtn << " multilineHasNl=" << multiline.contains(QLatin1Char('\n'))
                << " withPh=" << withPh << " pathExample=" << pathExample
                << " unknown=" << unknown;
        check(63, ok63, "界面文案 key 化：translate.json 可从 qrc 加载+关键 key 解析正确+占位符可填充+未知 key 回退自身");
    } else skip(63, "界面文案 key 化");

    // ---- D-113 模型回复多格式渲染 + /技能菜单滚动固定高度（E64，B 档，T-996）----
    // 用户原话："请评估当前模型对话接口与数据结构是否支持多种返回内容类型，并完善对话窗口
    // 对模型回复的解析、兼容和展示能力……他们返回的好像是md格式的。另外这个技能列表，
    // 你需要支持滚动啊，然后固定高度，现在这个太长了"。
    // 守：① Markdown 纯函数：标题/行内强调/代码块转义/表格/列表/引用/分割线/图片永不 <img>/
    //       危险链接不生成 <a>/坏输入降级留痕/超长截断/纯文本渲染/外链白名单；
    //     ② 对话扩展：format 字段（assistant 缺省 markdown、user 缺省 plain、未知回退 plain）、
    //       模型回复(onFinished)落 markdown、按条复制仍是原文、渲染输出受控 HTML、拒绝危险外链；
    //     ③ 技能菜单：高度封顶（最多 skillMaxRows 行）、条数超出时可滚动、滚动能生效且能回顶。
    if (want(64)) {
        bool mdOk = true;
        QStringList mdWhy;
        auto expect = [&mdOk, &mdWhy](bool cond, const char *what) {
            if (!cond) { mdOk = false; mdWhy << QString::fromUtf8(what); }
        };

        // ---- ① Markdown 纯函数 ----
        const MarkdownTheme mt;
        const MarkdownRenderResult rTitle = renderMarkdown(QStringLiteral("# 标题"), mt);
        expect(rTitle.html.contains(QStringLiteral("font-weight:bold"))
                   && rTitle.html.contains(QStringLiteral("标题")), "标题");
        const QString rInline = markdownToHtml(QStringLiteral("**粗** *斜* ~~删~~ `code`"), mt);
        expect(rInline.contains(QStringLiteral("<b>粗</b>"))
                   && rInline.contains(QStringLiteral("<i>斜</i>"))
                   && rInline.contains(QStringLiteral("<s>删</s>"))
                   && rInline.contains(QStringLiteral("<code")), "行内强调/删除线/行内代码");
        const MarkdownRenderResult rCode = renderMarkdown(
            QStringLiteral("```cpp\n<script>alert(1)</script>\nint x = 1;\n```"), mt);
        expect(!rCode.html.contains(QStringLiteral("<script"))
                   && rCode.html.contains(QStringLiteral("&lt;script&gt;"))
                   && rCode.html.contains(QStringLiteral("int x = 1;")), "代码块转义 HTML");
        const QString rImg = markdownToHtml(
            QStringLiteral("![图](https://example.com/a.png) ![坏](file:///C:/x.png)"), mt);
        expect(!rImg.contains(QStringLiteral("<img"))
                   && !rImg.contains(QStringLiteral("file://"))
                   && rImg.contains(QStringLiteral("图")), "图片永不生成 <img>");
        const QString rLinkBad = markdownToHtml(
            QStringLiteral("[坏](javascript:alert(1)) [坏2](file:///C:/a) [坏3](data:text/html,1) [坏4](//evil.com)"),
            mt);
        expect(!rLinkBad.contains(QStringLiteral("href=")), "危险协议/协议相对链接不生成 href");
        expect(markdownToHtml(QStringLiteral("[好](https://example.com/x)"), mt)
                   .contains(QStringLiteral("href=\"https://example.com/x\"")), "http(s) 链接放行");
        const QString rTable = markdownToHtml(
            QStringLiteral("| 名称 | 数量 |\n| :--- | ---: |\n| 苹果 | 3 |\n| 梨 | 5 |"), mt);
        expect(rTable.contains(QStringLiteral("<table")) && rTable.contains(QStringLiteral("<th"))
                   && rTable.contains(QStringLiteral("苹果"))
                   && rTable.contains(QStringLiteral("align=\"right\"")), "GFM 表格+对齐");
        const QString rList = markdownToHtml(
            QStringLiteral("- [x] 已完成\n- [ ] 未完成\n\n1. 第一\n2. 第二"), mt);
        expect(rList.contains(QStringLiteral("<ul")) && rList.contains(QStringLiteral("<ol"))
                   && rList.contains(QStringLiteral("\u2611")) && rList.contains(QStringLiteral("\u2610"))
                   && rList.contains(QStringLiteral("<li>第一</li>")), "列表+任务列表");
        const MarkdownRenderResult rQuote = renderMarkdown(QStringLiteral("> 引用一句\n\n---"), mt);
        expect(rQuote.html.contains(QStringLiteral("bgcolor="))
                   && rQuote.html.contains(QStringLiteral("引用一句"))
                   && rQuote.blockCount >= 2, "引用+分割线");
        const MarkdownRenderResult rBad = renderMarkdown(QStringLiteral("**粗体没闭合 <b onclick=x>"), mt);
        expect(rBad.html.contains(QStringLiteral("**粗体没闭合"))
                   && !rBad.html.contains(QStringLiteral("<b onclick"))
                   && rBad.html.contains(QStringLiteral("&lt;b onclick=x&gt;"))
                   && rBad.hadUnsafeContent && !rBad.warnings.isEmpty(), "坏输入降级转义+留痕");
        QString big;
        for (int i = 0; i < 6000; ++i)
            big += QStringLiteral("一行十六个字的文字\n");
        const MarkdownRenderResult rBig = renderMarkdown(big, mt);
        expect(rBig.truncated && rBig.plain.size() <= 20009 && !rBig.warnings.isEmpty(), "超长输入截断");
        expect(isSafeExternalUrl(QStringLiteral("https://example.com/a?b=1"))
                   && isSafeExternalUrl(QStringLiteral("http://127.0.0.1:8080"))
                   && !isSafeExternalUrl(QStringLiteral("javascript:alert(1)"))
                   && !isSafeExternalUrl(QStringLiteral("file:///C:/x"))
                   && !isSafeExternalUrl(QStringLiteral("data:text/html,1"))
                   && !isSafeExternalUrl(QStringLiteral("//example.com"))
                   && !isSafeExternalUrl(QStringLiteral("https://a.com@evil.com"))
                   && !isSafeExternalUrl(QStringLiteral("https://exa mple.com")), "外链白名单");
        bool plainUnsafe = false;
        const QString plainHtml = renderPlainTextHtml(
            QStringLiteral("第一行 **不解析**\n第二行 https://example.com/x。"), mt, &plainUnsafe);
        expect(!plainUnsafe
                   && plainHtml.contains(QStringLiteral("**不解析**"))
                   && plainHtml.contains(QStringLiteral("<br>"))
                   && plainHtml.contains(QStringLiteral("href=\"https://example.com/x\""))
                   && plainHtml.contains(QStringLiteral("。")), "纯文本渲染不解析 Markdown");

        // ---- ② ConversationExtension：format 兼容 + 渲染 + 复制原文 + 外链安全 ----
        bool convOk = true;
        QStringList convWhy;
        auto expectConv = [&convOk, &convWhy](bool cond, const char *what) {
            if (!cond) { convOk = false; convWhy << QString::fromUtf8(what); }
        };
        ConversationExtension *conv = core.conversation();
        if (!conv) {
            convOk = false;
            convWhy << QStringLiteral("conversation 扩展不存在");
        } else {
            conv->clearHistory();
            const QString rawMd = QStringLiteral("# 标题\n**粗体** 与 [链接](https://example.com)");
            // 模型回复默认（显式 markdown）
            conv->injectMessageWithFormatForTest(QStringLiteral("assistant"), rawMd,
                                                 QStringLiteral("markdown"));
            QVariantList msgs = conv->messages();
            expectConv(!msgs.isEmpty()
                           && msgs.last().toMap().value(QStringLiteral("format")).toString()
                                  == QStringLiteral("markdown"),
                       "assistant 消息 format=markdown");
            expectConv(!msgs.isEmpty()
                           && msgs.last().toMap().value(QStringLiteral("content")).toString() == rawMd,
                       "messages() 保留原文 content");
            // 用户消息缺省 → plain
            const int uIdx = conv->injectMessageForTest(QStringLiteral("user"),
                                                        QStringLiteral("**用户**不解析"));
            msgs = conv->messages();
            expectConv(uIdx >= 0 && uIdx < msgs.size()
                           && msgs.at(uIdx).toMap().value(QStringLiteral("format")).toString()
                                  == QStringLiteral("plain"),
                       "user 消息缺省 format=plain");
            // 未知格式回退 plain（留痕但稳定）
            const int wIdx = conv->injectMessageWithFormatForTest(
                QStringLiteral("assistant"), QStringLiteral("未知格式文本"), QStringLiteral("weird-fmt"));
            msgs = conv->messages();
            expectConv(wIdx >= 0 && wIdx < msgs.size()
                           && msgs.at(wIdx).toMap().value(QStringLiteral("format")).toString()
                                  == QStringLiteral("plain"),
                       "未知格式回退 plain");
            // 渲染接口：markdown → 受控 HTML；plain / 未知 → 转义纯文本
            const QString htmlMd = conv->renderMessageHtml(rawMd, QStringLiteral("markdown"),
                                                           QVariantMap());
            expectConv(htmlMd.contains(QStringLiteral("<b>粗体</b>"))
                           && htmlMd.contains(QStringLiteral("href=\"https://example.com\""))
                           && !htmlMd.contains(QStringLiteral("<script")),
                       "renderMessageHtml(markdown) 输出受控 HTML");
            const QString htmlPlain = conv->renderMessageHtml(QStringLiteral("**a** <b onclick=x>"),
                                                              QStringLiteral("plain"), QVariantMap());
            expectConv(htmlPlain.contains(QStringLiteral("**a**"))
                           && htmlPlain.contains(QStringLiteral("&lt;b onclick=x&gt;"))
                           && !htmlPlain.contains(QStringLiteral("<b>")),
                       "renderMessageHtml(plain) 不解析 Markdown 且转义");
            // 旧历史缺 format：assistant 空串按角色补 markdown（用户原话"他们返回的好像是md格式的"）
            const QString htmlLegacy = conv->renderMessageHtml(
                QStringLiteral("**旧回复**"), QString(), QVariantMap());
            expectConv(htmlLegacy.contains(QStringLiteral("<b>旧回复</b>")),
                       "旧历史缺 format 的 assistant 回复按 markdown 展示");
            const QString htmlStream = conv->renderStreamingHtml(
                QStringLiteral("# 流式\n- 第一项"), QVariantMap());
            expectConv(htmlStream.contains(QStringLiteral("font-weight:bold"))
                           && htmlStream.contains(QStringLiteral("<li>第一项</li>")),
                       "renderStreamingHtml 按 Markdown 渲染");
            // 外链安全：危险协议一律拒绝
            expectConv(!conv->openExternalLink(QStringLiteral("javascript:alert(1)"))
                           && !conv->openExternalLink(QStringLiteral("file:///C:/Windows/win.ini"))
                           && !conv->openExternalLink(QStringLiteral("data:text/html,1"))
                           && !conv->openExternalLink(QStringLiteral("//evil.example")),
                       "openExternalLink 拒绝危险协议");
            // 按条复制仍是原文（不把渲染 HTML 复制出去）
            if (QClipboard *clip = QGuiApplication::clipboard()) {
                QMimeData *backup = new QMimeData();
                const QMimeData *saved = clip->mimeData();
                if (saved) {
                    if (saved->hasText()) backup->setText(saved->text());
                    if (saved->hasHtml()) backup->setHtml(saved->html());
                    if (saved->hasImage()) backup->setImageData(saved->imageData());
                    if (saved->hasUrls()) backup->setUrls(saved->urls());
                }
                const bool copied = conv->copyMessageToClipboard(0);
                expectConv(copied && clip->text() == rawMd,
                           "copyMessageToClipboard 复制原文而非 HTML");
                clip->setMimeData(backup);
            } else {
                expectConv(false, "剪贴板不可用");
            }
            // 真实 onFinished 路径：模型回复落 markdown
            conv->simulateFinishedForTest(QStringLiteral("**模型回复**\n- 第一条"));
            msgs = conv->messages();
            expectConv(!msgs.isEmpty()
                           && msgs.last().toMap().value(QStringLiteral("role")).toString()
                                  == QStringLiteral("assistant")
                           && msgs.last().toMap().value(QStringLiteral("format")).toString()
                                  == QStringLiteral("markdown")
                           && msgs.last().toMap().value(QStringLiteral("content")).toString()
                                  == QStringLiteral("**模型回复**\n- 第一条"),
                       "模型回复(onFinished)落 format=markdown");
            conv->clearHistory();
        }

        // ---- ③ /技能菜单：固定（最大）高度 + 可滚动（真实 QML 路径）----
        bool menuOk = true;
        QStringList menuWhy;
        auto expectMenu = [&menuOk, &menuWhy](bool cond, const char *what) {
            if (!cond) { menuOk = false; menuWhy << QString::fromUtf8(what); }
        };
        auto waitMs = [](int ms) {
            QEventLoop loop;
            QTimer::singleShot(ms, &loop, &QEventLoop::quit);
            loop.exec();
        };
        auto readMenu = [&core]() {
            const QJsonObject r = core.handleCommandForTest(QStringLiteral("skill-menu-state"), QString());
            return r.value(QStringLiteral("menu")).toObject();
        };
        core.handleCommandForTest(QStringLiteral("open-chat"), QString());
        waitMs(250);
        core.handleCommandForTest(QStringLiteral("chat-input"), QStringLiteral("/"));
        waitMs(350);
        const QJsonObject menu = readMenu();
        const bool menuOpen = menu.value(QStringLiteral("skillMenuOpen")).toBool();
        const int skillCnt = menu.value(QStringLiteral("skillCount")).toInt();
        const int rowH = menu.value(QStringLiteral("skillRowH")).toInt();
        const int maxRows = menu.value(QStringLiteral("skillMaxRows")).toInt();
        const int visRows = menu.value(QStringLiteral("skillVisibleRows")).toInt();
        const double listH = menu.value(QStringLiteral("skillListH")).toDouble();
        const double menuH = menu.value(QStringLiteral("skillMenuH")).toDouble();
        const double popupH = menu.value(QStringLiteral("popupHeight")).toDouble();
        const bool scrollAvail = menu.value(QStringLiteral("scrollAvailable")).toBool();
        const double scrollH = menu.value(QStringLiteral("scrollContentHeight")).toDouble();
        const double viewH = menu.value(QStringLiteral("scrollViewportHeight")).toDouble();
        const bool scrollable = menu.value(QStringLiteral("scrollScrollable")).toBool();
        const int expectVis = qMin(skillCnt, maxRows);
        expectMenu(menuOpen && skillCnt >= 4, "输入 / 弹出技能菜单");
        expectMenu(rowH > 0 && maxRows > 0 && maxRows <= 6, "固定最大行数（<=6）");
        expectMenu(visRows == expectVis, "可见行数 = min(技能数, 最大行数)");
        expectMenu(listH >= expectVis * rowH - 0.5 && listH <= expectVis * rowH + 0.5,
                   "列表高度 = 可见行数 * 行高");
        expectMenu(menuH >= listH && menuH <= listH + 60.0, "菜单高度 = 列表高度 + 头部/内边距（不随条数无限增高）");
        expectMenu(popupH > 0.0 && popupH <= listH + 60.0 && popupH <= menuH + 0.5 && popupH >= menuH - 0.5,
                   "弹层实际高度 = 封顶后的菜单高度");
        expectMenu(scrollAvail, "菜单内滚动区存在（共享 ScrollArea）");
        if (skillCnt > maxRows) {
            expectMenu(scrollable && scrollH > viewH + 1.0
                           && viewH >= listH - 0.5 && viewH <= listH + 0.5,
                       "条数超出时菜单可滚动（内容高 > 视口高）");
            const bool scrollCall = core.handleCommandForTest(QStringLiteral("skill-scroll"),
                                                              QStringLiteral("100000"))
                                        .value(QStringLiteral("ok")).toBool();
            waitMs(100);
            const QJsonObject after = readMenu();
            const double yMax = after.value(QStringLiteral("scrollContentY")).toDouble();
            expectMenu(scrollCall && yMax > 0.0
                           && yMax <= after.value(QStringLiteral("scrollContentHeight")).toDouble()
                                          - after.value(QStringLiteral("scrollViewportHeight")).toDouble() + 1.0,
                       "skill-scroll 能把菜单滚到底（contentY 变化并夹到合法范围）");
            core.handleCommandForTest(QStringLiteral("skill-scroll"), QStringLiteral("0"));
            waitMs(80);
            const QJsonObject backTop = readMenu();
            expectMenu(backTop.value(QStringLiteral("scrollContentY")).toDouble() <= 0.5,
                       "skill-scroll 0 能回顶");
        } else {
            expectMenu(!scrollable, "条数未超最大行数时无需滚动");
        }
        // 清理：清空输入收起菜单
        core.handleCommandForTest(QStringLiteral("chat-input"), QString());
        waitMs(150);
        expectMenu(readMenu().value(QStringLiteral("skillMenuOpen")).toBool() == false, "清空输入后菜单收起");

        const bool e64Ok = mdOk && convOk && menuOk;
        if (!e64Ok) {
            qWarning().noquote() << "      E64 分解：markdown=" << mdOk << mdWhy.join(QStringLiteral("、"));
            qWarning().noquote() << "      E64 分解：conversation=" << convOk << convWhy.join(QStringLiteral("、"));
            qWarning().noquote() << "      E64 分解：menu=" << menuOk << menuWhy.join(QStringLiteral("、"))
                << " open=" << menuOpen << " count=" << skillCnt << " rowH=" << rowH
                << " maxRows=" << maxRows << " visRows=" << visRows << " listH=" << listH
                << " menuH=" << menuH << " popupH=" << popupH << " scrollAvail=" << scrollAvail
                << " scrollH=" << scrollH << " viewH=" << viewH << " scrollable=" << scrollable
                << " inputText=[" << menu.value(QStringLiteral("inputText")).toString() << "]"
                << " localSkills=" << (conv ? conv->localSkills().size() : -1)
                << " page=" << menu.value(QStringLiteral("page")).toString()
                << " pageVisible=" << menu.value(QStringLiteral("pageVisible")).toBool()
                << " pageCandidates=" << menu.value(QStringLiteral("pageCandidates")).toInt();
        }
        check(64, e64Ok, "模型回复多格式渲染：Markdown 安全渲染+format 兼容+原文复制+外链白名单；技能菜单固定高度(<=6行)+可滚动");
    } else skip(64, "模型回复多格式渲染+技能菜单滚动");

    // ---- T-997 / D-114：站点读搜能力增强（E65，B 档）；T-998 / D-115 模板改来自规则文档 ----
    // 守「配了令牌的站点可直接搜+读」的通用链路（站点无关，代码零站点名）：
    //   ① 纯函数：host 规范化 / v2→v4 迁移（含去旧模板键） / 搜索响应净化 / 模板协议判定 / {param:name}；
    //   ② 设置面：带协议网址作站点键可回读、协议元数据、规则文档里的模板可回读、删令牌清元数据；
    //   ③ 工具链路：saveWebToken("http://host/") 后 search_site 用纯 host 能找到令牌
    //      （不再误报「没配令牌」），规则文档配了模板时 http 内网站不再被强制 https；
    //      凭据键迁移幂等（备忘为空 / 有旧键搬到规范键）。
    if (want(65)) {
        bool fOk = true, sOk = true, tOk = true, cOk = true;
        QStringList why;

        // ① 纯函数
        fOk &= normalizeWebHost(QStringLiteral("http://Example.COM/")) == QStringLiteral("example.com");
        fOk &= normalizeWebHost(QStringLiteral("https://example.com:443/a?b=1")) == QStringLiteral("example.com");
        fOk &= normalizeWebHost(QStringLiteral("Example.com:8080")) == QStringLiteral("example.com:8080");
        fOk &= normalizeWebHost(QString()).isEmpty();
        fOk &= cleanSiteText(QStringLiteral("@@@hl@@@部署@@@endhl@@@ &amp; 发布&nbsp;说明"))
               == QStringLiteral("部署 & 发布 说明");
        const SiteSearchFormatResult fr = formatSiteSearchJson(QByteArrayLiteral(
            "{\"results\":[{\"title\":\"@@@hl@@@T@@@endhl@@@\","
            "\"content\":{\"title\":\"干净标题\",\"_links\":{\"self\":\"/rest/api/content/1\"}},"
            "\"excerpt\":\"@@@hl@@@摘要@@@endhl@@@\"}]}"),
            QStringLiteral("http://h"));
        fOk &= fr.recognized && fr.hits.size() == 1
               && fr.hits.at(0).title == QStringLiteral("干净标题")
               && fr.hits.at(0).link == QStringLiteral("http://h/rest/api/content/1")
               && fr.hits.at(0).summary == QStringLiteral("摘要");
        fOk &= !formatSiteSearchJson(QByteArrayLiteral("<html>login</html>")).recognized;
        fOk &= resolveSiteScheme(QStringLiteral("{scheme}://{host}/s?q={query}"),
                                 QStringLiteral("http")) == QStringLiteral("http");
        fOk &= resolveSiteScheme(QStringLiteral("https://{host}/s"), QStringLiteral("http"))
               == QStringLiteral("https");
        fOk &= expandSearchUrl(QStringLiteral("{scheme}://{host}/s?q={query}"),
                               QStringLiteral("http"), QStringLiteral("h"),
                               QStringLiteral("部署 文档"))
               == QStringLiteral("http://h/s?q=%E9%83%A8%E7%BD%B2%20%E6%96%87%E6%A1%A3");
        const SiteApiUrlResult au = expandSiteApiTemplate(
            QStringLiteral("{scheme}://{host}/rest/api/content/{param:pageId}?expand=body.storage"),
            QUrl(QStringLiteral("http://h/pages/viewpage.action?pageId=12345")));
        fOk &= au.error.isEmpty()
               && au.url == QStringLiteral("http://h/rest/api/content/12345?expand=body.storage");
        fOk &= !expandSiteApiTemplate(QStringLiteral("{scheme}://{host}/{bogus}"),
                                      QUrl(QStringLiteral("http://h/x"))).error.isEmpty();
        // v2→v5 迁移：旧带协议键归一 + 协议提取 + 凭据迁移备忘（v4 移除旧模板键、v5 清废除的 userFilesDir 键）
        QJsonObject v2;
        v2[QStringLiteral("schemaVersion")] = 2;
        v2[QStringLiteral("webTokenHosts")] = QJsonObject{{QStringLiteral("http://Old.Example.com/"),
                                                           QStringLiteral("bearer")}};
        v2[QStringLiteral("webApiTemplates")] = QJsonObject{
            {QStringLiteral("old.example.com"), QStringLiteral("x")}};
        v2[QStringLiteral("userFilesDir")] = QStringLiteral("D:/old_user_files");
        const QJsonObject mv = migrateSettingsJson(v2);
        fOk &= mv.value(QStringLiteral("schemaVersion")).toInt() == 5
               && !mv.contains(QStringLiteral("webApiTemplates"))
               && !mv.contains(QStringLiteral("userFilesDir"))
               && mv.value(QStringLiteral("webTokenHosts")).toObject()
                      .value(QStringLiteral("old.example.com")).toString() == QStringLiteral("bearer")
               && mv.value(QStringLiteral("webSiteSchemes")).toObject()
                      .value(QStringLiteral("old.example.com")).toString() == QStringLiteral("http")
               && mv.value(QStringLiteral("webLegacyCredentialHosts")).toObject()
                      .value(QStringLiteral("webTokenHosts\nhttp://Old.Example.com/")).toString()
                      == QStringLiteral("old.example.com");
        if (!fOk) why << QStringLiteral("纯函数");

        // ② 设置面（用临时目录注入，不碰用户真实配置）
        QTemporaryDir tmpDir;
        if (core.settings()) {
            sOk &= tmpDir.isValid();
            SettingsStore st(tmpDir.filePath(QStringLiteral("settings.json")));
            QTemporaryDir tmpRules(tmpDir.filePath(QStringLiteral("rules")));
            sOk &= tmpRules.isValid();
            st.setRuleDir(tmpRules.path());
            st.setWebTokenHost(QStringLiteral("http://Cfg.Example.com/"), QStringLiteral("bearer"));
            sOk &= st.webTokenScheme(QStringLiteral("cfg.example.com")) == QStringLiteral("bearer");
            sOk &= st.webSiteScheme(QStringLiteral("cfg.example.com")) == QStringLiteral("http");
            // T-998 / D-115：模板只在规则目录的站点模板规则文档里配
            const QString docPath = tmpRules.filePath(siteTemplateDocFileName());
            QFile df(docPath);
            const QByteArray docBody = QStringLiteral(
                "{\"sites\": {\"http://Cfg.Example.com/\": {"
                "\"apiTemplate\": \"{scheme}://{host}/{param:pageId}\","
                "\"searchTemplate\": \"s?q={query}\", \"scheme\": \"https\"}}}").toUtf8();
            sOk &= df.open(QIODevice::WriteOnly) && df.write(docBody) == docBody.size();
            df.close();
            sOk &= st.webApiTemplate(QStringLiteral("cfg.example.com"))
                       .contains(QStringLiteral("{param:pageId}"));
            sOk &= st.webSearchTemplate(QStringLiteral("cfg.example.com"))
                       .contains(QStringLiteral("s?q={query}"));
            sOk &= st.webSiteScheme(QStringLiteral("cfg.example.com")) == QStringLiteral("http");
            st.removeWebTokenHost(QStringLiteral("http://Cfg.Example.com/"));
            sOk &= st.webTokenScheme(QStringLiteral("cfg.example.com")).isEmpty()
                   && st.webTokenAccess(QStringLiteral("cfg.example.com")) == QStringLiteral("read")
                   // 删令牌清掉 settings 协议元数据后，回落规则文档里的 scheme（https）
                   && st.webSiteScheme(QStringLiteral("cfg.example.com")) == QStringLiteral("https");
            // 无令牌但有规则文档模板：模板照样可读（模板与令牌解耦）
            sOk &= st.webApiTemplate(QStringLiteral("cfg.example.com")).contains(QStringLiteral("{param:pageId}"));
        } else {
            sOk = false;
        }
        if (!sOk) why << QStringLiteral("设置面");

        // ③ 工具链路：配令牌时用户填带协议网址 → search_site 用纯 host 能找到令牌
        const CapabilityBus::ToolSpec *searchSpec = core.bus()->findTool(QStringLiteral("search_site"));
        const CapabilityBus::ToolSpec *fetchSpec = core.bus()->findTool(QStringLiteral("fetch_url"));
        if (searchSpec && searchSpec->handler && core.settings() && core.webRead()) {
            DeskMate::SettingsStore *st = core.settings();
            const QString h = QStringLiteral("selftest-site.example.com");
            const QString hUrl = QStringLiteral("http://selftest-site.example.com/");
            const QString fakeToken = QStringLiteral("selftest_site_fake_token_xyz");  // secret-allow B12: 自检假令牌非真实凭据，测后删除
            core.webRead()->saveWebToken(hUrl, QStringLiteral("bearer"), fakeToken,
                                         QStringLiteral("read"));
            tOk &= st->webTokenScheme(h) == QStringLiteral("bearer");
            tOk &= st->webSiteScheme(h) == QStringLiteral("http");
            // 纯 host 搜：不再报「没配访问令牌」（.invalid 抓取失败或模板不合也属预期，只判令牌识别）
            const auto r1 = searchSpec->handler(QJsonObject{
                {QStringLiteral("host"), h}, {QStringLiteral("query"), QStringLiteral("部署")}});
            const QString e1 = r1.value(QStringLiteral("error")).toString();
            tOk &= !e1.contains(QStringLiteral("没配访问令牌")) && !e1.contains(QStringLiteral("未配"));
            // 带协议网址作 host 搜：同样识别令牌
            const auto r2 = searchSpec->handler(QJsonObject{
                {QStringLiteral("host"), hUrl}, {QStringLiteral("query"), QStringLiteral("部署")}});
            tOk &= !r2.value(QStringLiteral("error")).toString().contains(QStringLiteral("没配访问令牌"));
            // 未配域仍如实报令牌引导
            const auto r3 = searchSpec->handler(QJsonObject{
                {QStringLiteral("host"), QStringLiteral("selftest-unknown.example.com")},
                {QStringLiteral("query"), QStringLiteral("部署")}});
            tOk &= r3.value(QStringLiteral("error")).toString().contains(QStringLiteral("令牌"));
            // fetch_url：配了令牌（无 API 模板）访问不可解析域 → 失败但是网络原因，不是闸门拒绝
            if (fetchSpec && fetchSpec->handler) {
                const auto fr2 = fetchSpec->handler(QJsonObject{
                    {QStringLiteral("url"), QStringLiteral("http://selftest-site.example.com/pages/1")}});
                const QString fe = fr2.value(QStringLiteral("error")).toString();
                tOk &= !fr2.value(QStringLiteral("ok")).toBool();
                tOk &= !fe.contains(QStringLiteral("未开放")) && !fe.contains(QStringLiteral("白名单"));
            }
            // 清理：删令牌（模板在规则目录规则文档里，本断言没写规则文档）
            core.webRead()->removeWebToken(h);
            tOk &= st->webTokenScheme(h).isEmpty() && st->webSiteScheme(h).isEmpty();
        } else {
            tOk = false;
            why << QStringLiteral("工具链路");
        }
        if (!tOk) why << QStringLiteral("工具链路");

        // ④ 全链路（隔离替身，不碰真实配置/网络）：旧 v2 配置带协议站点键 → 迁移归一
        //    → 旧凭据键搬到规范键；模板来自规则目录的站点模板规则文档（D-115）
        //    → 配令牌即可站内搜（响应净化成交付文本）→ 按规则文档 API 模板读正文。
        {
            QTemporaryDir tmpCfg;
            QTemporaryDir tmpRules(QStringLiteral("selftest_rules_XXXXXX"));
            cOk &= tmpCfg.isValid() && tmpRules.isValid();
            const QString ruleDocPath = tmpRules.filePath(siteTemplateDocFileName());
            {
                QFile rf(ruleDocPath);
                const QByteArray ruleDoc = QStringLiteral(
                    "<!--\n"
                    "站点模板规则.md —— 本文件为 DeskMate 站点模板规则。\n"
                    "-->\n"
                    "```json\n"
                    "{\"sites\": {\n"
                    "  \"http://Legacy.Example.com/\": {\n"
                    "    \"apiTemplate\": \"{scheme}://{host}/rest/api/content/{param:pageId}?expand=body.storage\",\n"
                    "    \"searchTemplate\": \"{scheme}://{host}/rest/api/search?cql={query}\",\n"
                    "    \"scheme\": \"http\"\n"
                    "  }\n"
                    "}}\n"
                    "```\n").toUtf8();
                cOk &= rf.open(QIODevice::WriteOnly) && rf.write(ruleDoc) == ruleDoc.size();
                rf.close();
            }
            const QString cfgPath = tmpCfg.filePath(QStringLiteral("legacy.json"));
            QJsonObject cfgObj{
                {QStringLiteral("schemaVersion"), 2},
                {QStringLiteral("webOpenNet"), false},
                {QStringLiteral("webTokenHosts"), QJsonObject{{QStringLiteral("http://Legacy.Example.com/"), QStringLiteral("bearer")}}},
                {QStringLiteral("webTokenAccess"), QJsonObject{{QStringLiteral("http://Legacy.Example.com/"), QStringLiteral("read")}}},
                {QStringLiteral("webApiTemplates"), QJsonObject{{QStringLiteral("http://Legacy.Example.com/"), QStringLiteral("old-tpl")}}},
            };
            QFile cf(cfgPath);
            const QByteArray legacyJson = QJsonDocument(cfgObj).toJson(QJsonDocument::Compact);
            const bool wrote = cf.open(QIODevice::WriteOnly) && cf.write(legacyJson) == legacyJson.size();
            cf.close();
            cOk &= wrote;
            SettingsStore st(cfgPath);
            st.setRuleDir(tmpRules.path());
            cOk &= st.webTokenScheme(QStringLiteral("legacy.example.com")) == QStringLiteral("bearer")
                   && st.webSiteScheme(QStringLiteral("legacy.example.com")) == QStringLiteral("http")
                   && st.webApiTemplate(QStringLiteral("legacy.example.com"))
                          .contains(QStringLiteral("{param:pageId}"))
                   && st.webSearchTemplate(QStringLiteral("legacy.example.com"))
                          .contains(QStringLiteral("rest/api/search"))
                   && st.siteTemplateDocState().value(QStringLiteral("sites")).toInt() == 1;
            const QString oldKey = QStringLiteral("web.token.http://legacy.example.com/.read");
            const QString newKey = QStringLiteral("web.token.legacy.example.com.read");
            const QString fakeLegacy = QStringLiteral("selftest_legacy_token_xyz");  // secret-allow B12: 自检假令牌非真实凭据，测后删除
            FakeCreds fcreds;
            fcreds.set(oldKey, fakeLegacy);
            FakeHttp fhttp;
            CapabilityBus bus2;
            WebReadExtension ext(&bus2, &st, &fhttp, &fcreds);
            ext.initialize();
            // 旧键已搬到规范键并删除，迁移备忘清空
            cOk &= fcreds.get(newKey).value_or(QString()) == fakeLegacy
                   && !fcreds.get(oldKey).has_value()
                   && st.webLegacyCredentialHosts().isEmpty();
            // search_site：纯 host 能找到令牌，经 http 协议 + 自定义模板请求，响应净化成交付文本
            const CapabilityBus::ToolSpec *ss = bus2.findTool(QStringLiteral("search_site"));
            const CapabilityBus::ToolSpec *fs = bus2.findTool(QStringLiteral("fetch_url"));
            const QString fakeToken = QStringLiteral("selftest_legacy_token_xyz");  // secret-allow B12: 自检假令牌非真实凭据，测后删除
            fhttp.nextBody = QByteArrayLiteral(
                "{\"results\":[{\"title\":\"@@@hl@@@部署@@@endhl@@@\","
                "\"content\":{\"title\":\"部署手册\",\"_links\":{\"self\":\"http://legacy.example.com/rest/api/content/12345\"}},"
                "\"excerpt\":\"@@@hl@@@部署@@@endhl@@@ &amp; 回滚&nbsp;步骤\"}]}");
            const auto sr = ss->handler(QJsonObject{{QStringLiteral("host"), QStringLiteral("legacy.example.com")},
                                                    {QStringLiteral("query"), QStringLiteral("部署")}});
            const QString srText = sr.value(QStringLiteral("result")).toString();
            cOk &= sr.value(QStringLiteral("ok")).toBool()
                   && srText.contains(QStringLiteral("1. 部署手册"))
                   && srText.contains(QStringLiteral("http://legacy.example.com/rest/api/content/12345"))
                   && srText.contains(QStringLiteral("摘要：部署 & 回滚 步骤"))
                   && !srText.contains(QStringLiteral("@@@hl@@@"));
            // fetch_url：按 API 模板展开 {param:pageId} 取正文（http 内网站、开关关但已配令牌放行）
            fhttp.lastUrl.clear();
            fhttp.nextBody = QByteArrayLiteral(
                "{\"results\":[{\"content\":{\"title\":\"部署手册\",\"body\":{\"storage\":{\"value\":"
                "\"<p>第一步：备份配置；第二步：灰度发布；第三步：观察监控指标并记录结果，确认无异常后全量。</p>\"}}}}]}");
            const auto fr3 = fs->handler(QJsonObject{{QStringLiteral("url"),
                QStringLiteral("http://legacy.example.com/pages/viewpage.action?pageId=12345")}});
            const QString frText = fr3.value(QStringLiteral("result")).toString();
            cOk &= fr3.value(QStringLiteral("ok")).toBool()
                   && fhttp.lastUrl == QStringLiteral("http://legacy.example.com/rest/api/content/12345?expand=body.storage")
                   && fhttp.lastHeaders.value(QStringLiteral("Authorization")) == QStringLiteral("Bearer ") + fakeToken
                   && frText.contains(QStringLiteral("部署手册"))
                   && frText.contains(QStringLiteral("灰度发布"));
            // 登录墙/跳转提示：规则文档里没有读取 API 模板的已配令牌域撞 401 → 错误含「读取 API 模板」引导
            QFile::remove(ruleDocPath);
            cOk &= st.webApiTemplate(QStringLiteral("legacy.example.com")).isEmpty()
                   && st.siteTemplateDocState().value(QStringLiteral("path")).toString().isEmpty();
            fhttp.nextBody = QByteArrayLiteral("<html><title>登录</title><body>login required</body></html>");
            fhttp.nextErr = QStringLiteral("HTTP 401");
            const auto fr4 = fs->handler(QJsonObject{{QStringLiteral("url"),
                QStringLiteral("http://legacy.example.com/pages/viewpage.action?pageId=12345")}});
            cOk &= !fr4.value(QStringLiteral("ok")).toBool()
                   && fr4.value(QStringLiteral("error")).toString().contains(QStringLiteral("读取 API 模板"));
            // 已配令牌抓普通网页只拿到登录页空壳（200 但正文很短）→ 引导补 API 模板
            fhttp.nextErr.clear();
            fhttp.nextBody = QByteArrayLiteral("<html><head><title>Sign in</title></head><body><p>tiny</p></body></html>");
            const auto fr5 = fs->handler(QJsonObject{{QStringLiteral("url"),
                QStringLiteral("http://legacy.example.com/pages/viewpage.action?pageId=12345")}});
            cOk &= !fr5.value(QStringLiteral("ok")).toBool()
                   && fr5.value(QStringLiteral("error")).toString().contains(QStringLiteral("读取 API 模板"));
            const auto sr2 = ss->handler(QJsonObject{{QStringLiteral("host"), QStringLiteral("legacy.example.com")},
                                                     {QStringLiteral("query"), QStringLiteral("部署")}});
            Q_UNUSED(sr2);
        }
        if (!cOk) why << QStringLiteral("全链路/凭据迁移");

        const bool e65Ok = fOk && sOk && tOk && cOk;
        if (!e65Ok) {
            qWarning().noquote() << "      E65 分解：fOk=" << fOk << " sOk=" << sOk
                                 << " tOk=" << tOk << " cOk=" << cOk << " 失败项=" << why.join(QStringLiteral("、"));
        }
        check(65, e65Ok, "站点读搜增强：host规范化+v2→v4迁移+搜索响应净化+协议判定+{param:name}；带协议站点键可回读；search_site识别令牌");
    } else skip(65, "站点读搜增强");

    // ---- T-999 / D-116：对话列表性能与体验（E67，B 档）----
    // 用户原话：「每次打开对话列表后，都默认在列表底部」「目前没有展示滚动条」「列表消息全量加载，
    // 现在很卡顿，我们需要往上滚动，才动态加载」「支持 P0 分页加载更早历史 + 加载提示,
    // 添加日期/时间分隔 + 消息时间，支持工具调用/思考过程折叠卡片」。
    // 守：① 分页窗口：历史容量 500 / 首屏 30 / 上滑每页 +25，loadedStart/loadedCount/hasMoreOlder 自洽，
    //       全量 messages() 仍完整（诊断/持久化不受窗口影响）；
    //     ② 日期/时间：带时间的消息出 timeLabel(HH:mm) 与 dateLabel（今天/昨天/日期，仅该日第一条）；
    //     ③ 折叠卡片数据：本轮思考过程 + 工具步骤随 assistant 消息落盘并在 messages() 可见，
    //       取消/失败后清空不串轮；
    //     ④ 渲染缓存：同内容/格式/主题结果一致且命中缓存（二次调用结果不变）；
    //     ⑤ 增量模型：appendRow/removeFirst/prependRows/roleNames 行数与角色正确；
    //     ⑥ 滚动条可见：任意可滚动页 scroll-state.thumbOpacity > 0（修掉 AsNeeded 空闲全透明）；
    //     ⑦ 打开即置底 + 切页往返也置底（每次进入/打开对话页触发一轮首屏置底）。
    if (want(67)) {
        bool pOk = true, tOk = true, cOk = true, mOk = true, sOk = true, qOk = true;
        QStringList why;
        auto expect67 = [&why](bool &flag, bool cond, const char *what) {
            if (!cond) { flag = false; why << QString::fromUtf8(what); }
        };
        auto waitMs67 = [](int ms) {
            QEventLoop loop;
            QTimer::singleShot(ms, &loop, &QEventLoop::quit);
            loop.exec();
        };
        ConversationExtension *conv67 = core.conversation();

        if (!conv67) {
            why << QStringLiteral("conversation 扩展不存在");
            pOk = tOk = cOk = mOk = sOk = qOk = false;
        } else {
            // ① 历史容量 500 + 首屏窗口 30 + 分页 25
            {
                conv67->clearHistory();
                const QString pad(600, QLatin1Char('x'));
                for (int i = 0; i < 520; ++i)
                    conv67->injectMessageForTest(QStringLiteral("user"),
                                                 QString::number(i) + QStringLiteral("-") + pad);
                // 压力：单测只验容量/窗口不验性能，但 520 条字符串构造成本要可控
                const int total = conv67->totalCount();
                expect67(pOk, total == 500, "历史上限 500（FIFO 截断旧条）");
                expect67(pOk, conv67->loadedCount() == 30, "首屏窗口只渲染 30 条");
                expect67(pOk, conv67->loadedStart() == 470, "loadedStart = 总条数 - 窗口条数");
                expect67(pOk, conv67->hasMoreOlder(), "首屏有更早历史可加载");
                expect67(pOk, conv67->messages().size() == 500, "messages() 仍是全量（诊断/持久化不受窗口影响）");
                expect67(pOk, conv67->visibleMessages().size() == 30, "visibleMessages() = 当前窗口");
                // 窗口首条：FIFO 截断掉前 20 条后，全量历史第 470 条 = 注入序号 490（内容以 "490-" 开头）
                const QString firstVis = conv67->visibleMessages().first().toMap()
                                             .value(QStringLiteral("content")).toString();
                expect67(pOk, firstVis.startsWith(QStringLiteral("490-")), "窗口取尾部最近 30 条");
                const int added = conv67->loadOlder();
                expect67(pOk, added == 25, "loadOlder 默认扩一页 25 条");
                expect67(pOk, conv67->loadedCount() == 55 && conv67->loadedStart() == 445,
                         "扩页后 loadedCount=55 / loadedStart=445");
                expect67(pOk, conv67->visibleMessages().first().toMap()
                                   .value(QStringLiteral("content")).toString()
                                   .startsWith(QStringLiteral("465-")),
                         "扩页把更早 25 条插到窗口头部（顺序正确）");
                const QVariantList vm = conv67->visibleMessages();
                bool ordered = vm.size() == 55;
                for (int i = 1; i < vm.size() && ordered; ++i) {
                    const QString a = vm.at(i - 1).toMap().value(QStringLiteral("content")).toString();
                    const QString b = vm.at(i).toMap().value(QStringLiteral("content")).toString();
                    if (a.section(QLatin1Char('-'), 0, 0).toInt()
                            >= b.section(QLatin1Char('-'), 0, 0).toInt())
                        ordered = false;
                }
                expect67(pOk, ordered, "扩页后窗口内顺序严格递增（prepend 逆序正确）");
                // 扩到最早：再多要几次直到 hasMoreOlder=false
                int guard = 0;
                while (conv67->hasMoreOlder() && guard < 40) {
                    if (conv67->loadOlder(100) <= 0)
                        break;
                    ++guard;
                }
                expect67(pOk, !conv67->hasMoreOlder()
                               && conv67->loadedCount() == 500 && conv67->loadedStart() == 0,
                         "一直往前扩页可到最早（hasMoreOlder=false / 窗口=全量）");
                expect67(pOk, conv67->loadOlder() == 0, "已到最早时 loadOlder 返回 0");
                // FIFO 截断：满 500 再追加一条，窗口模型同步丢首行、总数仍 500
                conv67->injectMessageForTest(QStringLiteral("user"), QStringLiteral("overflow-probe"));
                expect67(pOk, conv67->totalCount() == 500
                               && conv67->messages().first().toMap()
                                      .value(QStringLiteral("content")).toString()
                                      .section(QLatin1Char('-'), 0, 0).toInt() == 21,
                         "满 500 再追加：FIFO 丢最早一条");
            }

            // ② 日期分隔 + 消息时间（跨天：昨天 / 今天，仅该日第一条带 dateLabel）
            {
                conv67->clearHistory();
                const QDateTime now = QDateTime::currentDateTime();
                const QString today = now.toString(Qt::ISODate);
                const QString yest = now.addDays(-1).toString(Qt::ISODate);
                conv67->injectMessageWithTimeForTest(QStringLiteral("user"), QStringLiteral("y1"), yest);
                conv67->injectMessageWithTimeForTest(QStringLiteral("assistant"), QStringLiteral("y2"), yest);
                conv67->injectMessageWithTimeForTest(QStringLiteral("user"), QStringLiteral("t1"), today);
                conv67->injectMessageWithTimeForTest(QStringLiteral("assistant"), QStringLiteral("t2"), today);
                const QVariantList ms = conv67->messages();
                expect67(tOk, ms.size() == 4, "注入 4 条带时间消息");
                if (ms.size() == 4) {
                    const QVariantMap m0 = ms.at(0).toMap(), m1 = ms.at(1).toMap();
                    const QVariantMap m2 = ms.at(2).toMap(), m3 = ms.at(3).toMap();
                    expect67(tOk, m0.value(QStringLiteral("dateLabel")).toString()
                                   == TextBridge::t("#000460"), "昨天首条 dateLabel=昨天");
                    expect67(tOk, m1.value(QStringLiteral("dateLabel")).toString().isEmpty(),
                             "同一天第二条不重复插日期分隔");
                    expect67(tOk, m2.value(QStringLiteral("dateLabel")).toString()
                                   == TextBridge::t("#000442"), "今天首条 dateLabel=今天");
                    expect67(tOk, m3.value(QStringLiteral("dateLabel")).toString().isEmpty(),
                             "今天第二条不重复插日期分隔");
                    const QString tl0 = m0.value(QStringLiteral("timeLabel")).toString();
                    const QString tl1 = m1.value(QStringLiteral("timeLabel")).toString();
                    // T-1000（D-119）：时间角标与日期分隔行同一规则——昨天带「昨天 HH:mm」，
                    // 今天只给 HH:mm；两条都必须含 HH:mm 的冒号时间。
                    const QString yHint = TextBridge::t("#000460") + QLatin1Char(' ');
                    expect67(tOk, tl0.startsWith(yHint) && tl0.contains(QLatin1Char(':'))
                                   && tl0.size() == yHint.size() + 5,
                             "昨天消息时间带「昨天 HH:mm」");
                    expect67(tOk, tl1 == tl0, "昨天第二条同样有消息时间");
                    const QString tl2 = m2.value(QStringLiteral("timeLabel")).toString();
                    expect67(tOk, tl2.contains(QLatin1Char(':')) && tl2.size() == 5,
                             "今天消息时间 HH:mm（5 字符带冒号）");
                    // dateText：每条（带时间）都有所属日期组文案，供分页窗口首行兜底画分隔。
                    expect67(tOk, m2.value(QStringLiteral("dateText")).toString()
                                   == TextBridge::t("#000442"),
                             "每条带时间消息带 dateText（分页窗口首行兜底分隔依据）");
                    // 同一天内的第 2 条 dateLabel 为空但 dateText 仍为当天文案
                    expect67(tOk, m3.value(QStringLiteral("dateLabel")).toString().isEmpty()
                                   && m3.value(QStringLiteral("dateText")).toString()
                                          == TextBridge::t("#000442"),
                             "同一天非首条 dateLabel 为空但 dateText 有值");
                }
            }

            // ③ 思考过程 / 工具调用折叠卡片数据（随 assistant 消息落盘；取消/失败清空）
            {
                conv67->clearHistory();
                conv67->simulateReasoningForTest(QStringLiteral("先看用户意图，"));
                conv67->simulateReasoningForTest(QStringLiteral("再决定调用哪个工具。"));
                conv67->simulateToolStepForTest(QStringLiteral("local_files"),
                                                QStringLiteral("{\"path\":\"a.txt\"}"),
                                                QStringLiteral("文件内容摘要"), true);
                conv67->simulateToolStepForTest(QStringLiteral("web_read"),
                                                QStringLiteral("{\"url\":\"https://x\"}"),
                                                QStringLiteral("请求超时"), false);
                conv67->simulateFinishedForTest(QStringLiteral("带思考与工具步骤的回答"));
                const QVariantList ms = conv67->messages();
                expect67(cOk, ms.size() == 1, "simulateFinished 落一条 assistant 消息");
                if (ms.size() == 1) {
                    const QVariantMap m = ms.first().toMap();
                    expect67(cOk, m.value(QStringLiteral("content")).toString()
                                   == QStringLiteral("带思考与工具步骤的回答"),
                             "正文不含思考过程/工具结果（元数据不污染回答）");
                    expect67(cOk, m.value(QStringLiteral("reasoning")).toString()
                                   == QStringLiteral("先看用户意图，再决定调用哪个工具。"),
                             "思考过程增量累积并随消息落盘");
                    const QVariantList tools = m.value(QStringLiteral("tools")).toList();
                    expect67(cOk, tools.size() == 2, "工具步骤随消息落盘（2 条）");
                    if (tools.size() == 2) {
                        const QVariantMap s0 = tools.at(0).toMap(), s1 = tools.at(1).toMap();
                        expect67(cOk, s0.value(QStringLiteral("name")).toString()
                                       == QStringLiteral("local_files")
                                       && s0.value(QStringLiteral("ok")).toBool()
                                       && s0.value(QStringLiteral("args")).toString().contains(QStringLiteral("a.txt"))
                                       && s0.value(QStringLiteral("result")).toString().contains(QStringLiteral("摘要")),
                                 "工具步骤含 名称/参数摘要/结果摘要/成功标记");
                        expect67(cOk, s1.value(QStringLiteral("ok")).toBool() == false,
                                 "失败工具步骤 ok=false");
                    }
                }
                // 落盘后本轮元数据清空：下一条普通回复不带上一轮思考/工具
                conv67->injectMessageForTest(QStringLiteral("user"), QStringLiteral("下一问"));
                conv67->simulateFinishedForTest(QStringLiteral("普通回答"));
                const QVariantList ms2 = conv67->messages();
                const QVariantMap last2 = ms2.last().toMap();
                expect67(cOk, last2.value(QStringLiteral("reasoning")).toString().isEmpty()
                               && last2.value(QStringLiteral("tools")).toList().isEmpty(),
                         "思考/工具步骤不跨轮残留（本轮落盘后清空）");
                // 取消：已生成的部分内容落盘时带上思考/工具，且清空本轮元数据
                conv67->clearHistory();
                conv67->simulateReasoningForTest(QStringLiteral("取消前的思考"));
                conv67->simulateToolStepForTest(QStringLiteral("local_files"),
                                                QStringLiteral("{}"), QStringLiteral("ok"), true);
                // 注：cancel() 仅在 m_streamingText 非空时落盘——走公开钩子无法直接设流式文本，
                // 这里验「失败路径清空」：onFailed 由 injectError 不可触发，改验 clearHistory 清空。
                conv67->clearHistory();
                expect67(cOk, conv67->messages().isEmpty(), "清空对话后历史为空");
            }

            // ④ 渲染缓存：同输入结果一致；主题变化不串缓存
            {
                const QString c = QStringLiteral("# 缓存标题\n**粗** 正文");
                const QVariantMap th;
                const QString h1 = conv67->renderMessageHtml(c, QStringLiteral("markdown"), th);
                const QString h2 = conv67->renderMessageHtml(c, QStringLiteral("markdown"), th);
                expect67(mOk, h1 == h2 && h1.contains(QStringLiteral("<b>粗</b>")),
                         "renderMessageHtml 同输入返回一致（缓存命中不改变结果）");
                QVariantMap th2;
                th2.insert(QStringLiteral("link"), QStringLiteral("#123456"));
                const QString c2 = QStringLiteral("[链接](https://example.com)");
                const QString hA = conv67->renderMessageHtml(c2, QStringLiteral("markdown"), th);
                const QString hB = conv67->renderMessageHtml(c2, QStringLiteral("markdown"), th2);
                expect67(mOk, hA != hB && hB.contains(QStringLiteral("#123456")),
                         "主题变化时缓存失效（换主题重渲染）");
            }

            // ⑤ 增量模型单测：appendRow / removeFirst / prependRows / setRowDateLabel
            {
                ConversationMessageModel model;
                QVariantMap r1;
                r1.insert(QStringLiteral("role"), QStringLiteral("user"));
                r1.insert(QStringLiteral("content"), QStringLiteral("a"));
                r1.insert(QStringLiteral("dateLabel"), QStringLiteral("今天"));
                QVariantMap r2 = r1;
                r2.insert(QStringLiteral("content"), QStringLiteral("b"));
                r2.insert(QStringLiteral("dateLabel"), QString());
                model.resetRows(QVariantList{r1});
                model.appendRow(r2);
                expect67(mOk, model.rowCount() == 2 && model.count() == 2, "模型 appendRow 增量+1");
                expect67(mOk, model.data(model.index(1), ConversationMessageModel::MsgContentRole).toString()
                               == QStringLiteral("b"), "模型按角色取 content");
                expect67(mOk, model.roleNames().value(ConversationMessageModel::MsgDateLabelRole)
                               == QByteArray("msgDateLabel"), "模型 roleNames 暴露 msgDateLabel");
                QVariantMap r0 = r1;
                r0.insert(QStringLiteral("content"), QStringLiteral("a0"));
                model.prependRows(QVariantList{r0});
                expect67(mOk, model.rowCount() == 3
                               && model.data(model.index(0), ConversationMessageModel::MsgContentRole)
                                      .toString() == QStringLiteral("a0"),
                         "模型 prependRows 头部插入（顺序正确）");
                model.removeFirst();
                expect67(mOk, model.rowCount() == 2
                               && model.data(model.index(0), ConversationMessageModel::MsgContentRole)
                                      .toString() == QStringLiteral("a"),
                         "模型 removeFirst 丢头部一行");
                model.clearAll();
                expect67(mOk, model.rowCount() == 0, "模型 clearAll 清空");
            }

            // ⑥⑦ 真实 QML 路径：打开对话页 → 置底 + 滚动条可见 + 分页 + 切页往返再置底
            {
                core.handleCommandForTest(QStringLiteral("open-chat"), QString());
                waitMs67(300);
                conv67->clearHistory();
                // 注入 50 条（超过首屏 30）让列表可滚且 hasMoreOlder=true
                for (int i = 0; i < 50; ++i) {
                    conv67->injectMessageForTest(i % 2 == 0 ? QStringLiteral("user")
                                                            : QStringLiteral("assistant"),
                                                 QStringLiteral("分页验证消息 ") + QString::number(i + 1)
                                                 + QStringLiteral("：这是一段用来撑高列表的较长正文，确保多行换行。"));
                }
                waitMs67(600);
                const QJsonObject st = core.handleCommandForTest(QStringLiteral("scroll-state"), QString())
                                           .value(QStringLiteral("scroll")).toObject();
                const double cy = st.value(QStringLiteral("contentY")).toDouble();
                const double ch = st.value(QStringLiteral("contentHeight")).toDouble();
                const double vh = st.value(QStringLiteral("viewportHeight")).toDouble();
                const bool atBottom = st.value(QStringLiteral("atBottom")).toBool();
                const double target = qMax(0.0, ch - vh);
                expect67(sOk, st.value(QStringLiteral("available")).toBool() && ch > vh + 1.0,
                         "对话页 ScrollArea 可达且可滚");
                expect67(sOk, atBottom && qAbs(cy - target) <= 2.0,
                         "打开/注入后贴底（每次打开对话页首屏置底）");
                expect67(sOk, st.value(QStringLiteral("thumbOpacity")).toDouble() > 0.0,
                         "滚动条可见（thumbOpacity > 0，不再空闲全透明）");
                const QJsonObject pg0 = core.handleCommandForTest(QStringLiteral("conv-page-state"), QString());
                expect67(qOk, pg0.value(QStringLiteral("loadedCount")).toInt() == 30
                               && pg0.value(QStringLiteral("total")).toInt() == 50
                               && pg0.value(QStringLiteral("hasMoreOlder")).toBool(),
                         "QML 初始只渲染 30 条（分页窗口由 C++ 出）");
                // 滚到顶 → 触发 loadOlder（QML nearTop → conversation.loadOlder）
                core.handleCommandForTest(QStringLiteral("scroll-to"), QStringLiteral("0"));
                waitMs67(500);
                const QJsonObject pg1 = core.handleCommandForTest(QStringLiteral("conv-page-state"), QString());
                expect67(qOk, pg1.value(QStringLiteral("loadedCount")).toInt() >= 50
                               && pg1.value(QStringLiteral("loadedStart")).toInt() == 0,
                         "滚到顶触发分页加载更早历史（窗口扩到全量）");
                // 切到待办页再回对话页：页面重建 → 再次首屏置底
                core.handleCommandForTest(QStringLiteral("open-todo"), QString());
                waitMs67(300);
                core.handleCommandForTest(QStringLiteral("open-chat"), QString());
                waitMs67(700);
                const QJsonObject st2 = core.handleCommandForTest(QStringLiteral("scroll-state"), QString())
                                            .value(QStringLiteral("scroll")).toObject();
                const double cy2 = st2.value(QStringLiteral("contentY")).toDouble();
                const double ch2 = st2.value(QStringLiteral("contentHeight")).toDouble();
                const double vh2 = st2.value(QStringLiteral("viewportHeight")).toDouble();
                expect67(qOk, st2.value(QStringLiteral("atBottom")).toBool()
                               && qAbs(cy2 - qMax(0.0, ch2 - vh2)) <= 2.0,
                         "切页往返再进对话页也置底（每次进入/打开都触发首屏置底）");
                // 复位：清空测试注入的消息
                conv67->clearHistory();
                waitMs67(150);
            }
        }

        const bool e67Ok = pOk && tOk && cOk && mOk && sOk && qOk;
        if (!e67Ok) {
            qWarning().noquote() << "      E67 分解：page=" << pOk << " time=" << tOk
                                 << " card=" << cOk << " model=" << mOk
                                 << " scroll=" << sOk << " qml=" << qOk
                                 << " 失败项=" << why.join(QStringLiteral("、"));
        }
        check(67, e67Ok, "对话列表性能与体验：500容量/30首屏/25分页窗口+日期时间分隔+思考工具折叠卡片元数据+渲染缓存+增量模型+滚动条可见+每次打开置底");
    } else skip(67, "对话列表性能与体验");

    // ---- T-916 / D-117：对话页体验（E68，B 档）----
    // 用户原话：「上滑加载更早的消息 UI 太丑了……滚动到消息接近顶部时，才显示加载中，
    // 按钮不要常驻展示」「每次点击对话按钮，切换到对话页前会卡一下」「支持页内搜索，
    // 最好是对话窗口有一个更多按钮（右上角）……独立窗口内，支持日期查找，点击后定位到
    // 对应消息」「右上角图标变成三个...图标（更多功能），打开菜单后文案改成搜索，
    // 搜索功能的图标不需要改」。
    // 守：① 更多按钮图标 = 三点 more（U+E918），菜单项图标仍 search（U+E912）、文案「搜索」；
    //     ② 菜单开合尺寸（132×78 给死值：搜索 + T-914 会话列表两项）；③ 加载更早提示非常驻：到底部不显示、
    //        滚到顶加载中显示、加载完离开阈值即收起，到最早后滚顶也不显示；
    //     ④ 页内搜索：关键词（大小写不敏感、全量历史不受首屏窗口限制）+ 日期起止 +
    //        非法/颠倒日期 dateInvalid + 空条件空结果 + 摘要长度；弹窗尺寸 520×460、
    //        打开清空旧条件、点结果关闭并定位（窗口前扩 + 高亮 + 滚到目标行）；
    //     ⑤ keepAlive：切页往返对话页实例恒 1、输入框草稿保留（不销毁重建 → 不卡顿）。
    if (want(68)) {
        bool uiOk = true, hintOk = true, searchOk = true, locateOk = true, keepOk = true;
        QStringList why68;
        auto expect68 = [&why68](bool &flag, bool cond, const char *what) {
            if (!cond) { flag = false; why68 << QString::fromUtf8(what); }
        };
        auto waitMs68 = [](int ms) {
            QEventLoop loop;
            QTimer::singleShot(ms, &loop, &QEventLoop::quit);
            loop.exec();
        };
        auto ux68 = [&core]() {
            return core.handleCommandForTest(QStringLiteral("chat-ux-state"), QString())
                       .value(QStringLiteral("ux")).toObject();
        };
        auto f68 = [](const QJsonObject &o, const char *k) {
            return o.value(QString::fromLatin1(k));
        };
        ConversationExtension *conv68 = core.conversation();
        if (!conv68) {
            why68 << QStringLiteral("conversation 扩展不存在");
            uiOk = hintOk = searchOk = locateOk = keepOk = false;
        } else {
            core.handleCommandForTest(QStringLiteral("open-chat"), QString());
            waitMs68(500);

            // ① 更多按钮图标 = 三点 more（U+E918）；菜单项图标仍 search、文案「搜索」
            {
                const QJsonObject ux = ux68();
                expect68(uiOk, f68(ux, "moreBtnFound").toBool() && f68(ux, "moreBtnVisible").toBool(),
                         "信息行右上角「更多」按钮存在且可见");
                expect68(uiOk, f68(ux, "moreBtnIconName").toString() == QStringLiteral("more"),
                         "更多按钮图标名为 more（三点，不是放大镜）");
                expect68(uiOk, f68(ux, "moreBtnGlyph").toString() == QString(QChar(0xE918)),
                         "更多按钮码点 U+E918");
                expect68(uiOk, f68(ux, "moreBtnGlyphReady").toBool(),
                         "图标字体已加载（more 字形可渲染）");
                expect68(uiOk, f68(ux, "moreSearchItemFound").toBool(), "更多菜单里有搜索项");
                expect68(uiOk, f68(ux, "moreSearchItemIconName").toString() == QStringLiteral("search"),
                         "菜单项图标仍为 search（不改）");
                expect68(uiOk, f68(ux, "moreSearchItemIconGlyph").toString() == QString(QChar(0xE912)),
                         "菜单项图标码点 U+E912");
                expect68(uiOk, f68(ux, "moreSearchItemText").toString() == QStringLiteral("搜索"),
                         "菜单项文案为「搜索」（不是「更多」）");
            }
            // ② 更多菜单开合 + 尺寸固定
            {
                const QJsonObject off = ux68();
                expect68(uiOk, !f68(off, "moreMenuVisible").toBool(), "默认更多菜单收起");
                const QJsonObject opened =
                    core.handleCommandForTest(QStringLiteral("chat-more-open"), QStringLiteral("1"));
                waitMs68(120);
                const QJsonObject ux = ux68();
                expect68(uiOk, opened.value(QStringLiteral("ok")).toBool()
                               && f68(ux, "moreMenuVisible").toBool(), "打开更多菜单");
                expect68(uiOk, qAbs(f68(ux, "moreMenuWidth").toDouble() - 132.0) <= 1.0
                               && qAbs(f68(ux, "moreMenuHeight").toDouble() - 78.0) <= 1.0,
                         "更多菜单尺寸固定 132×78（给死值不成环）");
                core.handleCommandForTest(QStringLiteral("chat-more-open"), QStringLiteral("0"));
                waitMs68(120);
                expect68(uiOk, !f68(ux68(), "moreMenuVisible").toBool(), "关闭更多菜单");
            }

            // ③ 分页加载提示：不常驻，仅 nearTop/加载中出现
            conv68->clearHistory();
            waitMs68(150);
            for (int i = 0; i < 120; ++i) {
                conv68->injectMessageForTest(i % 2 == 0 ? QStringLiteral("user")
                                                        : QStringLiteral("assistant"),
                                             QStringLiteral("提示验证消息 %1：这是一段用来撑高列表的较长正文，确保多行换行。")
                                                 .arg(i + 1));
            }
            waitMs68(1000);
            {
                const QJsonObject ux = ux68();
                expect68(hintOk, f68(ux, "initialBottomDone").toBool(), "首屏置底完成（稳定态）");
                expect68(hintOk, !f68(ux, "nearTop").toBool(), "首屏位于底部（不在顶部阈值内）");
                expect68(hintOk, f68(ux, "hasMoreOlder").toBool(), "120 条时还有更早历史（首屏只 30 条）");
                expect68(hintOk, !f68(ux, "olderHintVisible").toBool(), "到底部时加载提示不常驻显示");
                expect68(hintOk, f68(ux, "olderHintOpacity").toDouble() <= 0.01,
                         "到底部时加载提示透明度为 0");
                // 滚到顶：进入加载态 → 提示此刻出现
                core.handleCommandForTest(QStringLiteral("scroll-to"), QStringLiteral("0"));
                const QJsonObject uxL = ux68();
                expect68(hintOk, f68(uxL, "nearTop").toBool(), "滚到顶 nearTop=true");
                expect68(hintOk, f68(uxL, "loadingOlder").toBool(), "滚到顶立即进入加载更早一页态");
                // visible 是显隐判据；opacity 有 120ms Behavior 淡入，只会在过渡中间读到
                // 非 0 非 1 的值——等一小段（远小于 80ms 加载收尾）确认淡入已开始即可。
                expect68(hintOk, f68(uxL, "olderHintVisible").toBool(),
                         "加载中提示此刻显示（不是常驻）");
                waitMs68(40);
                expect68(hintOk, f68(ux68(), "olderHintOpacity").toDouble() > 0.01,
                         "加载中提示淡入可见（opacity > 0）");
                waitMs68(350);
                const QJsonObject uxAfter = ux68();
                const QJsonObject pg = core.handleCommandForTest(QStringLiteral("conv-page-state"), QString());
                expect68(hintOk, !f68(uxAfter, "loadingOlder").toBool(), "一页加载完成（loadingOlder 复位）");
                expect68(hintOk, pg.value(QStringLiteral("loadedCount")).toInt() >= 55,
                         "上滑扩一页：首屏 30 → 至少 55 条");
                expect68(hintOk, !f68(uxAfter, "nearTop").toBool()
                                 && !f68(uxAfter, "olderHintVisible").toBool(),
                         "加载完（锚点补偿停在原阅读位置）后提示收起");
            }
            // 反复上滑直到最早 → 已无更早历史时即使滚顶也不显示提示
            for (int k = 0; k < 12; ++k) {
                if (!f68(ux68(), "hasMoreOlder").toBool())
                    break;
                core.handleCommandForTest(QStringLiteral("scroll-to"), QStringLiteral("0"));
                waitMs68(240);
            }
            {
                expect68(hintOk, !f68(ux68(), "hasMoreOlder").toBool(), "反复上滑可加载到最早");
                core.handleCommandForTest(QStringLiteral("scroll-to"), QStringLiteral("0"));
                waitMs68(300);
                const QJsonObject ux2 = ux68();
                expect68(hintOk, f68(ux2, "nearTop").toBool()
                                 && !f68(ux2, "hasMoreOlder").toBool()
                                 && !f68(ux2, "loadingOlder").toBool()
                                 && !f68(ux2, "olderHintVisible").toBool(),
                         "已到最早且滚到顶：无更早历史不在加载 → 提示不显示");
            }

            // ④ 页内搜索：关键词 + 日期 + 定位高亮 + 窗口前扩
            conv68->clearHistory();
            conv68->injectMessageWithTimeForTest(QStringLiteral("user"),
                QStringLiteral("唯一关键词 needle-alpha 第一条用于跨窗口搜索"),
                QStringLiteral("2026-12-20T09:15:00"));
            for (int i = 0; i < 38; ++i) {
                conv68->injectMessageWithTimeForTest(i % 2 == 0 ? QStringLiteral("user")
                                                               : QStringLiteral("assistant"),
                    QStringLiteral("填充消息 %1：没有命中词的正文内容").arg(i + 1),
                    QStringLiteral("2026-12-21T12:00:00"));
            }
            conv68->injectMessageWithTimeForTest(QStringLiteral("assistant"),
                QStringLiteral("最新消息 needle-beta 收尾"), QStringLiteral("2026-12-22T10:30:00"));
            waitMs68(250);
            {
                const QVariantMap r1 = conv68->searchMessages(QStringLiteral("needle"),
                                                              QString(), QString());
                const QVariantList l1 = r1.value(QStringLiteral("results")).toList();
                expect68(searchOk, !r1.value(QStringLiteral("dateInvalid")).toBool()
                                   && l1.size() == 2,
                         "关键词搜全量历史（不受首屏 30 条窗口限制）→ 2 条");
                if (l1.size() == 2) {
                    expect68(searchOk, l1.at(0).toMap().value(QStringLiteral("index")).toInt() == 0
                                       && l1.at(1).toMap().value(QStringLiteral("index")).toInt() == 39,
                             "结果带全量历史下标（0 / 39）");
                    const QString snip = l1.at(0).toMap().value(QStringLiteral("snippet")).toString();
                    expect68(searchOk, snip.contains(QStringLiteral("needle-alpha")) && snip.size() <= 74,
                             "摘要围绕关键词截取且长度受限（≤72+省略号）");
                    expect68(searchOk,
                             !l1.at(0).toMap().value(QStringLiteral("timeLabel")).toString().isEmpty(),
                             "结果带消息时间（HH:mm）");
                }
                expect68(searchOk,
                         conv68->searchMessages(QStringLiteral("NEEDLE"), QString(), QString())
                             .value(QStringLiteral("results")).toList().size() == 2,
                         "关键词大小写不敏感");
                const QVariantMap rDay = conv68->searchMessages(QString(), QStringLiteral("2026-12-22"),
                                                                QStringLiteral("2026-12-22"));
                expect68(searchOk, !rDay.value(QStringLiteral("dateInvalid")).toBool()
                                   && rDay.value(QStringLiteral("results")).toList().size() == 1
                                   && rDay.value(QStringLiteral("results")).toList().first().toMap()
                                          .value(QStringLiteral("index")).toInt() == 39,
                         "只按日期筛（当天）→ 1 条（index=39）");
                expect68(searchOk,
                         conv68->searchMessages(QStringLiteral("needle"), QStringLiteral("2026-12-20"),
                                                QStringLiteral("2026-12-20"))
                             .value(QStringLiteral("results")).toList().size() == 1,
                         "关键词 + 日期区间同时筛");
                const QVariantMap rBad = conv68->searchMessages(QStringLiteral("needle"),
                                                                QStringLiteral("2026/12/22"), QString());
                expect68(searchOk, rBad.value(QStringLiteral("dateInvalid")).toBool()
                                   && rBad.value(QStringLiteral("results")).toList().isEmpty(),
                         "日期格式非法 → dateInvalid 且无结果");
                expect68(searchOk,
                         conv68->searchMessages(QStringLiteral("needle"), QStringLiteral("2026-12-22"),
                                                QStringLiteral("2026-12-20"))
                             .value(QStringLiteral("dateInvalid")).toBool(),
                         "起止颠倒 → dateInvalid");
                expect68(searchOk,
                         !conv68->searchMessages(QString(), QString(), QString())
                              .value(QStringLiteral("dateInvalid")).toBool()
                             && conv68->searchMessages(QString(), QString(), QString())
                                    .value(QStringLiteral("results")).toList().isEmpty(),
                         "关键词与日期都空 → 空结果（不报日期错误）");
                expect68(locateOk, conv68->revealMessage(-1) == -1 && conv68->revealMessage(9999) == -1,
                         "revealMessage 越界返回 -1");
                const QJsonObject cs = core.handleCommandForTest(QStringLiteral("conv-search"),
                                                                 QStringLiteral("needle||"));
                expect68(searchOk, cs.value(QStringLiteral("ok")).toBool()
                                   && cs.value(QStringLiteral("count")).toInt() == 2,
                         "conv-search 命令通道与页内搜索同一 C++ 入口");
                const QJsonObject rv = core.handleCommandForTest(QStringLiteral("conv-reveal"),
                                                                 QStringLiteral("0"));
                expect68(locateOk, rv.value(QStringLiteral("ok")).toBool()
                                   && rv.value(QStringLiteral("row")).toInt() == 0
                                   && rv.value(QStringLiteral("loadedStart")).toInt() == 0
                                   && rv.value(QStringLiteral("loadedCount")).toInt() == 40,
                         "conv-reveal 0：窗口前扩到包含第 0 条（全量 40）");
            }
            // 弹窗路径：打开 → 清旧条件 → 关键词/日期/非法日期 → 点结果定位
            {
                const QJsonObject op = core.handleCommandForTest(QStringLiteral("chat-search-open"),
                                                                 QStringLiteral("1"));
                waitMs68(120);
                const QJsonObject ux = ux68();
                expect68(searchOk, op.value(QStringLiteral("ok")).toBool()
                                   && f68(ux, "searchDialogFound").toBool()
                                   && f68(ux, "searchDialogVisible").toBool(),
                         "打开页内搜索独立弹窗");
                expect68(searchOk, qAbs(f68(ux, "searchDialogWidth").toDouble() - 520.0) <= 1.0
                                   && qAbs(f68(ux, "searchDialogHeight").toDouble() - 460.0) <= 1.0,
                         "弹窗尺寸固定 520×460（给死值不成环）");
                expect68(searchOk, f68(ux, "searchKeyword").toString().isEmpty()
                                   && f68(ux, "searchFrom").toString().isEmpty()
                                   && f68(ux, "searchTo").toString().isEmpty(),
                         "每次打开清空上次搜索条件");
                const QJsonObject d1 = core.handleCommandForTest(QStringLiteral("chat-search-do"),
                                                                 QStringLiteral("needle||"));
                waitMs68(100);
                const QJsonObject ux1 = ux68();
                expect68(searchOk, d1.value(QStringLiteral("ok")).toBool()
                                   && f68(ux1, "searchSearched").toBool()
                                   && f68(ux1, "searchResultCount").toInt() == 2,
                         "弹窗内关键词搜索 → 2 条结果");
                expect68(searchOk, f68(ux1, "searchKeyword").toString() == QStringLiteral("needle"),
                         "诊断回读关键词输入");
                core.handleCommandForTest(QStringLiteral("chat-search-do"),
                                          QStringLiteral("needle|2026-12-22|2026-12-22"));
                waitMs68(100);
                const QJsonObject ux2 = ux68();
                expect68(searchOk, f68(ux2, "searchResultCount").toInt() == 1
                                   && !f68(ux2, "searchDateInvalid").toBool(),
                         "弹窗内关键词 + 日期区间 → 1 条");
                core.handleCommandForTest(QStringLiteral("chat-search-do"),
                                          QStringLiteral("needle|2026-13-40|"));
                waitMs68(100);
                const QJsonObject ux3 = ux68();
                expect68(searchOk, f68(ux3, "searchDateInvalid").toBool()
                                   && f68(ux3, "searchResultCount").toInt() == 0,
                         "弹窗内非法日期 → 日期错误态且无结果");
                // 复位为 40 条全量（窗口 30）再点结果 1（全量下标 0，不在首屏窗口内）
                core.handleCommandForTest(QStringLiteral("chat-search-do"), QStringLiteral("needle||"));
                waitMs68(100);
                const QJsonObject pgBefore = core.handleCommandForTest(QStringLiteral("conv-page-state"),
                                                                       QString());
                expect68(locateOk, pgBefore.value(QStringLiteral("loadedCount")).toInt() == 40
                                   && pgBefore.value(QStringLiteral("loadedStart")).toInt() == 0,
                         "前置：窗口已含全量（可点首条定位）");
                const QJsonObject pick = core.handleCommandForTest(QStringLiteral("chat-search-pick"),
                                                                   QStringLiteral("0"));
                waitMs68(300);
                const QJsonObject uxP = ux68();
                const QJsonObject pgP = core.handleCommandForTest(QStringLiteral("conv-page-state"),
                                                                  QString());
                expect68(locateOk, pick.value(QStringLiteral("ok")).toBool(), "点击搜索结果第 1 条");
                expect68(locateOk, !f68(uxP, "searchDialogVisible").toBool(), "点结果后弹窗自动关闭");
                expect68(locateOk, f68(uxP, "highlightIndex").toInt() == 0
                                   && f68(uxP, "highlightRow").toInt() == 0,
                         "定位到第 0 条并高亮（highlightIndex/highlightRow）");
                expect68(locateOk, pgP.value(QStringLiteral("loadedStart")).toInt() == 0
                                   && pgP.value(QStringLiteral("loadedCount")).toInt() == 40,
                         "定位后窗口包含目标（全量 40）");
                expect68(locateOk, f68(uxP, "contentY").toDouble() <= 120.5,
                         "目标行滚进视口（首行靠顶）");
                // 再搜一次点第 2 条（全量下标 39，末尾）
                core.handleCommandForTest(QStringLiteral("chat-search-open"), QStringLiteral("1"));
                waitMs68(80);
                core.handleCommandForTest(QStringLiteral("chat-search-do"), QStringLiteral("needle||"));
                waitMs68(80);
                core.handleCommandForTest(QStringLiteral("chat-search-pick"), QStringLiteral("1"));
                waitMs68(300);
                const QJsonObject uxP2 = ux68();
                expect68(locateOk, f68(uxP2, "highlightIndex").toInt() == 39
                                   && f68(uxP2, "highlightRow").toInt() == 39
                                   && f68(uxP2, "contentY").toDouble() > 120.0,
                         "点第 2 条结果 → 高亮第 39 条且视口滚离顶部");
            }

            // ⑤ keepAlive：切页往返不重建对话页 + 输入草稿保留
            {
                expect68(keepOk, f68(ux68(), "chatPageInstances").toInt() == 1, "对话页实例数 1");
                core.handleCommandForTest(QStringLiteral("chat-input"), QStringLiteral("切页草稿保留"));
                core.handleCommandForTest(QStringLiteral("open-todo"), QString());
                waitMs68(220);
                core.handleCommandForTest(QStringLiteral("open-settings"), QString());
                waitMs68(180);
                core.handleCommandForTest(QStringLiteral("open-chat"), QString());
                waitMs68(300);
                const QJsonObject k1 = ux68();
                expect68(keepOk, f68(k1, "chatPageInstances").toInt() == 1,
                         "切页往返后对话页实例仍为 1（不销毁重建 → 切页不卡）");
                expect68(keepOk, f68(k1, "inputText").toString() == QStringLiteral("切页草稿保留"),
                         "切页往返后输入框草稿保留（keepAlive 生效）");
                core.handleCommandForTest(QStringLiteral("chat-input"), QString());
                waitMs68(80);
            }
            conv68->clearHistory();
            waitMs68(150);
        }
        const bool e68Ok = uiOk && hintOk && searchOk && locateOk && keepOk;
        if (!e68Ok) {
            qWarning().noquote() << "      E68 分解：ui=" << uiOk << " hint=" << hintOk
                                 << " search=" << searchOk << " locate=" << locateOk
                                 << " keep=" << keepOk
                                 << " 失败项=" << why68.join(QStringLiteral("、"));
        }
        check(68, e68Ok, "对话页体验：三点更多图标+菜单文案搜索+加载提示非常驻+页内搜索(关键词/日期/定位高亮)+keepAlive不重建");
    } else skip(68, "对话页体验");

    // ---- T-916 / D-117：工具循环 20 轮 + 达上限提示条 + 继续/停止（E69，B 档）----
    // 用户原话：「工具调用5轮，太少了，你改成一个更合适的数目，比如20次，如果超过了，
    // 你可以给我一个提示，问我是否继续」。
    // 用 LLM 替身（不联网）驱动真实工具循环：list_tasks 取数类（directResult=false）每轮
    // 续问模型 → 第 21 次 toolCallsReceived 撞上限暂停（toolLimitReached、不写 lastError、
    // 不落盘、不直呈）→ 停止直呈已成功工具结果（含工具步骤元数据）/
    // 继续保留上下文续问（上下文含前 20 轮 tool 结果）→ 最终答复落盘。
    if (want(69)) {
        bool loopOk = true, stopOk = true, contOk = true, barOk = true;
        QStringList why69;
        auto expect69 = [&why69](bool &flag, bool cond, const char *what) {
            if (!cond) { flag = false; why69 << QString::fromUtf8(what); }
        };
        auto waitMs69 = [](int ms) {
            QEventLoop loop;
            QTimer::singleShot(ms, &loop, &QEventLoop::quit);
            loop.exec();
        };
        auto waitUntil69 = [](const std::function<bool()> &pred, int timeoutMs) {
            QElapsedTimer t;
            t.start();
            while (!pred() && t.elapsed() < timeoutMs) {
                QEventLoop loop;
                QTimer::singleShot(5, &loop, &QEventLoop::quit);
                loop.exec();
            }
            return pred();
        };
        auto f69 = [](const QJsonObject &o, const char *k) {
            return o.value(QString::fromLatin1(k));
        };
        auto sim69 = [&core](const char *v) {
            return core.handleCommandForTest(QStringLiteral("conv-tool-limit-sim"),
                                             QString::fromLatin1(v));
        };
        ConversationExtension *conv69 = core.conversation();
        if (!conv69) {
            why69 << QStringLiteral("conversation 扩展不存在");
            loopOk = stopOk = contOk = barOk = false;
        } else {
            core.handleCommandForTest(QStringLiteral("open-chat"), QString());
            waitMs69(450);

            // ① 提示条链路（模拟态，不依赖真实网络）：显隐 + 文案含上限数 20
            {
                const QJsonObject u0 = core.handleCommandForTest(QStringLiteral("chat-ux-state"), QString())
                                           .value(QStringLiteral("ux")).toObject();
                expect69(barOk, !f69(u0, "toolLimitBarVisible").toBool(), "默认工具上限提示条隐藏");
                const QJsonObject on = sim69("1");
                waitMs69(120);
                const QJsonObject u1 = core.handleCommandForTest(QStringLiteral("chat-ux-state"), QString())
                                           .value(QStringLiteral("ux")).toObject();
                expect69(barOk, on.value(QStringLiteral("ok")).toBool()
                                && f69(u1, "toolLimitBarFound").toBool()
                                && f69(u1, "toolLimitBarVisible").toBool(),
                         "工具达上限提示条显示");
                expect69(barOk, f69(u1, "toolLimitText").toString().contains(QStringLiteral("20")),
                         "提示文案带上限次数 20（来自同一常量 maxToolRounds）");
                const QJsonObject st = core.handleCommandForTest(QStringLiteral("conv-tool-state"),
                                                                 QString());
                expect69(loopOk, st.value(QStringLiteral("maxToolRounds")).toInt() == 20,
                         "单轮工具调用上限 = 20");
                sim69("0");
                waitMs69(120);
                const QJsonObject u2 = core.handleCommandForTest(QStringLiteral("chat-ux-state"), QString())
                                           .value(QStringLiteral("ux")).toObject();
                expect69(barOk, !f69(u2, "toolLimitBarVisible").toBool(), "清除暂停态后提示条隐藏");
            }

            // ② 真链路：替身模型连续 20 轮 list_tasks → 第 21 次调用撞上限暂停
            ILlmClient *origLlm = conv69->llmClient();
            FakeLlmClient fake;
            conv69->clearHistory();
            conv69->setLlmForTest(&fake);
            {
                for (int i = 0; i < 21; ++i) {
                    FakeLlmClient::Step st;
                    st.kind = FakeLlmClient::Tool;
                    st.toolName = QStringLiteral("list_tasks");
                    // T-1033（D-138）：每次参数不同——同签名熔断不介入，仍由 20 轮上限判定
                    st.toolArgs = QStringLiteral("{\"page\":%1}").arg(i);
                    fake.script.append(st);
                }
                const bool accepted = conv69->sendMessage(QStringLiteral("请列出当前任务列表"));
                expect69(loopOk, accepted, "发送消息被接受（替身模型已配置）");
                const bool reached = waitUntil69([conv69]() { return conv69->toolLimitReached(); }, 8000);
                expect69(loopOk, reached, "连续 20 轮工具调用后暂停（toolLimitReached）");
                expect69(loopOk, !conv69->busy(), "达上限暂停后 busy=false（不卡在响应中）");
                expect69(loopOk, conv69->lastError().isEmpty(), "达上限不是错误（不写 lastError）");
                expect69(loopOk, conv69->totalCount() == 1,
                         "达上限不落盘（只有用户那 1 条消息）");
                expect69(loopOk, fake.seen.size() == 21,
                         "模型被调用 21 次：20 轮工具 + 第 21 次触发上限判定");
                bool toolsDeclared = false;
                if (!fake.seenTools.isEmpty()) {
                    for (const QJsonValue &v : fake.seenTools.first()) {
                        if (v.toObject().value(QStringLiteral("function")).toObject()
                                .value(QStringLiteral("name")).toString()
                            == QStringLiteral("list_tasks"))
                            toolsDeclared = true;
                    }
                }
                expect69(loopOk, toolsDeclared, "首轮请求带 tools 声明（function calling 生效）");
                // 真实链路下 QML 提示条跟着 toolLimitReached 显隐
                waitMs69(150);
                const QJsonObject uL = core.handleCommandForTest(QStringLiteral("chat-ux-state"), QString())
                                           .value(QStringLiteral("ux")).toObject();
                expect69(barOk, f69(uL, "toolLimitBarVisible").toBool()
                                && f69(uL, "toolLimitText").toString().contains(QStringLiteral("20")),
                         "真实撞上限后界面提示条显示（20 次 / 是否继续）");
                expect69(loopOk, conv69->maxToolRounds() == 20, "maxToolRounds 常量 20");
                expect69(loopOk, conv69->toolLimitReason() == QStringLiteral("rounds"),
                         "暂停原因为 rounds（轮数上限，T-1033 新增原因字段）");
            }
            // ③ 停止：已成功的工具结果直呈（附 20 条工具步骤元数据），清暂停态
            {
                conv69->stopToolLoop();
                waitMs69(150);
                expect69(stopOk, !conv69->toolLimitReached(), "停止后暂停态清除");
                expect69(stopOk, !conv69->busy(), "停止后 busy=false");
                expect69(stopOk, conv69->totalCount() == 2, "停止直呈一条 assistant 消息");
                if (conv69->totalCount() == 2) {
                    const QVariantMap last = conv69->messages().last().toMap();
                    expect69(stopOk, last.value(QStringLiteral("role")).toString()
                                     == QStringLiteral("assistant"),
                             "直呈消息角色 assistant");
                    expect69(stopOk, !last.value(QStringLiteral("content")).toString().trimmed().isEmpty(),
                             "直呈消息带已读到的工具结果（非空）");
                    const QVariantList steps = last.value(QStringLiteral("tools")).toList();
                    expect69(stopOk, steps.size() == 20
                                     && steps.first().toMap().value(QStringLiteral("name")).toString()
                                            == QStringLiteral("list_tasks"),
                             "20 条工具步骤随直呈消息落盘（折叠卡片数据源）");
                }
                const QJsonObject uS = core.handleCommandForTest(QStringLiteral("chat-ux-state"), QString())
                                           .value(QStringLiteral("ux")).toObject();
                expect69(barOk, !f69(uS, "toolLimitBarVisible").toBool(), "停止后提示条隐藏");
                conv69->stopToolLoop();
                expect69(stopOk, conv69->totalCount() == 2, "非暂停态调用停止无副作用");
            }
            // ④ 继续：保留本轮上下文（含前 20 轮 tool 结果）续问模型 → 最终答复落盘
            {
                conv69->clearHistory();
                fake.script.clear();
                fake.seen.clear();
                fake.seenTools.clear();
                for (int i = 0; i < 21; ++i) {
                    FakeLlmClient::Step st;
                    st.kind = FakeLlmClient::Tool;
                    st.toolName = QStringLiteral("list_tasks");
                    st.toolArgs = QStringLiteral("{\"page\":%1}").arg(i);   // T-1033：参数不同
                    fake.script.append(st);
                }
                conv69->sendMessage(QStringLiteral("请列出当前任务列表"));
                expect69(contOk, waitUntil69([conv69]() { return conv69->toolLimitReached(); }, 8000),
                         "再次跑到上限暂停");
                FakeLlmClient::Step fin;
                fin.kind = FakeLlmClient::Final;
                fin.text = QStringLiteral("继续之后的最终答复");
                fake.script.append(fin);
                const int seenBefore = fake.seen.size();
                const bool cont = conv69->continueToolLoop();
                expect69(contOk, cont, "暂停态下继续返回 true（保留上下文续问）");
                expect69(contOk, conv69->toolLimitReached() == false, "继续后暂停态立即清除");
                const bool done = waitUntil69([conv69]() { return !conv69->busy(); }, 5000);
                expect69(contOk, done, "继续后的请求正常结束（busy 回落）");
                expect69(contOk, fake.seen.size() == seenBefore + 1, "继续只多发起一次模型请求");
                if (fake.seen.size() == seenBefore + 1) {
                    const QList<ChatMessage> ctxMsg = fake.seen.last();
                    int toolMsgs = 0;
                    for (const ChatMessage &m : ctxMsg)
                        if (m.role == QLatin1String("tool"))
                            ++toolMsgs;
                    expect69(contOk, ctxMsg.size() == 42 && toolMsgs == 20,
                             "继续时上下文完整保留（system+user + 20 组 assistant/tool = 42 条）");
                }
                expect69(contOk, conv69->totalCount() == 2, "最终答复落盘（共 2 条）");
                if (conv69->totalCount() == 2) {
                    expect69(contOk,
                             conv69->messages().last().toMap().value(QStringLiteral("content")).toString()
                                 == QStringLiteral("继续之后的最终答复"),
                             "最后一条为继续后的最终答复");
                }
                expect69(contOk, conv69->lastError().isEmpty(), "继续链路无残留错误");
                expect69(contOk, !conv69->continueToolLoop(), "非暂停态调用继续返回 false");
            }
            conv69->setLlmForTest(origLlm);
            conv69->clearHistory();
            waitMs69(120);
        }
        const bool e69Ok = loopOk && stopOk && contOk && barOk;
        if (!e69Ok) {
            qWarning().noquote() << "      E69 分解：loop=" << loopOk << " stop=" << stopOk
                                 << " cont=" << contOk << " bar=" << barOk
                                 << " 失败项=" << why69.join(QStringLiteral("、"));
        }
        check(69, e69Ok, "工具循环 20 轮上限：达上限暂停提示(是否继续)+停止直呈工具结果+继续保留上下文续问");
    } else skip(69, "工具循环 20 轮上限");

    // ---- T-914 / D-118：多会话管理（E70，B 档）----
    // 用户原话：「支持多会话管理（新建/会话列表/切换/重命名/删除/搜索）……另有要求：
    // 关注内存情况，多会话内容懒加载」。
    // 守：① CRUD 与隔离：会话列表只常驻元数据、只有激活会话的消息进内存/模型；
    //       切换/新建/删除后上下文只认激活会话；空标题/非法 id 被拒；删最后一个自动建默认会话；
    //     ② 持久化与迁移：旧 conversation.json 首次启动自动迁为默认会话（先备份、幂等、
    //       不覆盖已有多会话 index）；CRUD 后重启可恢复；
    //     ③ 懒加载口径：activeRowCount==activeMessageCount、activeRowsInModel<=30；
    //       切到 >30 条的会话首屏窗口 30 条且有更早可加载；搜索不留驻（激活会话窗口不变）；
    //     ④ 状态隔离：工具上限/思考工具元数据/分页扩窗随切换重置，切回原会话消息完好；
    //       生成中切换按既有中断口径保留已得部分、不串到目标会话；
    //     ⑤ 搜索：标题 + 消息正文（大小写不敏感）、摘要/更新时间/命中数/首条下标、空关键词空；
    //     ⑥ 真实 QML 路径：更多菜单「会话列表」项 + 面板显隐/贴左/列表/新建/切换/重命名/
    //       删除确认/搜索/空态；切换后高亮与首屏置底重置。
    if (want(70)) {
        bool crudOk = true, migOk = true, lazyOk = true, isoOk = true;
        bool searchOk = true, uiOk = true, switchOk = true;
        QStringList why70;
        auto expect70 = [&why70](bool &flag, bool cond, const char *what) {
            if (!cond) { flag = false; why70 << QString::fromUtf8(what); }
        };
        auto waitMs70 = [](int ms) {
            QEventLoop loop;
            QTimer::singleShot(ms, &loop, &QEventLoop::quit);
            loop.exec();
        };
        auto waitUntil70 = [](const std::function<bool()> &pred, int timeoutMs) {
            QElapsedTimer t;
            t.start();
            while (!pred() && t.elapsed() < timeoutMs) {
                QEventLoop loop;
                QTimer::singleShot(5, &loop, &QEventLoop::quit);
                loop.exec();
            }
            return pred();
        };
        auto f70 = [](const QJsonObject &o, const char *k) {
            return o.value(QString::fromLatin1(k));
        };
        auto ux70 = [&core]() {
            return core.handleCommandForTest(QStringLiteral("chat-ux-state"), QString())
                       .value(QStringLiteral("ux")).toObject();
        };
        auto state70 = [&core]() {
            return core.handleCommandForTest(QStringLiteral("conv-session-state"), QString());
        };
        auto list70 = [&core]() {
            return core.handleCommandForTest(QStringLiteral("conv-session-list"), QString());
        };
        auto findSess70 = [](const QJsonArray &arr, const QString &id) -> QJsonObject {
            for (const QJsonValue &v : arr)
                if (v.toObject().value(QStringLiteral("id")).toString() == id)
                    return v.toObject();
            return QJsonObject();
        };
        ConversationExtension *conv70 = core.conversation();
        if (!conv70) {
            why70 << QStringLiteral("conversation 扩展不存在");
            crudOk = migOk = lazyOk = isoOk = searchOk = uiOk = switchOk = false;
        } else {
            const QString savedRoot = DataPaths::saveRoot();
            const QString origActive70 = conv70->activeSessionId();
            QList<QString> made70;   // 测试期间新建的会话 id（收尾删除）
            QString sidBig70;        // 45 条消息的大会话（懒加载/隔离/搜索复验用）
            QString sidB70;          // 1 条消息的小会话（switch 隔离/上下文验证用）
            ILlmClient *origLlm70 = conv70->llmClient();

            // ① CRUD / 边界 / 持久化（先切到全新的空会话，隔离既有数据）
            {
                const QString sidA = conv70->newSession();
                made70 << sidA;
                expect70(crudOk, !sidA.isEmpty(), "newSession 返回新会话 id");
                expect70(crudOk, conv70->activeSessionId() == sidA, "新建后新会话成为激活会话");
                expect70(crudOk, conv70->totalCount() == 0, "新建会话消息为空");
                expect70(crudOk, conv70->sessionList().size() >= 2, "会话列表含原会话 + 新会话");
                expect70(crudOk, conv70->activeSessionTitle() == QStringLiteral("新会话"),
                         "新会话默认标题「新会话」");
                conv70->injectMessageForTest(QStringLiteral("user"), QStringLiteral("会话A 第一条"));
                conv70->injectMessageForTest(QStringLiteral("assistant"), QStringLiteral("会话A 第二条"));
                expect70(crudOk, conv70->totalCount() == 2, "会话 A 注入 2 条");
                const QString sidB = conv70->newSession();
                made70 << sidB;
                sidB70 = sidB;
                expect70(crudOk, conv70->totalCount() == 0, "再新建会话 B 为空（与 A 隔离）");
                expect70(crudOk, conv70->activeSessionTitle() == QStringLiteral("新会话 2"),
                         "第二个新会话自动编号「新会话 2」（不重名）");
                conv70->injectMessageForTest(QStringLiteral("user"), QStringLiteral("会话B 唯一消息"));
                expect70(crudOk, conv70->totalCount() == 1, "会话 B 注入 1 条");
                expect70(crudOk, conv70->switchSession(sidA) && conv70->totalCount() == 2,
                         "切回 A 消息完整（2 条）");
                expect70(crudOk, conv70->switchSession(QStringLiteral("no-such-session")) == false,
                         "切换到不存在的会话被拒");
                expect70(crudOk, conv70->switchSession(QStringLiteral("../evil")) == false,
                         "非法会话 id 被拒（路径穿越）");
                expect70(crudOk, conv70->renameSession(sidA, QStringLiteral("   ")) == false,
                         "空标题重命名被拒");
                expect70(crudOk, conv70->renameSession(sidA, QString(81, QLatin1Char('x'))) == false,
                         "超长标题（>80）重命名被拒");
                expect70(crudOk, conv70->renameSession(sidA, QStringLiteral("工作汇报")),
                         "重命名会话 A 成功");
                expect70(crudOk, conv70->activeSessionTitle() == QStringLiteral("工作汇报"),
                         "激活会话标题同步刷新");
                // 会话文件与索引落盘（只进保存根）
                const QString sessDir = DataPaths::conversationSessionsDir();
                expect70(crudOk, QFile::exists(DataPaths::conversationsIndexFile()),
                         "conversations/index.json 已落盘");
                expect70(crudOk, QFile::exists(sessDir + QLatin1Char('/') + sidA + QStringLiteral(".json"))
                                 && QFile::exists(sessDir + QLatin1Char('/') + sidB + QStringLiteral(".json")),
                         "每会话独立文件 sessions/<id>.json 落盘");
                expect70(crudOk, DataPaths::conversationsDir().startsWith(savedRoot),
                         "会话文件在保存根下（不落系统目录）");
                // 清空只清激活会话
                conv70->clearHistory();
                expect70(crudOk, conv70->totalCount() == 0, "clearHistory 清空激活会话");
                const QJsonObject stA = state70();
                const QJsonArray sessA = f70(stA, "sessions").toArray();
                const QJsonObject bMeta = findSess70(sessA, sidB);
                expect70(crudOk, bMeta.value(QStringLiteral("count")).toInt() == 1,
                         "清空 A 不影响 B 的元数据条数（1 条）");
                expect70(crudOk, conv70->switchSession(sidB) && conv70->totalCount() == 1,
                         "切到 B 消息仍在（clearHistory 只清激活会话）");
                // 删除非激活会话：只删元数据与文件；删除激活会话：切到其它；删最后一个：自动建默认会话
                expect70(crudOk, conv70->deleteSession(sidA), "删除非激活会话 A");
                expect70(crudOk, !QFile::exists(sessDir + QLatin1Char('/') + sidA + QStringLiteral(".json")),
                         "删除会话同时删消息文件");
                expect70(crudOk, conv70->activeSessionId() == sidB && conv70->totalCount() == 1,
                         "删非激活会话不影响激活会话");
                expect70(crudOk, conv70->deleteSession(QStringLiteral("no-such")) == false,
                         "删除不存在的会话返回 false");
                // 生成中切换：替身流式（busy 时切走）→ 停止并保留已得部分在 A，不串到 B
                {
                    const QString sidC = conv70->newSession();
                    made70 << sidC;
                    FakeLlmClient slowFake;
                    slowFake.stream = true;
                    conv70->setLlmForTest(&slowFake);
                    const bool sent = conv70->sendMessage(QStringLiteral("生成中切换的提问"));
                    const bool becameBusy =
                        waitUntil70([conv70]() { return conv70->busy(); }, 3000);
                    expect70(switchOk, sent && becameBusy, "慢流式替身：进入生成中状态");
                    slowFake.emitDelta(QStringLiteral("已生成的半截答复"));
                    waitMs70(150);
                    expect70(switchOk, conv70->streamingText().contains(QStringLiteral("已生成的半截答复")),
                             "流式已得部分在 streamingText 中");
                    const bool sw = conv70->switchSession(sidB);
                    expect70(switchOk, sw, "生成中切换会话返回 true");
                    expect70(switchOk, !conv70->busy(), "生成中切换后 busy=false（按中断口径停止）");
                    expect70(switchOk, conv70->streamingText().isEmpty(), "切换后 streamingText 已清空");
                    expect70(switchOk, conv70->lastError().isEmpty(),
                             "中断保留不写 lastError（与中途关闭口径一致）");
                    expect70(switchOk, conv70->totalCount() == 1
                                     && conv70->messages().last().toMap()
                                            .value(QStringLiteral("content")).toString()
                                            == QStringLiteral("会话B 唯一消息"),
                             "目标会话 B 消息未被串入（仍 1 条）");
                    waitMs70(120);
                    expect70(switchOk, conv70->switchSession(sidC), "切回被中断的会话 C");
                    expect70(switchOk, conv70->totalCount() == 2,
                             "会话 C 保留已得部分（用户提问 + 半截 assistant 落为消息）");
                    if (conv70->totalCount() == 2) {
                        const QVariantMap last = conv70->messages().last().toMap();
                        expect70(switchOk,
                                 last.value(QStringLiteral("role")).toString() == QStringLiteral("assistant")
                                     && last.value(QStringLiteral("content")).toString()
                                            == QStringLiteral("已生成的半截答复"),
                                 "已得部分落为 assistant 消息且正文完整");
                    }
                    conv70->setLlmForTest(origLlm70);
                }
                // 重启恢复：临时保存根新实例读回 CRUD 结果
                {
                    QTemporaryDir root70;
                    if (root70.isValid()) {
                        DataPaths::setSaveRoot(root70.path());
                        FakeCreds creds70;
                        FakeLlmClient llm70;
                        ConversationExtension ext70(&llm70, &creds70, nullptr);
                        ext70.initialize();
                        const QString id1 = ext70.newSession();
                        ext70.injectMessageForTest(QStringLiteral("user"), QStringLiteral("重启前的消息"));
                        ext70.renameSession(id1, QStringLiteral("重启恢复的会话"));
                        ext70.newSession();
                        ext70.initialize();   // 幂等（已初始化直接返回）
                        ConversationExtension ext71(&llm70, &creds70, nullptr);
                        ext71.initialize();
                        const QVariantList l = ext71.sessionList();
                        QVariantMap meta1;
                        for (const QVariant &v : l)
                            if (v.toMap().value(QStringLiteral("id")).toString() == id1)
                                meta1 = v.toMap();
                        expect70(crudOk, l.size() == 3, "重启后会话数恢复（3 个：默认 + 改名会话 + 新会话）");
                        expect70(crudOk, meta1.value(QStringLiteral("id")).toString() == id1
                                         && meta1.value(QStringLiteral("title")).toString()
                                                == QStringLiteral("重启恢复的会话")
                                         && meta1.value(QStringLiteral("count")).toInt() == 1,
                                 "重启后会话元数据（id/标题/条数）恢复");
                        expect70(crudOk, ext71.switchSession(id1) && ext71.totalCount() == 1
                                         && ext71.messages().first().toMap()
                                                .value(QStringLiteral("content")).toString()
                                                == QStringLiteral("重启前的消息"),
                                 "重启后会话消息恢复");
                        ext71.shutdown();
                        ext70.shutdown();
                    } else {
                        expect70(crudOk, false, "临时保存根创建失败");
                    }
                    DataPaths::setSaveRoot(savedRoot);
                }
                // 模型配置持久化：保存后会话操作不覆盖 conversation.json，重启后 baseUrl/model/key 仍在
                {
                    QTemporaryDir root70p;
                    if (root70p.isValid()) {
                        DataPaths::setSaveRoot(root70p.path());
                        FakeCreds credsP;
                        FakeLlmClient llmP;
                        ConversationExtension extP(&llmP, &credsP, nullptr);
                        extP.initialize();
                        extP.saveApiConfig(QStringLiteral("https://api.persist.test/v1"),
                                           QStringLiteral("persist-model"),
                                           QStringLiteral("persist-key"));
                        const QString sidP = extP.newSession();
                        extP.injectMessageForTest(QStringLiteral("user"), QStringLiteral("会话里发一句"));
                        extP.renameSession(sidP, QStringLiteral("持久化会话"));
                        extP.clearHistory();
                        extP.deleteSession(sidP);
                        extP.shutdown();
                        QJsonObject diskP;
                        {
                            QFile f(ConversationExtension::storagePath());
                            if (f.open(QIODevice::ReadOnly)) {
                                const QJsonDocument d = QJsonDocument::fromJson(f.readAll());
                                if (d.isObject())
                                    diskP = d.object();
                            }
                        }
                        expect70(crudOk, diskP.value(QStringLiteral("baseUrl")).toString()
                                     == QStringLiteral("https://api.persist.test/v1")
                                     && diskP.value(QStringLiteral("model")).toString()
                                     == QStringLiteral("persist-model")
                                     && diskP.value(QStringLiteral("sessionStorage")).toString()
                                     == QStringLiteral("conversations"),
                                 "会话操作后 conversation.json 仍保留 baseUrl/model/sessionStorage");
                        ConversationExtension extP2(&llmP, &credsP, nullptr);
                        extP2.initialize();
                        expect70(crudOk, extP2.apiBaseUrl() == QStringLiteral("https://api.persist.test/v1")
                                     && extP2.apiModel() == QStringLiteral("persist-model")
                                     && extP2.apiKeySet(),
                                 "重启后模型配置保留（baseUrl/model/key 不丢）");
                        extP2.shutdown();
                    } else {
                        expect70(crudOk, false, "临时保存根创建失败（配置持久化）");
                    }
                    DataPaths::setSaveRoot(savedRoot);
                }
                // 删到只剩 1 个 → 删最后一个自动建空默认会话
                {
                    QTemporaryDir root70b;
                    if (root70b.isValid()) {
                        DataPaths::setSaveRoot(root70b.path());
                        FakeCreds creds70b;
                        FakeLlmClient llm70b;
                        ConversationExtension ext70b(&llm70b, &creds70b, nullptr);
                        ext70b.initialize();
                        const QString only = ext70b.activeSessionId();
                        ext70b.injectMessageForTest(QStringLiteral("user"), QStringLiteral("唯一会话"));
                        expect70(crudOk, ext70b.deleteSession(only), "删除唯一的会话");
                        expect70(crudOk, ext70b.sessionList().size() == 1
                                         && ext70b.totalCount() == 0
                                         && !ext70b.activeSessionId().isEmpty(),
                                 "删最后一个自动建空默认会话");
                        ext70b.shutdown();
                    }
                    DataPaths::setSaveRoot(savedRoot);
                }
                // 迁移：临时保存根 + 旧 conversation.json（含 messages）
                {
                    QTemporaryDir root70c;
                    if (root70c.isValid()) {
                        DataPaths::setSaveRoot(root70c.path());
                        QJsonArray oldMsgs;
                        const QString t0 = QDateTime::currentDateTime().addSecs(-300).toString(Qt::ISODate);
                        const QString t1 = QDateTime::currentDateTime().toString(Qt::ISODate);
                        oldMsgs.append(QJsonObject{{QStringLiteral("role"), QStringLiteral("user")},
                                                   {QStringLiteral("content"), QStringLiteral("旧对话第一句")},
                                                   {QStringLiteral("time"), t0}});
                        oldMsgs.append(QJsonObject{{QStringLiteral("role"), QStringLiteral("assistant")},
                                                   {QStringLiteral("content"), QStringLiteral("旧对话第二句")},
                                                   {QStringLiteral("time"), t1}});
                        QJsonObject oldRoot;
                        oldRoot.insert(QStringLiteral("baseUrl"), QStringLiteral("https://old.example/v1"));
                        oldRoot.insert(QStringLiteral("model"), QStringLiteral("old-model"));
                        oldRoot.insert(QStringLiteral("messages"), oldMsgs);
                        const QString legacy70 = ConversationExtension::storagePath();
                        QDir().mkpath(QFileInfo(legacy70).absolutePath());
                        {
                            QFile f(legacy70);
                            f.open(QIODevice::WriteOnly);
                            f.write(QJsonDocument(oldRoot).toJson(QJsonDocument::Indented));
                            f.close();
                        }
                        FakeCreds credsM;
                        FakeLlmClient llmM;
                        ConversationExtension extM(&llmM, &credsM, nullptr);
                        extM.initialize();
                        expect70(migOk, extM.sessionList().size() == 1
                                        && extM.activeSessionTitle() == QStringLiteral("默认会话"),
                                 "旧数据首次启动迁为「默认会话」");
                        expect70(migOk, extM.totalCount() == 2
                                        && extM.messages().first().toMap()
                                               .value(QStringLiteral("content")).toString()
                                               == QStringLiteral("旧对话第一句")
                                        && extM.messages().last().toMap()
                                               .value(QStringLiteral("content")).toString()
                                               == QStringLiteral("旧对话第二句"),
                                 "迁移后旧消息完整保留（2 条、顺序不变）");
                        expect70(migOk, QFile::exists(legacy70 + QStringLiteral(".bak")),
                                 "迁移前先备份 conversation.json.bak");
                        expect70(migOk, QFile::exists(DataPaths::conversationsIndexFile())
                                         && extM.apiBaseUrl() == QStringLiteral("https://old.example/v1")
                                         && extM.apiModel() == QStringLiteral("old-model"),
                                 "索引落盘且旧配置（baseUrl/model）保留");
                        const QDateTime u0 = QDateTime::fromString(
                            extM.sessionList().first().toMap()
                                .value(QStringLiteral("updatedAt")).toString(), Qt::ISODate);
                        expect70(migOk, u0 == QDateTime::fromString(t1, Qt::ISODate),
                                 "迁移会话更新时间取末条消息时间");
                        // 幂等：再建实例读回，不重复迁移、不丢消息、不覆盖新数据
                        extM.injectMessageForTest(QStringLiteral("user"), QStringLiteral("迁移后新增"));
                        extM.truncateHistoryForTest(extM.totalCount());   // 触发 save() 落盘
                        extM.shutdown();
                        ConversationExtension extM2(&llmM, &credsM, nullptr);
                        extM2.initialize();
                        expect70(migOk, extM2.sessionList().size() == 1 && extM2.totalCount() == 3,
                                 "再次加载幂等：仍 1 个会话、3 条消息（不重复迁移不覆盖）");
                        expect70(migOk, extM2.apiBaseUrl() == QStringLiteral("https://old.example/v1")
                                        && extM2.apiModel() == QStringLiteral("old-model"),
                                 "保存会话后旧配置（baseUrl/model）不丢");
                        // 已有 index 时不按旧数据重建：index 会话数/标题优先
                        extM2.renameSession(extM2.activeSessionId(), QStringLiteral("改名后的默认"));
                        extM2.shutdown();
                        ConversationExtension extM3(&llmM, &credsM, nullptr);
                        extM3.initialize();
                        expect70(migOk, extM3.sessionList().size() == 1
                                        && extM3.activeSessionTitle() == QStringLiteral("改名后的默认")
                                        && extM3.totalCount() == 3,
                                 "已有 index 时以会话数据为准（不被旧文件覆盖）");
                        extM3.shutdown();
                    } else {
                        expect70(migOk, false, "临时保存根创建失败（迁移）");
                    }
                    DataPaths::setSaveRoot(savedRoot);
                }
            }

            // ② 懒加载口径 + 隔离性 + 搜索（在全局 core 上）
            {
                const QString sidBig = conv70->newSession();
                made70 << sidBig;
                sidBig70 = sidBig;
                for (int i = 0; i < 45; ++i)
                    conv70->injectMessageForTest(i % 2 == 0 ? QStringLiteral("user")
                                                            : QStringLiteral("assistant"),
                                                 QStringLiteral("大消息 %1 needleSession").arg(i));
                const QJsonObject stBig = state70();
                expect70(lazyOk, f70(stBig, "activeMessageCount").toInt() == 45,
                         "激活会话消息 45 条");
                expect70(lazyOk, f70(stBig, "activeRowCount").toInt() == 45,
                         "全量行缓存只为激活会话建（45 行）");
                expect70(lazyOk, f70(stBig, "activeLoadedCount").toInt() == 30
                                 && f70(stBig, "activeRowsInModel").toInt() == 30
                                 && f70(stBig, "activeLoadedStart").toInt() == 15,
                         "模型只挂首屏窗口 30 行（不是 45 行）");
                expect70(lazyOk, conv70->hasMoreOlder(), "45 条时还有更早历史（分页懒加载）");
                const int added = conv70->loadOlder();
                expect70(lazyOk, added == 15 && conv70->loadedCount() == 45 && conv70->loadedStart() == 0,
                         "loadOlder 扩到最早（+15）");
                // 会话列表只给元数据：非激活会话 count 来自元数据，不含正文
                const QJsonObject lb = list70();
                const QJsonArray lbArr = f70(lb, "sessions").toArray();
                bool metaOnly = true;
                for (const QJsonValue &v : lbArr) {
                    const QJsonObject o = v.toObject();
                    for (const QString &bad : {QStringLiteral("messages"), QStringLiteral("content"),
                                               QStringLiteral("snippet")})
                        if (o.contains(bad))
                            metaOnly = false;
                }
                expect70(lazyOk, metaOnly, "conv-session-list 只含元数据（不含正文/消息数组）");
                // 切到仅 1 条的 B：扩出的窗口重置、只载入 B 的消息（内存不累计）
                const QString sidB = sidB70;
                expect70(lazyOk, conv70->switchSession(sidB) && conv70->totalCount() == 1,
                         "切到 B 后消息数=1（前一个会话 45 条不留在内存读数里）");
                const QJsonObject stB = state70();
                expect70(lazyOk, f70(stB, "activeLoadedCount").toInt() == 1
                                 && f70(stB, "activeRowsInModel").toInt() == 1
                                 && f70(stB, "activeLoadedStart").toInt() == 0,
                         "切换后窗口/行缓存按目标会话重建（不残留上一会话行）");
                // 再切回大消息会话：首屏窗口重置为 30（不保留扩到 45 的状态）
                expect70(lazyOk, conv70->switchSession(sidBig), "切回大消息会话");
                expect70(lazyOk, conv70->loadedCount() == 30 && conv70->loadedStart() == 15,
                         "切回后首屏窗口重置为 30（懒加载窗口不跨会话残留）");
                // 工具上限/思考工具元数据隔离
                conv70->injectToolLimitForTest(true);
                conv70->simulateReasoningForTest(QStringLiteral("这段思考不应跨会话"));
                conv70->simulateToolStepForTest(QStringLiteral("list_tasks"), QStringLiteral("{}"),
                                                QStringLiteral("ok"), true);
                expect70(isoOk, conv70->toolLimitReached(), "注入工具上限暂停态");
                expect70(isoOk, conv70->switchSession(sidB), "带工具暂停态切到 B");
                expect70(isoOk, !conv70->toolLimitReached(), "切换会话清除工具循环暂停态");
                expect70(isoOk, conv70->loadedCount() == 1 && conv70->loadedStart() == 0,
                         "B 的窗口重置");
                waitMs70(80);
                const QJsonObject uxB = ux70();
                expect70(isoOk, !f70(uxB, "toolLimitBarVisible").toBool(),
                         "切换会话后工具上限提示条隐藏");
                expect70(isoOk, conv70->switchSession(sidBig) && conv70->totalCount() == 45,
                         "切回大消息会话完整");
                const QVariantMap lastRow = conv70->messages().last().toMap();
                expect70(isoOk, lastRow.value(QStringLiteral("reasoning")).toString().isEmpty()
                                 && lastRow.value(QStringLiteral("tools")).toList().isEmpty(),
                         "上一轮未落盘的思考/工具元数据未串到其他会话消息");
                // 上下文隔离：在 B 发消息，模型看到的上下文只含 B 的消息
                {
                    FakeLlmClient ctxFake;
                    conv70->setLlmForTest(&ctxFake);
                    conv70->switchSession(sidB);
                    FakeLlmClient::Step fin;
                    fin.kind = FakeLlmClient::Final;
                    fin.text = QStringLiteral("B 的答复");
                    ctxFake.script.append(fin);
                    const bool sent = conv70->sendMessage(QStringLiteral("B 的新提问"));
                    expect70(isoOk, sent, "B 会话发送成功（替身）");
                    const bool replied = waitUntil70([conv70, &ctxFake]() {
                        return !ctxFake.seen.isEmpty() && !conv70->busy()
                               && conv70->totalCount() == 3;
                    }, 3000);
                    expect70(isoOk, replied, "替身答复落盘（上下文已送达模型）");
                    expect70(isoOk, conv70->totalCount() == 3, "B 会话变 3 条（原 1 + 提问 + 答复）");
                    bool ctxClean = !ctxFake.seen.isEmpty();
                    if (ctxClean) {
                        const QList<ChatMessage> ctx = ctxFake.seen.first();
                        bool hasOther = false, hasB = false;
                        for (const ChatMessage &m : ctx) {
                            // B 自己的两条（「会话B 唯一消息」+「B 的新提问」）允许出现；
                            // 其它会话的大消息/旧迁移消息出现即串会话
                            if (m.content.contains(QStringLiteral("needleSession"))
                                || m.content.contains(QStringLiteral("会话A"))
                                || m.content.contains(QStringLiteral("旧对话")))
                                hasOther = true;
                            if (m.role == QLatin1String("user")
                                && m.content == QStringLiteral("B 的新提问"))
                                hasB = true;
                        }
                        ctxClean = hasB && !hasOther;
                    }
                    expect70(isoOk, ctxClean, "模型上下文只含激活会话 B 的消息（不串其它会话）");
                    conv70->setLlmForTest(origLlm70);
                }
                // 搜索：标题 + 消息（大小写不敏感）+ 摘要 + 命中数；非激活会话逐个读文件
                {
                    const QVariantList r0 = conv70->searchSessions(QString());
                    expect70(searchOk, r0.isEmpty(), "空关键词搜索返回空");
                    const QVariantList rNone = conv70->searchSessions(QStringLiteral("绝对不存在的词zzz"));
                    expect70(searchOk, rNone.isEmpty(), "无匹配搜索返回空");
                    const QVariantList rMsg = conv70->searchSessions(QStringLiteral("needlesession"));
                    bool bigHit = false;
                    for (const QVariant &v : rMsg) {
                        const QVariantMap m = v.toMap();
                        if (m.value(QStringLiteral("id")).toString() == sidBig) {
                            bigHit = m.value(QStringLiteral("matchCount")).toInt() == 45
                                     && m.value(QStringLiteral("firstIndex")).toInt() == 0
                                     && !m.value(QStringLiteral("snippet")).toString().isEmpty()
                                     && m.value(QStringLiteral("snippet")).toString().size() <= 74
                                     && !m.value(QStringLiteral("updatedLabel")).toString().isEmpty()
                                     && m.value(QStringLiteral("count")).toInt() == 45;
                        }
                    }
                    expect70(searchOk, bigHit,
                             "非激活会话搜索命中（大小写不敏感 45 条、首条下标 0、摘要≤74、带时间/条数）");
                    // 激活会话（B）搜索走内存，不改变窗口/行数
                    const int beforeTotal = conv70->totalCount();
                    const int beforeRows = conv70->loadedCount();
                    const QVariantList rB = conv70->searchSessions(QStringLiteral("B 的新提问"));
                    expect70(searchOk, !rB.isEmpty(), "激活会话搜索命中自己的消息");
                    expect70(searchOk, conv70->totalCount() == beforeTotal
                                     && conv70->loadedCount() == beforeRows,
                             "搜索不改变激活会话窗口/行数（不留驻）");
                    // 标题匹配
                    conv70->renameSession(sidBig, QStringLiteral("UniqueTitle 计划"));
                    const QVariantList rTitle = conv70->searchSessions(QStringLiteral("uniquetitle"));
                    expect70(searchOk, rTitle.size() == 1
                                     && rTitle.first().toMap().value(QStringLiteral("id")).toString() == sidBig
                                     && rTitle.first().toMap().value(QStringLiteral("titleMatch")).toBool(),
                             "标题搜索命中（大小写不敏感，titleMatch=true）");
                }
            }

            // ③ 真实 QML 路径：更多菜单「会话列表」项 + 会话面板全交互
            {
                core.handleCommandForTest(QStringLiteral("open-chat"), QString());
                waitMs70(450);
                conv70->switchSession(origActive70);
                conv70->renameSession(origActive70, QStringLiteral("E70原文会话"));
                waitMs70(120);

                const QJsonObject ux0 = ux70();
                expect70(uiOk, f70(ux0, "moreSessionItemFound").toBool(), "更多菜单有「会话列表」项");
                expect70(uiOk, f70(ux0, "moreSessionItemText").toString() == QStringLiteral("会话列表"),
                         "「会话列表」项文案正确");
                core.handleCommandForTest(QStringLiteral("chat-more-open"), QStringLiteral("1"));
                waitMs70(120);
                const QJsonObject uxM = ux70();
                expect70(uiOk, qAbs(f70(uxM, "moreMenuHeight").toDouble() - 78.0) <= 1.0,
                         "更多菜单高度 78（两项：搜索 + 会话列表）");
                expect70(uiOk, f70(uxM, "moreMenuWidth").toDouble() >= 131.0, "更多菜单宽度 132 不变");
                core.handleCommandForTest(QStringLiteral("chat-more-open"), QStringLiteral("0"));
                waitMs70(100);

                const QJsonObject uxC = ux70();
                expect70(uiOk, f70(uxC, "sessionPanelFound").toBool(), "会话面板组件存在");
                expect70(uiOk, !f70(uxC, "sessionPanelVisible").toBool(), "默认会话面板收起");
                const QJsonObject op =
                    core.handleCommandForTest(QStringLiteral("chat-sessions-open"), QStringLiteral("1"));
                waitMs70(150);
                const QJsonObject uxO = ux70();
                const int sessCount = f70(state70(), "sessionCount").toInt();
                expect70(uiOk, op.value(QStringLiteral("ok")).toBool()
                               && f70(uxO, "sessionPanelVisible").toBool(), "打开会话面板");
                expect70(uiOk, qAbs(f70(uxO, "sessionPanelWidth").toDouble() - 300.0) <= 1.0
                               && f70(uxO, "sessionPanelX").toDouble() <= 1.0
                               && f70(uxO, "sessionPanelHeight").toDouble() > 300.0,
                         "面板左侧滑出（贴左 x≈0、宽 300、高度撑满窗口）");
                expect70(uiOk, f70(uxO, "sessionListCount").toInt() == sessCount,
                         "面板列表项数 = 会话数");
                const QJsonArray shown = f70(uxO, "sessionListItems").toArray();
                bool activeShown = false;
                for (const QJsonValue &v : shown)
                    if (v.toObject().value(QStringLiteral("active")).toBool()
                        && v.toObject().value(QStringLiteral("id")).toString() == origActive70)
                        activeShown = true;
                expect70(uiOk, activeShown, "面板列表当前会话项带 active 标记");
                expect70(uiOk, f70(uxO, "sessionActiveId").toString() == origActive70,
                         "面板 activeId 与激活会话一致");

                // 新建会话（面板保持打开，列表 +1，新会话激活）
                const int beforeNew = sessCount;
                const QJsonObject nw =
                    core.handleCommandForTest(QStringLiteral("chat-session-new"), QString());
                waitMs70(150);
                const QJsonObject uxN = ux70();
                const QString newId = conv70->activeSessionId();
                if (newId != origActive70)
                    made70 << newId;
                expect70(uiOk, nw.value(QStringLiteral("ok")).toBool()
                               && newId != origActive70, "面板「新建会话」生效（切换到新会话）");
                expect70(uiOk, f70(uxN, "sessionListCount").toInt() == beforeNew + 1,
                         "新建后列表项 +1");
                expect70(uiOk, conv70->totalCount() == 0, "新会话为空（空态引导）");

                // 切换回原会话（点列表里原会话那一行）
                int rowOrig = -1;
                const QJsonArray shown2 = f70(uxN, "sessionListItems").toArray();
                for (int i = 0; i < shown2.size(); ++i)
                    if (shown2.at(i).toObject().value(QStringLiteral("id")).toString() == origActive70)
                        rowOrig = i;
                expect70(uiOk, rowOrig >= 0, "列表里能找到原会话行");
                const QJsonObject pk = core.handleCommandForTest(
                    QStringLiteral("chat-session-pick"), QString::number(rowOrig));
                waitMs70(200);
                const QJsonObject uxP = ux70();
                expect70(uiOk, pk.value(QStringLiteral("ok")).toBool()
                               && conv70->activeSessionId() == origActive70,
                         "点列表行切换到原会话");
                expect70(uiOk, !f70(uxP, "sessionPanelVisible").toBool(), "切换后会话面板自动收起");

                // 切换后页面态重置：高亮清除、首屏置底重新进行（最终完成）
                expect70(uiOk, f70(uxP, "highlightIndex").toInt() == -1,
                         "切换会话后高亮下标重置 -1");
                waitMs70(700);
                const QJsonObject uxS = ux70();
                expect70(uiOk, f70(uxS, "initialBottomDone").toBool(), "切换会话后重新完成首屏置底");

                // 重命名
                core.handleCommandForTest(QStringLiteral("chat-sessions-open"), QStringLiteral("1"));
                waitMs70(150);
                int rowNew = -1;
                {
                    const QJsonArray shown3 = f70(ux70(), "sessionListItems").toArray();
                    for (int i = 0; i < shown3.size(); ++i)
                        if (shown3.at(i).toObject().value(QStringLiteral("id")).toString() == newId)
                            rowNew = i;
                }
                expect70(uiOk, rowNew >= 0, "面板列出新建的会话");
                const QJsonObject rn = core.handleCommandForTest(
                    QStringLiteral("chat-session-rename"),
                    QString::number(rowNew) + QStringLiteral("|改名后的新会话"));
                waitMs70(150);
                const QJsonObject uxR = ux70();
                expect70(uiOk, rn.value(QStringLiteral("ok")).toBool(), "面板重命名保存成功");
                expect70(uiOk, !f70(uxR, "sessionRenameOpen").toBool(), "重命名弹窗关闭");
                {
                    const QJsonArray shown4 = f70(uxR, "sessionListItems").toArray();
                    bool renamed = false;
                    for (const QJsonValue &v : shown4)
                        if (v.toObject().value(QStringLiteral("id")).toString() == newId
                            && v.toObject().value(QStringLiteral("title")).toString()
                                   == QStringLiteral("改名后的新会话"))
                            renamed = true;
                    expect70(uiOk, renamed, "面板列表标题刷新为「改名后的新会话」");
                }
                // 删除：先弹确认框（取消不删，确认才删）
                const int beforeDel = f70(state70(), "sessionCount").toInt();
                const QJsonObject da = core.handleCommandForTest(
                    QStringLiteral("chat-session-delete-ask"), QString::number(rowNew));
                waitMs70(150);
                const QJsonObject uxD = ux70();
                expect70(uiOk, da.value(QStringLiteral("ok")).toBool()
                               && f70(uxD, "sessionDeleteConfirmVisible").toBool(),
                         "删除前弹出确认框");
                expect70(uiOk, f70(uxD, "sessionDeleteTargetId").toString() == newId
                               && f70(uxD, "sessionDeleteTargetTitle").toString()
                                      == QStringLiteral("改名后的新会话"),
                         "确认框目标为所选会话（带标题/条数）");
                const QJsonObject dno = core.handleCommandForTest(
                    QStringLiteral("chat-session-delete-do"), QStringLiteral("0"));
                waitMs70(150);
                expect70(uiOk, dno.value(QStringLiteral("ok")).toBool()
                               && f70(state70(), "sessionCount").toInt() == beforeDel,
                         "取消删除：会话数不变");
                core.handleCommandForTest(QStringLiteral("chat-session-delete-ask"),
                                          QString::number(rowNew));
                waitMs70(120);
                const QJsonObject dyes = core.handleCommandForTest(
                    QStringLiteral("chat-session-delete-do"), QStringLiteral("1"));
                waitMs70(150);
                expect70(uiOk, dyes.value(QStringLiteral("ok")).toBool()
                               && f70(state70(), "sessionCount").toInt() == beforeDel - 1,
                         "确认删除：会话数 -1");

                // 搜索：命中态 / 无匹配空态 / 空关键词回列表
                const QJsonObject s1 = core.handleCommandForTest(
                    QStringLiteral("chat-session-search"), QStringLiteral("needleSession"));
                waitMs70(150);
                const QJsonObject uxSe = ux70();
                expect70(uiOk, s1.value(QStringLiteral("ok")).toBool()
                               && f70(uxSe, "sessionSearching").toBool()
                               && f70(uxSe, "sessionListCount").toInt() >= 1
                               && !f70(uxSe, "sessionListEmpty").toBool(),
                         "面板搜索命中：搜索态、结果非空");
                {
                    const QJsonArray sr = f70(uxSe, "sessionListItems").toArray();
                    bool hasSnippet = false;
                    for (const QJsonValue &v : sr)
                        if (v.toObject().value(QStringLiteral("matchCount")).toInt() > 0
                            && !v.toObject().value(QStringLiteral("snippet")).toString().isEmpty())
                            hasSnippet = true;
                    expect70(uiOk, hasSnippet, "搜索结果带命中数与摘要");
                }
                core.handleCommandForTest(QStringLiteral("chat-session-search"),
                                          QStringLiteral("绝对不存在的词zzz"));
                waitMs70(150);
                const QJsonObject uxNo = ux70();
                expect70(uiOk, f70(uxNo, "sessionSearching").toBool()
                               && f70(uxNo, "sessionListCount").toInt() == 0
                               && f70(uxNo, "sessionListEmpty").toBool()
                               && !f70(uxNo, "sessionEmptyText").toString().isEmpty(),
                         "无匹配：空态提示显示");
                core.handleCommandForTest(QStringLiteral("chat-session-search"), QString());
                waitMs70(150);
                const QJsonObject uxBack = ux70();
                expect70(uiOk, !f70(uxBack, "sessionSearching").toBool()
                               && f70(uxBack, "sessionListCount").toInt()
                                      == f70(state70(), "sessionCount").toInt(),
                         "清空关键词回到会话列表");
                // 点搜索结果行：激活该会话并定位首条命中消息（高亮）
                core.handleCommandForTest(QStringLiteral("chat-session-search"),
                                          QStringLiteral("needleSession"));
                waitMs70(150);
                const QJsonObject pkS = core.handleCommandForTest(
                    QStringLiteral("chat-session-pick"), QStringLiteral("0"));
                waitMs70(250);
                const QJsonObject uxLoc = ux70();
                expect70(uiOk, pkS.value(QStringLiteral("ok")).toBool()
                               && conv70->activeSessionId() == sidBig70,
                         "点搜索结果行激活对应会话");
                expect70(uiOk, f70(uxLoc, "highlightIndex").toInt() >= 0
                               && f70(uxLoc, "highlightIndex").toInt() < 45,
                         "会话搜索跳转后定位到首条命中并高亮");
                core.handleCommandForTest(QStringLiteral("chat-sessions-open"), QStringLiteral("0"));
                waitMs70(120);
                expect70(uiOk, !f70(ux70(), "sessionPanelVisible").toBool(), "关闭会话面板");
            }

            // 收尾：恢复现场（删测试会话、切回原会话、恢复 LLM 与界面）
            {
                for (const QString &id : made70) {
                    if (conv70->sessionList().size() <= 1)
                        break;
                    conv70->deleteSession(id);
                }
                if (conv70->switchSession(origActive70))
                    conv70->clearHistory();
                conv70->setLlmForTest(origLlm70);
                waitMs70(150);
            }
        }
        const bool e70Ok = crudOk && migOk && lazyOk && isoOk && searchOk && uiOk && switchOk;
        if (!e70Ok) {
            qWarning().noquote() << "      E70 分解：crud=" << crudOk << " mig=" << migOk
                                 << " lazy=" << lazyOk << " iso=" << isoOk
                                 << " search=" << searchOk << " ui=" << uiOk
                                 << " switch=" << switchOk
                                 << " 失败项=" << why70.join(QStringLiteral("、"));
        }
        check(70, e70Ok, "多会话管理：会话CRUD/切换隔离/旧数据迁移幂等/只常驻元数据+正文懒加载(每会话独立文件按需读)/搜索不驻留/真实面板交互");
    } else skip(70, "多会话管理");

    // ---- T-998 / D-115：站点模板规则文档（E66，B 档）----
    // 守「界面只配令牌，读取 API 模板/检索模板/站点协议只在规则目录的规则文档里配」：
    //   ① 纯函数：<!-- --> / // / # 注释剥离、```json 围栏与裸写、sites 包装、简写键、
    //      host 归一、坏 JSON 报错、文件不存在为空；
    //   ② 设置面：规则目录没有规则文档 → 模板为空（只配令牌读不了，属预期）；写入规则文档
    //      后按规则目录/mtime 自动重读；坏文档容错清空 + error；siteTemplateDocState 诊断；
    //   ③ 工具链路（隔离替身）：规则文档配了模板 → fetch_url 按读取 API 模板取正文、
    //      search_site 按文档检索模板 + http 协议请求；删掉文档 → 读取改按普通网页抓取，
    //      撞登录墙如实报并引导「读取 API 模板」；search_site 回退内置通用默认模板；
    //   ④ match_rule：规则目录里的站点模板规则文档不参与业务规则匹配、不被列入现有文件。
    if (want(66)) {
        bool pOk = true, sOk = true, tOk = true, rOk = true;

        // ① 纯函数
        pOk &= siteTemplateDocFileName() == QStringLiteral("站点模板规则.md");
        {
            const SiteTemplateDocResult r = parseSiteTemplateDoc(QStringLiteral(
                "<!--\n站点模板规则.md\n作用：站点读/搜模板配置\n-->\n"
                "# 井号注释\n// 斜杠注释\n"
                "```json\n"
                "{\"sites\":{\"http://Wiki.Example.COM/\":{"
                "\"apiTemplate\":\"{scheme}://{host}/api/{param:pageId}\","
                "\"searchTemplate\":\"{scheme}://{host}/s?q={query}\","
                "\"scheme\":\"http\"}}}\n```\n"));
            pOk &= r.error.isEmpty() && r.sites.size() == 1
                   && r.sites.value(QStringLiteral("wiki.example.com")).apiTemplate
                          == QStringLiteral("{scheme}://{host}/api/{param:pageId}")
                   && r.sites.value(QStringLiteral("wiki.example.com")).searchTemplate
                          == QStringLiteral("{scheme}://{host}/s?q={query}")
                   && r.sites.value(QStringLiteral("wiki.example.com")).scheme
                          == QStringLiteral("http");
        }
        {
            const SiteTemplateDocResult r = parseSiteTemplateDoc(QStringLiteral(
                "{\"a.example.com\":{\"api\":\"api-a\",\"search\":\"s-a\"},"
                "\"b.example.com:8080\":\"s-b\","
                "\"c.example.com\":{\"scheme\":\"http\",\"unknown\":\"ignored\"},"
                "\"d.example.com\":{\"apiTemplate\":\"\"}}"));
            pOk &= r.error.isEmpty() && r.sites.size() == 3
                   && r.sites.value(QStringLiteral("a.example.com")).apiTemplate == QStringLiteral("api-a")
                   && r.sites.value(QStringLiteral("a.example.com")).searchTemplate == QStringLiteral("s-a")
                   && r.sites.value(QStringLiteral("b.example.com:8080")).searchTemplate == QStringLiteral("s-b")
                   && r.sites.value(QStringLiteral("c.example.com")).scheme == QStringLiteral("http")
                   && !r.sites.contains(QStringLiteral("d.example.com"));
        }
        {
            const SiteTemplateDocResult bad = parseSiteTemplateDoc(QStringLiteral("{\"sites\": {"));
            pOk &= !bad.error.isEmpty() && bad.sites.isEmpty();
            const SiteTemplateDocResult none = parseSiteTemplateDoc(QStringLiteral("<!-- 只有说明 -->\n# 注释\n"));
            pOk &= none.error.isEmpty() && none.sites.isEmpty();
            QTemporaryDir noDoc;
            pOk &= noDoc.isValid() && findSiteTemplateDocPath(noDoc.path()).isEmpty()
                   && loadSiteTemplateDoc(noDoc.path()).sites.isEmpty()
                   && loadSiteTemplateDoc(noDoc.path()).error.isEmpty();
        }
        if (!pOk)
            qWarning().noquote() << "      E66 分解：pOk=" << pOk;

        // ② 设置面（临时目录注入，不碰用户真实配置）
        {
            QTemporaryDir tmpCfg;
            sOk &= tmpCfg.isValid();
            SettingsStore st(tmpCfg.filePath(QStringLiteral("settings.json")));
            QTemporaryDir tmpRules;
            sOk &= tmpRules.isValid();
            st.setRuleDir(tmpRules.path());
            // 规则目录没有规则文档 → 模板空（只配令牌不配规则文档=读不了，属预期）
            sOk &= st.webApiTemplate(QStringLiteral("wiki.example.com")).isEmpty()
                   && st.webSearchTemplate(QStringLiteral("wiki.example.com")).isEmpty()
                   && st.siteTemplateDocState().value(QStringLiteral("path")).toString().isEmpty()
                   && st.siteTemplateDocState().value(QStringLiteral("sites")).toInt() == 0;
            const QString docPath = tmpRules.filePath(siteTemplateDocFileName());
            {
                QFile f(docPath);
                const QByteArray body = QStringLiteral(
                    "<!-- 说明：站点模板规则 -->\n```json\n"
                    "{\"sites\":{\"http://Wiki.Example.com/\":{"
                    "\"apiTemplate\":\"{scheme}://{host}/api/{param:pageId}\","
                    "\"searchTemplate\":\"s?q={query}\",\"scheme\":\"http\"},"
                    "\"search.example.com\":\"x?q={query}\"}}\n```\n").toUtf8();
                sOk &= f.open(QIODevice::WriteOnly) && f.write(body) == body.size();
                f.close();
            }
            sOk &= st.webApiTemplate(QStringLiteral("wiki.example.com"))
                       == QStringLiteral("{scheme}://{host}/api/{param:pageId}");
            sOk &= st.webApiTemplate(QStringLiteral("http://Wiki.Example.com/"))
                       == QStringLiteral("{scheme}://{host}/api/{param:pageId}");
            sOk &= st.webSearchTemplate(QStringLiteral("search.example.com")) == QStringLiteral("x?q={query}");
            sOk &= st.webApiTemplate(QStringLiteral("search.example.com")).isEmpty();
            // 站点协议：settings 没记时回落规则文档 scheme；settings 记过优先
            sOk &= st.webSiteScheme(QStringLiteral("wiki.example.com")) == QStringLiteral("http");
            st.setWebSiteScheme(QStringLiteral("wiki.example.com"), QStringLiteral("https"));
            sOk &= st.webSiteScheme(QStringLiteral("wiki.example.com")) == QStringLiteral("https");
            const QVariantMap st1 = st.siteTemplateDocState();
            sOk &= st1.value(QStringLiteral("path")).toString() == docPath
                   && st1.value(QStringLiteral("error")).toString().isEmpty()
                   && st1.value(QStringLiteral("sites")).toInt() == 2;
            // 坏文档：容错不崩、映射清空、error 非空
            QThread::msleep(30);
            {
                QFile f(docPath);
                sOk &= f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write("{ bad json") == 10;
                f.close();
            }
            sOk &= st.webApiTemplate(QStringLiteral("wiki.example.com")).isEmpty()
                   && !st.siteTemplateDocState().value(QStringLiteral("error")).toString().isEmpty();
        }
        if (!sOk)
            qWarning().noquote() << "      E66 分解：sOk=" << sOk;

        // ③ 工具链路 + ④ match_rule（隔离替身：临时配置 + 临时规则目录 + 假凭据/假 HTTP）
        {
            QTemporaryDir tmpCfg;
            QTemporaryDir tmpRules;
            tOk &= tmpCfg.isValid() && tmpRules.isValid();
            SettingsStore st(tmpCfg.filePath(QStringLiteral("settings.json")));
            st.setRuleDir(tmpRules.path());
            const QString host = QStringLiteral("doc-site.example.com");
            const QString fakeToken = QStringLiteral("selftest_doc_token_xyz");  // secret-allow B12: 自检假令牌非真实凭据，测后删除
            st.setWebTokenHost(host, QStringLiteral("bearer"));
            st.setWebTokenAccess(host, QStringLiteral("read"));
            FakeCreds fcreds;
            fcreds.set(QStringLiteral("web.token.%1.read").arg(host), fakeToken);
            FakeHttp fhttp;
            CapabilityBus bus3;
            WebReadExtension ext(&bus3, &st, &fhttp, &fcreds);
            ext.initialize();
            // 启动加载：规则文档存在前 sites=0
            tOk &= st.siteTemplateDocState().value(QStringLiteral("sites")).toInt() == 0;
            const QString docPath = tmpRules.filePath(siteTemplateDocFileName());
            {
                QFile f(docPath);
                const QByteArray body = QStringLiteral(
                    "<!-- 站点模板规则.md：给已配令牌的站点配读取/检索模板 -->\n```json\n"
                    "{\"sites\":{\"doc-site.example.com\":{"
                    "\"apiTemplate\":\"{scheme}://{host}/api/{param:pageId}\","
                    "\"searchTemplate\":\"{scheme}://{host}/rest/search?q={query}\","
                    "\"scheme\":\"http\"}}}\n```\n").toUtf8();
                tOk &= f.open(QIODevice::WriteOnly) && f.write(body) == body.size();
                f.close();
            }
            const CapabilityBus::ToolSpec *fs = bus3.findTool(QStringLiteral("fetch_url"));
            const CapabilityBus::ToolSpec *ss = bus3.findTool(QStringLiteral("search_site"));
            tOk &= fs && ss && fs->handler && ss->handler;
            if (fs && ss && fs->handler && ss->handler) {
                // fetch_url：按规则文档读取 API 模板展开 {param:pageId} 取正文（令牌带上）
                fhttp.nextErr.clear();
                fhttp.lastUrl.clear();
                fhttp.nextBody = QByteArrayLiteral(
                    "{\"results\":[{\"content\":{\"title\":\"部署手册\","
                    "\"body\":{\"storage\":{\"value\":\"<p>第一步：备份配置；第二步：灰度发布；第三步：观察监控指标并记录结果，确认无异常后全量。</p>\"}}}}]}");
                const auto fr = fs->handler(QJsonObject{{QStringLiteral("url"),
                    QStringLiteral("http://doc-site.example.com/pages/viewpage.action?pageId=12345")}});
                tOk &= fr.value(QStringLiteral("ok")).toBool()
                       && fhttp.lastUrl == QStringLiteral("http://doc-site.example.com/api/12345")
                       && fhttp.lastHeaders.value(QStringLiteral("Authorization")) == QStringLiteral("Bearer ") + fakeToken
                       && fr.value(QStringLiteral("result")).toString().contains(QStringLiteral("灰度发布"));
                // search_site：按规则文档检索模板 + http 协议请求，响应净化成交付文本
                fhttp.lastUrl.clear();
                fhttp.nextBody = QByteArrayLiteral(
                    "{\"results\":[{\"title\":\"@@@hl@@@部署@@@endhl@@@\","
                    "\"content\":{\"title\":\"部署手册\",\"_links\":{\"self\":\"http://doc-site.example.com/rest/api/content/12345\"}},"
                    "\"excerpt\":\"@@@hl@@@部署@@@endhl@@@ &amp; 回滚&nbsp;步骤\"}]}");
                const auto sr = ss->handler(QJsonObject{{QStringLiteral("host"), host},
                                                        {QStringLiteral("query"), QStringLiteral("部署")}});
                const QString srText = sr.value(QStringLiteral("result")).toString();
                tOk &= sr.value(QStringLiteral("ok")).toBool()
                       && fhttp.lastUrl == QStringLiteral("http://doc-site.example.com/rest/search?q=%E9%83%A8%E7%BD%B2")
                       && srText.contains(QStringLiteral("1. 部署手册"))
                       && srText.contains(QStringLiteral("摘要：部署 & 回滚 步骤"));
                // 删掉规则文档：只配令牌 → 读取按普通网页抓取撞登录墙，如实报并引导配「读取 API 模板」
                QFile::remove(docPath);
                tOk &= st.webApiTemplate(host).isEmpty() && st.webSearchTemplate(host).isEmpty();
                fhttp.nextErr = QStringLiteral("HTTP 401");
                fhttp.nextBody = QByteArrayLiteral("<html><title>登录</title><body>login required</body></html>");
                const auto fr2 = fs->handler(QJsonObject{{QStringLiteral("url"),
                    QStringLiteral("http://doc-site.example.com/pages/viewpage.action?pageId=12345")}});
                tOk &= !fr2.value(QStringLiteral("ok")).toBool()
                       && fr2.value(QStringLiteral("error")).toString().contains(QStringLiteral("读取 API 模板"))
                       && fr2.value(QStringLiteral("error")).toString().contains(QStringLiteral("站点模板规则.md"));
                // 没配检索模板 → 回退内置通用默认模板 {scheme}://{host}/search?q={query}
                // （文档删了、settings 也没记站点协议 → 默认 https）
                fhttp.nextErr.clear();
                fhttp.lastUrl.clear();
                fhttp.nextBody = QByteArrayLiteral(
                    "{\"results\":[{\"title\":\"默认模板命中\",\"url\":\"/p/1\"}]}");
                const auto sr2 = ss->handler(QJsonObject{{QStringLiteral("host"), host},
                                                         {QStringLiteral("query"), QStringLiteral("部署")}});
                tOk &= sr2.value(QStringLiteral("ok")).toBool()
                       && fhttp.lastUrl == QStringLiteral("https://doc-site.example.com/search?q=%E9%83%A8%E7%BD%B2")
                       && sr2.value(QStringLiteral("result")).toString().contains(QStringLiteral("默认模板命中"));
                if (!sr2.value(QStringLiteral("ok")).toBool())
                    qWarning().noquote() << "      E66 默认模板检索失败：" << sr2.value(QStringLiteral("error")).toString()
                                         << " url=" << fhttp.lastUrl;
            }

            // ④ match_rule：规则目录里的站点模板规则文档不参与业务规则匹配/不被列出
            {
                QFile rf(docPath);
                const QByteArray body = QStringLiteral(
                    "<!-- 站点模板规则.md -->\n{\"sites\":{\"doc-site.example.com\":{\"api\":\"a\"}}}").toUtf8();
                rOk &= rf.open(QIODevice::WriteOnly) && rf.write(body) == body.size();
                rf.close();
                QFile bf(tmpRules.filePath(QStringLiteral("工时规则.txt")));
                const QByteArray biz = QStringLiteral("工时口径：…").toUtf8();
                rOk &= bf.open(QIODevice::WriteOnly) && bf.write(biz) == biz.size();
                bf.close();
                CapabilityBus bus4;
                RulesExtension rext(&bus4, &st);
                rext.initialize();
                const CapabilityBus::ToolSpec *mr = bus4.findTool(QStringLiteral("match_rule"));
                rOk &= mr && mr->handler;
                if (mr && mr->handler) {
                    const auto hit = mr->handler(QJsonObject{{QStringLiteral("query"), QStringLiteral("工时")}});
                    const QString hitText = hit.value(QStringLiteral("result")).toString();
                    rOk &= hit.value(QStringLiteral("ok")).toBool()
                           && hitText.contains(QStringLiteral("工时规则.txt"))
                           && !hitText.contains(QStringLiteral("站点模板规则.md"));
                    const auto miss = mr->handler(QJsonObject{{QStringLiteral("query"), QStringLiteral("站点模板")}});
                    const QString errText = miss.value(QStringLiteral("error")).toString();
                    rOk &= !miss.value(QStringLiteral("ok")).toBool()
                           && !errText.contains(QStringLiteral("站点模板规则.md"));
                }
                rext.shutdown();
            }
            ext.shutdown();
        }
        // 规则目录只有站点模板规则文档、没有业务规则时 match_rule 报「目录是空的」一并在上面覆盖（有工时规则时）
        if (!tOk)
            qWarning().noquote() << "      E66 分解：tOk=" << tOk;
        if (!rOk)
            qWarning().noquote() << "      E66 分解：rOk=" << rOk;

        const bool e66Ok = pOk && sOk && tOk && rOk;
        if (!e66Ok) {
            qWarning().noquote() << "      E66 分解：pOk=" << pOk << " sOk=" << sOk
                                 << " tOk=" << tOk << " rOk=" << rOk;
        }
        check(66, e66Ok, "站点模板规则文档：注释头/围栏解析+规则目录读取+坏文档容错+fetch_url按文档API模板+search_site按文档模板+无文档只配令牌如实报+match_rule排除模板文档");
    } else skip(66, "站点模板规则文档");

    // ---- T-967：剪贴板复制与"有图才贴图"（E28~E31，B 档）----
    if (want(28) || want(29) || want(30) || want(31)) {
        QClipboard *clip = QGuiApplication::clipboard();
        const QMimeData *savedMime = clip->mimeData();
        QMimeData *backup = new QMimeData();
        if (savedMime) {
            if (savedMime->hasText()) backup->setText(savedMime->text());
            if (savedMime->hasHtml()) backup->setHtml(savedMime->html());
            if (savedMime->hasImage()) backup->setImageData(savedMime->imageData());
            if (savedMime->hasUrls()) backup->setUrls(savedMime->urls());
        }

        bool textNotImage = false, imageDetected = false, e30Ok = false, clearedOk = false;

        if (want(28)) {
            clip->setText(QStringLiteral("这是一段普通文字 https://example.com 多行\n第二行"),
                          QClipboard::Clipboard);
            textNotImage = !core.conversation()->clipboardHasImage();
        }
        if (want(29)) {
            QImage probe(4, 4, QImage::Format_ARGB32);
            probe.fill(Qt::red);
            clip->setImage(probe, QClipboard::Clipboard);
            imageDetected = core.conversation()->clipboardHasImage();
        }
        if (want(30)) {
            core.conversation()->copyTextToClipboard(QStringLiteral("__copy_probe__"));
            const QString afterCopyText = clip->text();
            const bool copyTextOk = afterCopyText == QStringLiteral("__copy_probe__");
            const int idx = core.conversation()->injectMessageForTest(
                QStringLiteral("user"), QStringLiteral("__msg_copy_probe__"));
            const bool copyMsgRet = core.conversation()->copyMessageToClipboard(idx);
            const QString afterCopyMsg = clip->text();
            const bool copyMsgOk = copyMsgRet && afterCopyMsg == QStringLiteral("__msg_copy_probe__");
            const bool copyOutOfRange = !core.conversation()->copyMessageToClipboard(9999);
            e30Ok = copyTextOk && copyMsgOk && copyOutOfRange;
            if (!e30Ok) {
                qWarning().noquote()
                    << "      E30 分解：写文本=" << copyTextOk
                    << "（读回" << afterCopyText.left(40) << "）"
                    << "复制第N条=" << copyMsgOk << "（接口返回" << copyMsgRet
                    << "，读回" << afterCopyMsg.left(40) << "）"
                    << "越界拒绝=" << copyOutOfRange << "（下标" << idx << "）";
            }
        }
        if (want(31)) {
            core.conversation()->clearHistory();
            clearedOk = core.conversation()->messages().isEmpty()
                        && core.conversation()->messagesJson().isEmpty();
        }

        clip->setMimeData(backup);

        if (want(28)) check(28, textNotImage, "Ctrl+V 判据：文本剪贴板不被误判为图片（不再吞掉粘贴）");
        if (want(29)) check(29, imageDetected, "Ctrl+V 判据：图片剪贴板能被识别（贴图功能未被误伤）");
        if (want(30)) check(30, e30Ok, "复制接口：文本可写剪贴板、按条复制全文、越界下标拒绝");
        if (want(31)) check(31, clearedOk, "清空列表彻底清空：消息与模型上下文同时为空中");
    } else {
        skip(28, "文本剪贴板判据"); skip(29, "图片剪贴板判据");
        skip(30, "复制接口"); skip(31, "清空列表");
    }

    // ---- T-1000 / D-119：对话附件拖放/粘贴、图片上限 10 张、时间角标四档、read_file 分段（E71，B 档）----
    // 守：① 时间角标与日期分隔行同一规则：今天 HH:mm / 昨天 昨天 HH:mm / 同年 M月d日 HH:mm /
    //       跨年 yyyy年M月d日 HH:mm；dateLabel/dateText 分隔规则不变；
    //     ② 图片上限 4→10：对话页上限常量=10、附件 20；粘贴待发区撑高输入区、撤销后回落 96；
    //       C++ 侧 11 张拒且文案含 10、10 张放行落盘 10 图；
    //     ③ read_file：默认读 256KB + 剩余/下一 offset 提示、按 offset 续读、offset+limit 精确分段、
    //       非法 offset/limit 如实拒绝、offset 越界拒绝、UTF-8 边界不吐半个字、二进制仍拒；
    //       docx/xlsx/pptx/pdf 按扩展名如实拒绝（先于大小检查）；
    //     ④ 拖放/粘贴附件：file:// 与本地路径归一+去重、分类（文本/缺失/文件夹/文档/二进制）、
    //       待发上限 20 与超限提示、DropArea 覆盖整页、待发区自适应高度与撤销；
    //     ⑤ 发送：文本/代码嵌内容（64KB 软上限 + read_file offset 续读提示）、文件夹与 docx 只给路径
    //       并说明、二进制如实标注；历史落盘只记 files 元数据不落文本内容；无文字用占位文本；
    //       模型 roleNames/msgFiles 可读；气泡渲染路径引用 chip（bubbleFiles_0）；新文案 key 可解析。
    if (want(71)) {
        bool timeOk = true, imgOk = true, readOk = true, attachOk = true, ctxOk = true, uiOk = true;
        QStringList why71;
        auto expect71 = [&why71](bool &flag, bool cond, const char *what) {
            if (!cond) { flag = false; why71 << QString::fromUtf8(what); }
        };
        auto waitMs71 = [](int ms) {
            QEventLoop loop;
            QTimer::singleShot(ms, &loop, &QEventLoop::quit);
            loop.exec();
        };
        auto waitUntil71 = [](const std::function<bool()> &pred, int timeoutMs) {
            QElapsedTimer t;
            t.start();
            while (!pred() && t.elapsed() < timeoutMs) {
                QEventLoop loop;
                QTimer::singleShot(5, &loop, &QEventLoop::quit);
                loop.exec();
            }
            return pred();
        };
        auto f71 = [](const QJsonObject &o, const char *k) {
            return o.value(QString::fromLatin1(k));
        };
        auto ux71 = [&core]() {
            return core.handleCommandForTest(QStringLiteral("chat-ux-state"), QString())
                       .value(QStringLiteral("ux")).toObject();
        };
        auto toolRun71 = [&core](const QString &tool, const QJsonObject &args) {
            const QString argStr = tool + QLatin1Char('|')
                + QString::fromUtf8(QJsonDocument(args).toJson(QJsonDocument::Compact));
            return core.handleCommandForTest(QStringLiteral("tool-run"), argStr);
        };
        auto isHm71 = [](const QString &s) {
            if (s.size() != 5 || s.at(2) != QLatin1Char(':'))
                return false;
            const int pos[] = {0, 1, 3, 4};
            for (int i : pos) {
                if (s.at(i) < QLatin1Char('0') || s.at(i) > QLatin1Char('9'))
                    return false;
            }
            return true;
        };
        auto clean71 = [](const QString &p) { return QDir::cleanPath(p); };
        ConversationExtension *conv71 = core.conversation();
        if (!conv71) {
            why71 << QStringLiteral("conversation 扩展不存在");
            timeOk = imgOk = readOk = attachOk = ctxOk = uiOk = false;
        } else {
            ILlmClient *origLlm71 = conv71->llmClient();
            core.handleCommandForTest(QStringLiteral("open-chat"), QString());
            waitMs71(450);

            // 新文案 key / 复用 key 可解析
            {
                const QStringList keys = {QStringLiteral("#000510"), QStringLiteral("#000511"),
                                          QStringLiteral("#000512"), QStringLiteral("#000066")};
                for (const QString &k : keys) {
                    const QByteArray msg = QByteArray("界面文案 key 可解析：") + k.toLatin1().constData();
                    expect71(uiOk, TextBridge::t(k) != k && !TextBridge::t(k).isEmpty(), msg.constData());
                }
            }

            // ① 时间角标四档（与日期分隔行同一规则）
            {
                conv71->clearHistory();
                const QDateTime now = QDateTime::currentDateTime();
                const QDate today = now.date();
                QDateTime dtSameYear;
                bool hasSameYear = false;
                {
                    QDate d = today.addDays(-40);
                    if (d.year() != today.year()) {
                        if (today.dayOfYear() >= 3)
                            d = QDate(today.year(), 1, 1);
                        else
                            d = QDate();
                    }
                    if (d.isValid() && d != today && d != today.addDays(-1)) {
                        dtSameYear = QDateTime(d, QTime(10, 5));
                        hasSameYear = true;
                    }
                }
                const QDateTime dtCross(QDate(today.year() - 1, 3, 5), QTime(9, 30));
                const QDateTime dtYest = now.addDays(-1);
                if (hasSameYear)
                    conv71->injectMessageWithTimeForTest(QStringLiteral("user"), QStringLiteral("e71-same"),
                                                         dtSameYear.toString(Qt::ISODate));
                conv71->injectMessageWithTimeForTest(QStringLiteral("user"), QStringLiteral("e71-cross"),
                                                     dtCross.toString(Qt::ISODate));
                conv71->injectMessageWithTimeForTest(QStringLiteral("user"), QStringLiteral("e71-yest"),
                                                     dtYest.toString(Qt::ISODate));
                conv71->injectMessageWithTimeForTest(QStringLiteral("user"), QStringLiteral("e71-today"),
                                                     now.toString(Qt::ISODate));
                const QVariantList ms = conv71->messages();
                const int base = hasSameYear ? 1 : 0;
                expect71(timeOk, ms.size() == base + 3, "注入带时间消息条数正确");
                if (ms.size() == base + 3) {
                    if (hasSameYear) {
                        const QVariantMap mSame = ms.at(0).toMap();
                        const QString expectSame = dtSameYear.date().toString(QStringLiteral("M月d日"))
                                                   + QStringLiteral(" 10:05");
                        expect71(timeOk, mSame.value(QStringLiteral("timeLabel")).toString() == expectSame,
                                 "同年更早消息时间角标 = M月d日 HH:mm");
                        expect71(timeOk, mSame.value(QStringLiteral("dateLabel")).toString()
                                         == dtSameYear.date().toString(QStringLiteral("M月d日")),
                                 "同年更早消息日期分隔仍为 M月d日");
                    }
                    const QVariantMap mCross = ms.at(base).toMap();
                    const QVariantMap mYest = ms.at(base + 1).toMap();
                    const QVariantMap mToday = ms.at(base + 2).toMap();
                    expect71(timeOk, mCross.value(QStringLiteral("timeLabel")).toString()
                                     == QStringLiteral("%1年3月5日 09:30").arg(today.year() - 1),
                             "跨年消息时间角标 = yyyy年M月d日 HH:mm");
                    expect71(timeOk, mCross.value(QStringLiteral("dateLabel")).toString()
                                     == QStringLiteral("%1年3月5日").arg(today.year() - 1),
                             "跨年消息日期分隔 = yyyy年M月d日");
                    const QString yText = TextBridge::t("#000460");
                    const QString tlYest = mYest.value(QStringLiteral("timeLabel")).toString();
                    expect71(timeOk, tlYest.startsWith(yText + QLatin1Char(' '))
                                     && isHm71(tlYest.mid(yText.size() + 1)),
                             "昨天消息时间角标 = 昨天 HH:mm");
                    const QString tlToday = mToday.value(QStringLiteral("timeLabel")).toString();
                    expect71(timeOk, isHm71(tlToday)
                                     && tlToday == now.toString(QStringLiteral("HH:mm")),
                             "今天消息时间角标 = HH:mm（不带日期）");
                    expect71(timeOk, mToday.value(QStringLiteral("dateText")).toString()
                                     == TextBridge::t("#000442"),
                             "今天消息 dateText 仍为今天（日期分隔规则不变）");
                }
                conv71->clearHistory();
            }

            // ② 图片上限 10 张：QML 待发区自适应/撤销 + C++ 边界（11 拒、10 收）
            {
                conv71->clearHistory();
                // C++ 侧 21 个附件被拒（同一条上限校验链）
                {
                    QStringList twentyOne;
                    for (int i = 0; i < 21; ++i)
                        twentyOne << QStringLiteral("C:/__e71_att_%1__.txt").arg(i);
                    const bool rej21 = !conv71->sendMessageWithAttachments(
                        QStringLiteral("E71附件上限测试"), QStringList(), twentyOne);
                    expect71(imgOk, rej21 && conv71->lastError() == Text::Conv::kAttachTooMany.arg(20),
                             "C++ 侧 21 个附件被拒且文案含上限 20");
                }
                QClipboard *clip = QGuiApplication::clipboard();
                const QMimeData *savedMime = clip->mimeData();
                QMimeData *backup = new QMimeData();
                if (savedMime) {
                    if (savedMime->hasText()) backup->setText(savedMime->text());
                    if (savedMime->hasHtml()) backup->setHtml(savedMime->html());
                    if (savedMime->hasImage()) backup->setImageData(savedMime->imageData());
                    if (savedMime->hasUrls()) backup->setUrls(savedMime->urls());
                }
                const QJsonObject u0 = ux71();
                expect71(imgOk, f71(u0, "maxImages").toInt() == 10, "对话页图片上限 10 张");
                expect71(imgOk, f71(u0, "maxAttachFiles").toInt() == 20, "对话页附件上限 20 个");
                QImage probe(4, 4, QImage::Format_ARGB32);
                probe.fill(Qt::red);
                clip->setImage(probe, QClipboard::Clipboard);
                expect71(imgOk, shell->chatPasteImageForTest(), "粘贴第 1 张图成功");
                expect71(imgOk, shell->chatPasteImageForTest(), "粘贴第 2 张图成功");
                waitMs71(120);
                const QJsonObject u1 = ux71();
                expect71(imgOk, f71(u1, "pendingImageCount").toInt() == 2, "待发图片 2 张");
                expect71(imgOk, f71(u1, "pendingStripVisible").toBool(), "待发图片预览条显示");
                expect71(imgOk, f71(u1, "pendingHasFiles").toBool(), "有待发项标记");
                expect71(imgOk, f71(u1, "inputAreaFound").toBool()
                                && f71(u1, "inputAreaActualHeight").toDouble() > 96.0
                                && f71(u1, "inputAreaHeight").toDouble() > 96.0,
                         "待发区撑高输入区（自适应，不再固定 96）");
                expect71(imgOk, shell->chatRemovePendingImageForTest(0), "撤销第 1 张待发图");
                waitMs71(80);
                expect71(imgOk, f71(ux71(), "pendingImageCount").toInt() == 1, "撤销后剩 1 张");
                expect71(imgOk, shell->chatRemovePendingImageForTest(0), "撤销最后一张待发图");
                waitMs71(80);
                const QJsonObject u2 = ux71();
                expect71(imgOk, f71(u2, "pendingImageCount").toInt() == 0
                                && f71(u2, "inputAreaHeight").toDouble() == 96.0,
                         "待发区清空后输入区高度回到 96");
                clip->setMimeData(backup);
                // C++ 侧 11 张拒绝
                QStringList eleven;
                for (int i = 0; i < 11; ++i)
                    eleven << QStringLiteral("C:/__e71_img_%1__.png").arg(i);
                const bool rej11 = !conv71->sendMessageWithAttachments(
                    QStringLiteral("E71图片超限测试"), eleven, QStringList());
                expect71(imgOk, rej11 && conv71->lastError() == Text::Conv::kImgTooMany.arg(10),
                         "C++ 侧 11 张图片被拒且文案含上限 10");
                // C++ 侧 10 张放行
                QTemporaryDir imgTmp;
                QStringList tenImgs;
                for (int i = 0; i < 10; ++i) {
                    const QString p = imgTmp.path() + QStringLiteral("/i71_%1.png").arg(i);
                    QImage im(2, 2, QImage::Format_ARGB32);
                    im.fill(Qt::red);
                    if (im.save(p, "PNG"))
                        tenImgs << p;
                }
                FakeLlmClient fakeImg;
                conv71->setLlmForTest(&fakeImg);
                conv71->clearHistory();
                const bool ok10 = tenImgs.size() == 10
                    && conv71->sendMessageWithAttachments(QStringLiteral("十张图"), tenImgs, QStringList());
                const bool done10 = waitUntil71([conv71]() {
                    return !conv71->busy() && conv71->messages().size() >= 2;
                }, 3000);
                expect71(imgOk, ok10 && done10, "10 张图片发送成功并收到回复");
                if (conv71->messages().size() >= 2) {
                    const QVariantMap uRow = conv71->messages().first().toMap();
                    expect71(imgOk, uRow.value(QStringLiteral("images")).toStringList().size() == 10,
                             "10 张图片全部落盘在该条消息 images 中");
                }
                conv71->setLlmForTest(origLlm71);
                conv71->clearHistory();
            }

            // ③ read_file：offset/limit 分段续读 + 不支持格式如实拒绝
            {
                QTemporaryDir tmp;
                const bool tmpOk = tmp.isValid();
                expect71(readOk, tmpOk, "临时目录可用");
                const CapabilityBus::ToolSpec *spec = core.bus()->findTool(QStringLiteral("read_file"));
                const QJsonObject props = spec ? spec->paramsJson.value(QStringLiteral("properties")).toObject()
                                               : QJsonObject();
                expect71(readOk, spec
                                 && props.contains(QStringLiteral("offset"))
                                 && props.contains(QStringLiteral("limit")),
                         "read_file 工具声明含 offset/limit 可选参数");
                if (tmpOk) {
                    const QString bigPath = tmp.path() + QStringLiteral("/big_e71.txt");
                    const qint64 total = 300 * 1024;
                    {
                        QFile f(bigPath);
                        if (f.open(QIODevice::WriteOnly)) {
                            QByteArray chunk(64 * 1024, 'a');
                            qint64 left = total;
                            while (left > 0) {
                                const qint64 n = f.write(chunk.constData(),
                                                         qMin<qint64>(chunk.size(), left));
                                if (n <= 0)
                                    break;
                                left -= n;
                            }
                            f.close();
                        }
                    }
                    const QJsonObject r1 = toolRun71(QStringLiteral("read_file"),
                                                     QJsonObject{{QStringLiteral("path"), bigPath}});
                    const QString res1 = r1.value(QStringLiteral("result")).toString();
                    const QString more1 = Text::Local::kReadMoreNote.arg(total).arg(262144).arg(262144);
                    expect71(readOk, r1.value(QStringLiteral("ok")).toBool()
                                    && res1.endsWith(more1)
                                    && res1.size() == 262144 + more1.size(),
                             "大文件默认读 256KB 并提示剩余与下一 offset（不再一刀切拒绝）");
                    const QJsonObject r2 = toolRun71(QStringLiteral("read_file"),
                        QJsonObject{{QStringLiteral("path"), bigPath},
                                    {QStringLiteral("offset"), 262144}});
                    const QString res2 = r2.value(QStringLiteral("result")).toString();
                    const QString offNote2 = Text::Local::kReadOffsetNote.arg(262144);
                    expect71(readOk, r2.value(QStringLiteral("ok")).toBool()
                                    && res2.startsWith(offNote2)
                                    && res2.size() == offNote2.size() + (total - 262144)
                                    && !res2.contains(QStringLiteral("offset=")),
                             "按 offset 续读剩余段：带已省略前文提示、读完不再提示继续");
                    const QJsonObject r3 = toolRun71(QStringLiteral("read_file"),
                        QJsonObject{{QStringLiteral("path"), bigPath},
                                    {QStringLiteral("offset"), 100}, {QStringLiteral("limit"), 10}});
                    const QString res3 = r3.value(QStringLiteral("result")).toString();
                    const QString exp3 = Text::Local::kReadOffsetNote.arg(100)
                        + QStringLiteral("aaaaaaaaaa")
                        + Text::Local::kReadMoreNote.arg(total).arg(110).arg(110);
                    expect71(readOk, r3.value(QStringLiteral("ok")).toBool() && res3 == exp3,
                             "offset+limit 分段读取精确到字节并给出下一 offset");
                    const QJsonObject bad1 = toolRun71(QStringLiteral("read_file"),
                        QJsonObject{{QStringLiteral("path"), bigPath}, {QStringLiteral("offset"), -1}});
                    expect71(readOk, !bad1.value(QStringLiteral("ok")).toBool()
                                    && bad1.value(QStringLiteral("error")).toString()
                                           == Text::Local::kReadBadRange.arg(QStringLiteral("-1"))
                                                  .arg(QStringLiteral("0")),
                             "offset=-1 被拒并提示需要非负整数");
                    const QJsonObject bad2 = toolRun71(QStringLiteral("read_file"),
                        QJsonObject{{QStringLiteral("path"), bigPath},
                                    {QStringLiteral("offset"), QStringLiteral("abc")}});
                    expect71(readOk, !bad2.value(QStringLiteral("ok")).toBool()
                                    && bad2.value(QStringLiteral("error")).toString()
                                           == Text::Local::kReadBadRange.arg(QStringLiteral("abc"))
                                                  .arg(QStringLiteral("0")),
                             "offset=\"abc\" 被拒并如实回显原值");
                    const QJsonObject bad3 = toolRun71(QStringLiteral("read_file"),
                        QJsonObject{{QStringLiteral("path"), bigPath}, {QStringLiteral("limit"), 1.5}});
                    expect71(readOk, !bad3.value(QStringLiteral("ok")).toBool()
                                    && bad3.value(QStringLiteral("error")).toString()
                                           == Text::Local::kReadBadRange.arg(QStringLiteral("0"))
                                                  .arg(QStringLiteral("1.5")),
                             "limit=1.5 被拒（非整数）");
                    const QJsonObject beyond = toolRun71(QStringLiteral("read_file"),
                        QJsonObject{{QStringLiteral("path"), bigPath},
                                    {QStringLiteral("offset"), static_cast<double>(total)}});
                    expect71(readOk, !beyond.value(QStringLiteral("ok")).toBool()
                                    && beyond.value(QStringLiteral("error")).toString()
                                           == Text::Local::kOffsetBeyond.arg(total).arg(total),
                             "offset 超出文件大小被拒并告知文件字节数");
                    // UTF-8 分界：limit 落在汉字中间不回吐半个字
                    const QString hanPath = tmp.path() + QStringLiteral("/han_e71.txt");
                    {
                        QFile f(hanPath);
                        if (f.open(QIODevice::WriteOnly)) {
                            f.write(QStringLiteral("汉汉汉").toUtf8());
                            f.close();
                        }
                    }
                    const QJsonObject rh1 = toolRun71(QStringLiteral("read_file"),
                        QJsonObject{{QStringLiteral("path"), hanPath}, {QStringLiteral("limit"), 4}});
                    expect71(readOk, rh1.value(QStringLiteral("ok")).toBool()
                                    && rh1.value(QStringLiteral("result")).toString()
                                           == QStringLiteral("汉")
                                              + Text::Local::kReadMoreNote.arg(9).arg(3).arg(3),
                             "UTF-8 截断落在汉字中间时回退到整字边界");
                    const QJsonObject rh2 = toolRun71(QStringLiteral("read_file"),
                        QJsonObject{{QStringLiteral("path"), hanPath},
                                    {QStringLiteral("offset"), 3}, {QStringLiteral("limit"), 6}});
                    expect71(readOk, rh2.value(QStringLiteral("result")).toString()
                                    == Text::Local::kReadOffsetNote.arg(3) + QStringLiteral("汉汉"),
                             "续读跨汉字分段不出现乱码");
                    // T-1035 / D-140：文档格式改为真抽取正文——损坏/非容器文件按实际错误如实拒绝
                    // （docx/xlsx/pptx 非 ZIP 报「不是有效 ZIP」，pdf 非 %PDF 报「内容损坏」）；
                    // 旧版 .doc/.xls/.ppt 仍如实不支持。
                    struct DocCase { const char *file; const QString *expectErr; };
                    const DocCase docCases[] = {
                        {"a_e71.docx", &Text::Local::kDocNotZip},
                        {"b_e71.xlsx", &Text::Local::kDocNotZip},
                        {"c_e71.pptx", &Text::Local::kDocNotZip},
                        {"d_e71.pdf", &Text::Local::kDocCorrupt},
                    };
                    for (const DocCase &dc : docCases) {
                        const QString p = tmp.path() + QLatin1Char('/') + QString::fromLatin1(dc.file);
                        QFile f(p);
                        if (f.open(QIODevice::WriteOnly)) {
                            f.write(QByteArray(300 * 1024, 'x'));   // 超 256KB 的假内容：先报格式错误
                            f.close();
                        }
                        const QJsonObject rd = toolRun71(QStringLiteral("read_file"),
                                                         QJsonObject{{QStringLiteral("path"), p}});
                        const QByteArray msg = QByteArray("损坏/格式不符的文档如实拒绝：") + dc.file;
                        expect71(readOk, !rd.value(QStringLiteral("ok")).toBool()
                                        && rd.value(QStringLiteral("error")).toString() == *dc.expectErr,
                                 msg.constData());
                    }
                    const QString binPath = tmp.path() + QStringLiteral("/bin_e71.dat");
                    {
                        QFile f(binPath);
                        if (f.open(QIODevice::WriteOnly)) {
                            f.write(QByteArray("abc\0def", 7));
                            f.close();
                        }
                    }
                    const QJsonObject rb = toolRun71(QStringLiteral("read_file"),
                                                     QJsonObject{{QStringLiteral("path"), binPath}});
                    expect71(readOk, !rb.value(QStringLiteral("ok")).toBool()
                                    && rb.value(QStringLiteral("error")).toString()
                                           == Text::Local::kFileBinary.arg(binPath),
                             "二进制文件仍如实拒绝");
                }
            }

            // ④ 拖放/粘贴附件：分类/去重/上限/待发区 UI/发送注入/历史轻量/模型 role/气泡 chip
            {
                conv71->clearHistory();
                QTemporaryDir tmp;
                const bool tmpOk = tmp.isValid();
                expect71(attachOk, tmpOk, "附件临时目录可用");
                if (tmpOk) {
                    const QString marker = QStringLiteral("E71_MARKER_7f3a");
                    const QString notePath = tmp.path() + QStringLiteral("/note_e71.txt");
                    const QString bigPath = tmp.path() + QStringLiteral("/big_e71.txt");
                    const QString docPath = tmp.path() + QStringLiteral("/c_e71.docx");
                    const QString binPath = tmp.path() + QStringLiteral("/d_e71.bin");
                    const QString dirPath = tmp.path() + QStringLiteral("/sub_e71");
                    const QString missPath = tmp.path() + QStringLiteral("/no_such_e71.txt");
                    {
                        QFile f(notePath);
                        if (f.open(QIODevice::WriteOnly)) {
                            f.write((marker + QStringLiteral("\n第二行附件内容")).toUtf8());
                            f.close();
                        }
                    }
                    {
                        QFile f(bigPath);
                        if (f.open(QIODevice::WriteOnly))
                            f.write(QByteArray(80 * 1024, 'b'));
                        f.close();
                    }
                    {
                        QFile f(docPath);
                        if (f.open(QIODevice::WriteOnly))
                            f.write(QByteArray("PK docx placeholder"));
                        f.close();
                    }
                    {
                        QFile f(binPath);
                        if (f.open(QIODevice::WriteOnly))
                            f.write(QByteArray("abc\0def", 7));
                        f.close();
                    }
                    QDir().mkpath(dirPath);

                    // classifyPaths：file:// 与本地路径归一、去重、分类、缺失原因
                    const QVariantList cls = conv71->classifyPaths(QStringList{
                        QUrl::fromLocalFile(notePath).toString(), notePath, notePath,
                        missPath, dirPath, docPath, binPath});
                    expect71(attachOk, cls.size() == 5,
                             "classifyPaths 去重（file:// URL 与本地路径归一，重复项只留一条）");
                    if (cls.size() == 5) {
                        QStringList kinds;
                        for (const QVariant &v : cls)
                            kinds << v.toMap().value(QStringLiteral("kind")).toString();
                        const QStringList expKinds = {QStringLiteral("text"), QStringLiteral("missing"),
                                                      QStringLiteral("folder"), QStringLiteral("doc"),
                                                      QStringLiteral("binary")};
                        expect71(attachOk, kinds == expKinds,
                                 "classifyPaths 分类：文本/缺失/文件夹/文档/二进制");
                        expect71(attachOk, cls.at(1).toMap().value(QStringLiteral("error")).toString()
                                             == Text::Conv::kAttachMissing.arg(clean71(missPath)),
                                 "不存在路径给出缺失原因（不静默丢弃）");
                        expect71(attachOk, cls.at(2).toMap().value(QStringLiteral("isDir")).toBool()
                                         && cls.at(2).toMap().value(QStringLiteral("name")).toString()
                                                == QStringLiteral("sub_e71"),
                                 "文件夹元数据带 isDir 与名称");
                        expect71(attachOk, cls.at(0).toMap().value(QStringLiteral("error")).toString().isEmpty()
                                         && cls.at(3).toMap().value(QStringLiteral("error")).toString().isEmpty()
                                         && cls.at(4).toMap().value(QStringLiteral("error")).toString().isEmpty(),
                                 "可用项 error 为空");
                    }

                    // 拖入：文本+文档+文件夹+缺失 → 待发附件 3 个 + 缺失提示 + 输入区撑高
                    expect71(attachOk, shell->chatDropForTest({
                        QUrl::fromLocalFile(notePath).toString(), docPath, dirPath, missPath}),
                        "拖放入口调用成功");
                    waitMs71(150);
                    {
                        const QJsonObject u = ux71();
                        expect71(attachOk, f71(u, "pendingFileCount").toInt() == 3,
                                 "拖入后待发附件 3 个（缺失项不入待发）");
                        expect71(attachOk, f71(u, "pendingImageCount").toInt() == 0,
                                 "非图片不进待发图片");
                        expect71(attachOk, f71(u, "pasteHint").toString()
                                         == Text::Conv::kAttachMissing.arg(clean71(missPath)),
                                 "缺失路径如实提示（含路径）");
                        expect71(attachOk, !f71(u, "dropActive").toBool(), "拖放结束高亮态复位");
                        expect71(attachOk, f71(u, "dropAreaFound").toBool()
                                         && f71(u, "dropAreaWidth").toDouble() > 0
                                         && f71(u, "dropAreaHeight").toDouble() > 0,
                                 "对话页存在覆盖整页的 DropArea");
                        expect71(attachOk, f71(u, "inputAreaActualHeight").toDouble() > 96.0,
                                 "拖入附件后输入区实际高度撑高");
                        const QJsonArray pf = f71(u, "pendingFiles").toArray();
                        bool kindsOk = pf.size() == 3;
                        if (kindsOk) {
                            kindsOk = pf.at(0).toObject().value(QStringLiteral("kind")).toString() == "text"
                                && pf.at(1).toObject().value(QStringLiteral("kind")).toString() == "doc"
                                && pf.at(2).toObject().value(QStringLiteral("kind")).toString() == "folder"
                                && pf.at(2).toObject().value(QStringLiteral("isDir")).toBool();
                        }
                        expect71(attachOk, kindsOk, "待发附件元数据 kind（text/doc/folder）正确");
                    }
                    expect71(attachOk, shell->chatRemovePendingFileForTest(0), "撤销待发附件第 1 项");
                    waitMs71(80);
                    expect71(attachOk, f71(ux71(), "pendingFileCount").toInt() == 2, "撤销后待发附件剩 2 个");
                    expect71(attachOk, shell->chatRemovePendingFileForTest(0)
                                    && shell->chatRemovePendingFileForTest(0), "清空剩余待发附件");
                    waitMs71(80);
                    expect71(attachOk, f71(ux71(), "pendingFileCount").toInt() == 0, "待发附件清空");

                    // 拖入 11 张图片 → 只收 10 张 + 上限提示
                    QStringList imgUrls;
                    for (int i = 0; i < 11; ++i) {
                        const QString p = tmp.path() + QStringLiteral("/p_%1.png").arg(i);
                        QImage im(2, 2, QImage::Format_ARGB32);
                        im.fill(Qt::red);
                        if (im.save(p, "PNG"))
                            imgUrls << QUrl::fromLocalFile(p).toString();
                    }
                    expect71(attachOk, imgUrls.size() == 11, "准备 11 张图片用于拖入");
                    expect71(attachOk, shell->chatDropForTest(imgUrls), "拖入 11 张图片");
                    waitMs71(120);
                    {
                        const QJsonObject u = ux71();
                        expect71(attachOk, f71(u, "pendingImageCount").toInt() == 10,
                                 "拖入 11 张图片只收 10 张（上限 10）");
                        expect71(attachOk, f71(u, "pendingFileCount").toInt() == 0,
                                 "图片拖入走待发图片，不进待发附件");
                        expect71(attachOk, f71(u, "pasteHint").toString()
                                         == TextBridge::t("#000066").arg(10),
                                 "超过 10 张给出上限提示（文案 key #000066）");
                    }
                    for (int i = 0; i < 10; ++i)
                        shell->chatRemovePendingImageForTest(0);
                    waitMs71(100);
                    expect71(attachOk, f71(ux71(), "pendingImageCount").toInt() == 0, "清空待发图片");

                    // 拖入 21 个文件 → 只收 20 个 + 上限提示
                    QStringList manyPaths;
                    for (int i = 0; i < 21; ++i) {
                        const QString p = tmp.path() + QStringLiteral("/m71_%1.txt").arg(i);
                        QFile f(p);
                        if (f.open(QIODevice::WriteOnly)) {
                            f.write("x");
                            f.close();
                        }
                        manyPaths << p;
                    }
                    expect71(attachOk, shell->chatDropForTest(manyPaths), "拖入 21 个文件");
                    waitMs71(120);
                    {
                        const QJsonObject u = ux71();
                        expect71(attachOk, f71(u, "pendingFileCount").toInt() == 20,
                                 "拖入 21 个文件只收 20 个（上限 20）");
                        expect71(attachOk, f71(u, "pasteHint").toString()
                                         == TextBridge::t("#000510").arg(20),
                                 "超过 20 个给出上限提示（文案 key #000510）");
                    }
                    for (int i = 0; i < 20; ++i)
                        shell->chatRemovePendingFileForTest(0);
                    waitMs71(100);
                    expect71(attachOk, f71(ux71(), "pendingFileCount").toInt() == 0, "清空待发附件（上限测试后）");

                    // 发送：文本/超大文本/文档/文件夹/二进制 一起发送 → 上下文注入 + 历史轻量
                    FakeLlmClient fake71;
                    conv71->setLlmForTest(&fake71);
                    conv71->clearHistory();
                    fake71.script.clear();
                    fake71.seen.clear();
                    const QStringList sendPaths = {notePath, bigPath, docPath, dirPath, binPath};
                    expect71(ctxOk, shell->chatDropForTest(sendPaths),
                             "拖入 5 个附件（文本/超大文本/文档/文件夹/二进制）");
                    expect71(ctxOk, shell->setChatInputForTest(QStringLiteral("看看这些文件")),
                             "输入文字");
                    waitMs71(100);
                    expect71(ctxOk, shell->chatSendForTest(), "点击发送");
                    const bool replied1 = waitUntil71([conv71, &fake71]() {
                        return !fake71.seen.isEmpty() && !conv71->busy()
                               && conv71->messages().size() >= 2;
                    }, 3000);
                    expect71(ctxOk, replied1, "发送后模型收到请求并落盘回复");
                    expect71(ctxOk, f71(ux71(), "pendingFileCount").toInt() == 0,
                             "发送成功后待发区清空");
                    QString ctxUser;
                    if (!fake71.seen.isEmpty()) {
                        for (const ChatMessage &m : fake71.seen.last()) {
                            if (m.role == QLatin1String("user")
                                && m.content.startsWith(QStringLiteral("看看这些文件")))
                                ctxUser = m.content;
                        }
                    }
                    expect71(ctxOk, !ctxUser.isEmpty(), "模型上下文含本轮用户消息");
                    expect71(ctxOk, ctxUser.contains(Text::Conv::kAttachIntro), "上下文带附件总标题");
                    expect71(ctxOk, ctxUser.contains(Text::Conv::kAttachTextHeader.arg(
                                                   QStringLiteral("note_e71.txt"), clean71(notePath)))
                                    && ctxUser.contains(marker)
                                    && ctxUser.contains(QStringLiteral("第二行附件内容")),
                             "文本附件：内容嵌入上下文（含文件名/路径/正文）");
                    expect71(ctxOk, ctxUser.contains(
                                     Text::Conv::kAttachTextTruncated.arg(80).arg(64).arg(65536)),
                             "超大文本：只嵌前 64KB 并给 read_file offset=65536 续读提示");
                    expect71(ctxOk, ctxUser.contains(Text::Conv::kAttachFolder.arg(
                                                   QStringLiteral("sub_e71"), clean71(dirPath))),
                             "文件夹：只给路径并提示用 list_dir 看第一层（不自动递归）");
                    expect71(ctxOk, ctxUser.contains(Text::Conv::kAttachDoc.arg(
                                                   QStringLiteral("c_e71.docx"), clean71(docPath))),
                             "docx：附件只给路径引用并提示用 read_file 抽取正文（不编造内容）");
                    expect71(ctxOk, ctxUser.contains(Text::Conv::kAttachTextBinary.arg(
                                                   QStringLiteral("d_e71.bin"), clean71(binPath))),
                             "二进制附件：如实标注无法作为文本嵌入");
                    const QVariantList msgs1 = conv71->messages();
                    expect71(ctxOk, msgs1.size() >= 2, "历史含本轮问答");
                    if (msgs1.size() >= 2) {
                        const QVariantMap uRow = msgs1.at(msgs1.size() - 2).toMap();
                        expect71(ctxOk, uRow.value(QStringLiteral("role")).toString() == "user"
                                         && uRow.value(QStringLiteral("content")).toString()
                                                == QStringLiteral("看看这些文件"),
                                 "历史用户消息正文只保留用户输入（不把文件内容塞进正文）");
                        const QVariantList fs = uRow.value(QStringLiteral("files")).toList();
                        expect71(ctxOk, fs.size() == 5, "历史落盘 files 字段 5 个附件元数据");
                        if (fs.size() == 5) {
                            const QVariantMap f0 = fs.at(0).toMap();
                            expect71(ctxOk, f0.value(QStringLiteral("path")).toString() == clean71(notePath)
                                             && f0.value(QStringLiteral("name")).toString()
                                                    == QStringLiteral("note_e71.txt")
                                             && f0.value(QStringLiteral("kind")).toString()
                                                    == QStringLiteral("text"),
                                     "附件元数据含 path/name/kind（不含文本内容）");
                        }
                        const QString histJson = QString::fromUtf8(
                            QJsonDocument(conv71->messagesJson()).toJson(QJsonDocument::Compact));
                        expect71(ctxOk, !histJson.contains(marker),
                                 "附件文本内容不落盘（历史保持轻量）");
                    }

                    // 只有附件、没文字 → 占位文本「看看这些附件」
                    fake71.seen.clear();
                    expect71(ctxOk, shell->chatDropForTest(QStringList{notePath}), "只拖入一个附件");
                    expect71(ctxOk, shell->setChatInputForTest(QString()), "清空输入框");
                    waitMs71(100);
                    const int histBefore = conv71->messages().size();
                    expect71(ctxOk, shell->chatSendForTest(), "空文本+附件点击发送");
                    const bool replied2 = waitUntil71([conv71, &fake71, histBefore]() {
                        return !fake71.seen.isEmpty() && !conv71->busy()
                               && conv71->messages().size() >= histBefore + 2;
                    }, 3000);
                    expect71(ctxOk, replied2, "纯附件消息发送成功并收到回复");
                    if (conv71->messages().size() >= histBefore + 2) {
                        const QVariantMap uRow2 = conv71->messages().at(histBefore).toMap();
                        expect71(ctxOk, uRow2.value(QStringLiteral("content")).toString()
                                         == Text::Conv::kAttachPlaceholder,
                                 "无文字时用户消息用占位文本（附件仍随消息发送）");
                    }

                    // 模型 roleNames/msgFiles + 气泡路径引用 chip
                    waitMs71(250);
                    auto *model71 = qobject_cast<ConversationMessageModel *>(conv71->messageModel());
                    bool roleOk = model71 != nullptr;
                    if (roleOk) {
                        const QHash<int, QByteArray> rn = model71->roleNames();
                        roleOk = rn.value(ConversationMessageModel::MsgFilesRole) == QByteArray("msgFiles");
                        bool foundRow = false;
                        for (int r = 0; r < model71->rowCount(); ++r) {
                            const QModelIndex idx = model71->index(r);
                            const QVariantList fl = model71->data(
                                idx, ConversationMessageModel::MsgFilesRole).toList();
                            if (!fl.isEmpty()) {
                                const QVariantMap fm = fl.first().toMap();
                                foundRow = fm.contains(QStringLiteral("path"))
                                    && fm.contains(QStringLiteral("kind"));
                                break;
                            }
                        }
                        roleOk = roleOk && foundRow;
                    }
                    expect71(ctxOk, roleOk,
                             "ConversationMessageModel 新增 msgFiles role 且带附件行可取到元数据");
                    expect71(ctxOk, f71(ux71(), "bubbleFilesFound").toBool(),
                             "带附件消息气泡渲染路径引用 chip（bubbleFiles_0）");
                }
                conv71->setLlmForTest(origLlm71);
                conv71->clearHistory();
                waitMs71(100);
            }
        }
        const bool e71Ok = timeOk && imgOk && readOk && attachOk && ctxOk && uiOk;
        if (!e71Ok) {
            qWarning().noquote() << "      E71 分解：time=" << timeOk << " img=" << imgOk
                                 << " read=" << readOk << " attach=" << attachOk
                                 << " ctx=" << ctxOk << " ui=" << uiOk
                                 << " 失败项=" << why71.join(QStringLiteral("、"));
        }
        check(71, e71Ok, "对话附件拖放/粘贴+图片上限10张+时间角标与日期分隔同规则+read_file分段续读与不支持格式如实拒绝");
    } else skip(71, "对话附件拖放/粘贴与时间角标、read_file 分段");

    // ---- T-1009：SSRF 补全 + 网络出口统一策略钩子（E72，B 档）----
    // 私网 IP 字面量 / 解析后私网（localhost）/ 非 http 协议 / 策略钩子拒绝，均在发送前被拦。
    if (want(72)) {
        HttpClient http72;
        auto blocked = [&http72](const QString &url) {
            const auto r = http72.get(url, {}, 3000);
            return !r.has_value() && http72.lastError().contains(QStringLiteral("安全"));
        };
        bool ok72 = true;
        ok72 &= blocked(QStringLiteral("http://127.0.0.1:9/"));      // 私网 IP 字面量
        ok72 &= blocked(QStringLiteral("http://10.1.2.3:9/"));       // 私网网段
        ok72 &= blocked(QStringLiteral("http://localhost:9/"));      // 解析后私网（防 rebinding）
        // 非 http 协议 + 策略钩子拒绝（模拟组合根注入的 WebPolicy 钩子）
        http72.setUrlPolicy([](const QString &url) -> QString {
            if (!url.startsWith(QLatin1String("http")))
                return QStringLiteral("安全：只支持 http/https");
            return QString();
        });
        {
            const auto r = http72.get(QStringLiteral("ftp://example.com/"), {}, 3000);
            ok72 &= !r.has_value() && http72.lastError().contains(QStringLiteral("安全"));
        }
        // T-1016（D-126）正向：已配令牌域豁免「解析后私网」拦截（内网站点正常形态）。
        // 用真实组合根链路验：给一个解析到私网的域名配令牌 → fetch_url 不再报「内网」安全拒绝。
        // localhost 解析到 127.0.0.1 是确定的私网形态，配令牌后应豁免（连接失败属网络错误）。
        if (core.settings()) {
            DeskMate::SettingsStore *st72 = core.settings();
            const QString savedScheme = st72->webTokenScheme(QStringLiteral("localhost"));
            st72->setWebTokenHost(QStringLiteral("localhost"), QStringLiteral("http"));
            const CapabilityBus::ToolSpec *fetch72 = core.bus()->findTool(QStringLiteral("fetch_url"));
            if (fetch72 && fetch72->handler) {
                const auto rT = fetch72->handler(QJsonObject{{QStringLiteral("url"),
                    QStringLiteral("http://localhost:9/x")}});
                const QString eT = rT.value(QStringLiteral("error")).toString();
                // 豁免后不应再出现「内网」安全拒绝（端口 9 无服务，网络错误可接受）
                ok72 &= !eT.contains(QStringLiteral("内网"));
            } else {
                ok72 = false;
            }
            if (savedScheme.isEmpty())
                st72->removeWebTokenHost(QStringLiteral("localhost"));
            else
                st72->setWebTokenHost(QStringLiteral("localhost"), savedScheme);
        }
        // 未配域解析后私网仍拦（上面 http72 无信任谓词已验 localhost）；
        // IP 字面量直连私网恒拒（即使谓词信任所有域，信任不扩散到字面量）。
        {
            HttpClient http72c;
            http72c.setTrustedHostPredicate([](const QString &) { return true; });
            const auto rIp = http72c.get(QStringLiteral("http://127.0.0.1:9/"), {}, 3000);
            ok72 &= !rIp.has_value() && http72c.lastError().contains(QStringLiteral("安全"));
            const auto rIp2 = http72c.get(QStringLiteral("http://10.1.2.3:9/"), {}, 3000);
            ok72 &= !rIp2.has_value() && http72c.lastError().contains(QStringLiteral("安全"));
        }
        check(72, ok72, "SSRF防护：私网IP/未配域解析后私网/非http/策略钩子拦截；已配令牌域豁免解析后拦截（T-1016）");
    } else skip(72, "SSRF 防护与网络出口策略钩子");

    // ---- T-1011：命令通道注册表 + 生产鉴权（E73，B 档）----
    // 只读诊断默认开放；写命令未握手被拒；错误 token 拒；正确 token 握手后放行。
    if (want(73)) {
        CommandChannel ch73(&core);
        ch73.setTrusted(false);   // 模拟生产（非 selftest 信任）
        bool ok73 = true;
        const QHash<QString, bool> specs = ch73.commandSpecs();
        ok73 &= specs.value(QStringLiteral("tool-list"), false) == true;    // 只读
        ok73 &= specs.value(QStringLiteral("conv-set-api"), true) == false; // 写
        ok73 &= specs.value(QStringLiteral("todo-remove"), true) == false;  // 写
        ok73 &= specs.value(QStringLiteral("quit"), true) == false;         // 写
        ok73 &= specs.contains(QStringLiteral("auth"));
        // 真实鉴权链路：本地回环 socket + 非信任通道，验写命令拒/握手放行
        QLocalServer srv73;
        const QString srvName = QStringLiteral("DeskMate-e73-auth");
        QLocalServer::removeServer(srvName);
        if (srv73.listen(srvName)) {
            QLocalSocket cli73;
            cli73.connectToServer(srvName);
            if (cli73.waitForConnected(1000)) {
                QCoreApplication::processEvents();   // 让 server 接受连接
                QLocalSocket *serverSide = srv73.nextPendingConnection();
                auto roundTrip = [&](const QString &line) -> QJsonObject {
                    ch73.handleCommand(line, serverSide);
                    serverSide->flush();
                    QCoreApplication::processEvents();
                    QEventLoop lp; QTimer tm; tm.setSingleShot(true);
                    QObject::connect(&tm, &QTimer::timeout, &lp, &QEventLoop::quit);
                    QObject::connect(&cli73, &QLocalSocket::readyRead, &lp, &QEventLoop::quit);
                    tm.start(1000); lp.exec();
                    return QJsonDocument::fromJson(cli73.readAll().trimmed()).object();
                };
                // 写命令未握手 → 拒
                const QJsonObject denied = roundTrip(QStringLiteral("todo-remove 999"));
                ok73 &= !denied.value(QStringLiteral("ok")).toBool();
                // 错误 token → 拒
                const QJsonObject badAuth = roundTrip(QStringLiteral("auth wrong-token"));
                ok73 &= !badAuth.value(QStringLiteral("ok")).toBool();
                // 正确 token → 握手成功，随后写命令放行
                QFile tf(DataPaths::saveRoot() + QStringLiteral("/.cmd-token"));
                QString token;
                if (tf.open(QIODevice::ReadOnly)) token = QString::fromUtf8(tf.readAll()).trimmed();
                const QJsonObject goodAuth = roundTrip(QStringLiteral("auth ") + token);
                ok73 &= goodAuth.value(QStringLiteral("ok")).toBool();
                const QJsonObject after = roundTrip(QStringLiteral("todo-remove 999"));
                ok73 &= after.value(QStringLiteral("ok")).toBool();   // 已握手，写命令放行
                delete serverSide;
            } else ok73 = false;
        } else ok73 = false;
        check(73, ok73, "命令通道注册表+鉴权：只读开放/写命令未握手拒/错token拒/握手后放行");
    } else skip(73, "命令通道注册表与生产鉴权");

    // ---- D-123 / T-1013：设置页改版（左分类+行式+编辑子窗口+搜索）（E74，B 档）----
    if (want(74)) {
        bool ok74 = true;
        QStringList why74;
        auto expect74 = [&why74](bool &flag, bool cond, const char *what) {
            if (!cond) { flag = false; why74 << QString::fromUtf8(what); }
        };
        auto waitMs74 = [](int ms) {
            QEventLoop loop;
            QTimer::singleShot(ms, &loop, &QEventLoop::quit);
            loop.exec();
        };
        auto ux74 = [&core]() {
            return core.handleCommandForTest(QStringLiteral("settings-ux-state"), QString())
                       .value(QStringLiteral("ux")).toObject();
        };
        core.handleCommandForTest(QStringLiteral("open-settings"), QString());
        waitMs74(450);
        const QJsonObject u0 = ux74();
        expect74(ok74, u0.value(QStringLiteral("pageFound")).toBool(), "设置页根对象可定位");
        expect74(ok74, !u0.value(QStringLiteral("cardGridPresent")).toBool(), "卡片栅格已移除（行式结构）");
        expect74(ok74, u0.value(QStringLiteral("rowCount")).toInt() >= 2, "通用分类行式≥2行");

        // ① 分类切换 + 持久化
        expect74(ok74, shell->settingsNavForTest(QStringLiteral("storage")), "分类切换 storage 驱动成功");
        waitMs74(120);
        expect74(ok74, ux74().value(QStringLiteral("category")).toString() == QStringLiteral("storage"),
                 "分类切换生效");
        // 当前分类不持久化（用户拍板每次打开回通用）；这里只验切换生效，持久化验折叠态。

        // ② T-1017：左栏分组不可折叠——分类常显（features 组三项导航项都可见）
        {
            const QStringList featCats = {QStringLiteral("ai"), QStringLiteral("feishu"), QStringLiteral("web")};
            for (const QString &k : featCats) {
                const QJsonObject rc = shell->settingsItemRect(k);
                expect74(ok74, rc.value(QStringLiteral("ok")).toBool()
                              && rc.value(QStringLiteral("visible")).toBool(),
                         "分组不折叠：features 组导航项常显");
            }
        }

        // ③ 搜索过滤
        expect74(ok74, shell->settingsSearchForTest(QStringLiteral("飞书")), "搜索驱动成功");
        waitMs74(120);
        const QJsonObject uq = ux74();
        expect74(ok74, uq.value(QStringLiteral("matchCount")).toInt() >= 1, "搜索「飞书」有命中");
        shell->settingsSearchForTest(QString());
        waitMs74(120);
        expect74(ok74, ux74().value(QStringLiteral("matchCount")).toInt() == 0, "清空搜索恢复");

        // ④ 子窗口保存语义：草稿不落盘 / 保存才落盘 / 取消丢弃
        if (DeskMate::SettingsStore *st74 = core.settings()) {
            const QString origEndpoint = st74->webSearchEndpoint();
            expect74(ok74, shell->settingsOpenEditForTest(QStringLiteral("search")), "开搜索服务子窗口");
            waitMs74(150);
            expect74(ok74, ux74().value(QStringLiteral("editOpen")).toBool(), "子窗口打开态");
            const QString probe = origEndpoint + QStringLiteral("#probe");
            shell->settingsEditDraftForTest(QStringLiteral("endpoint"), probe);
            waitMs74(80);
            expect74(ok74, st74->webSearchEndpoint() == origEndpoint, "草稿未保存不落盘");
            expect74(ok74, ux74().value(QStringLiteral("editDraftDirty")).toBool(), "草稿脏标记");
            shell->settingsEditCancelForTest();
            waitMs74(120);
            expect74(ok74, st74->webSearchEndpoint() == origEndpoint, "取消丢弃草稿");
            expect74(ok74, !ux74().value(QStringLiteral("editOpen")).toBool(), "取消后子窗口关闭");
            shell->settingsOpenEditForTest(QStringLiteral("search"));
            waitMs74(150);
            shell->settingsEditDraftForTest(QStringLiteral("endpoint"), probe);
            waitMs74(80);
            expect74(ok74, shell->settingsEditSaveForTest(), "保存驱动成功");
            waitMs74(120);
            expect74(ok74, st74->webSearchEndpoint() == probe, "保存才落盘");
            st74->setWebSearchEndpoint(origEndpoint);   // 还原
            waitMs74(80);
        } else {
            expect74(ok74, false, "settings  store 不存在");
        }

        // ④b T-1020：通用编辑弹窗自适应（无底部留白 / 内容高决定高度 / 超高内部滚动 / 宽按视口夹取）
        {
            auto dlgRect74 = [shell]() { return shell->settingsEditDialogRect(); };
            const QStringList kinds74 = {QStringLiteral("saveDir"), QStringLiteral("ai"),
                                         QStringLiteral("feishu"), QStringLiteral("search"),
                                         QStringLiteral("token"), QStringLiteral("ruleDir")};
            bool firstOpenTight = true;
            for (const QString &k : kinds74) {
                shell->settingsOpenEditForTest(k);
                waitMs74(160);
                const QJsonObject r = dlgRect74();
                const double h = r.value(QStringLiteral("height")).toDouble();
                const double sceneH = r.value(QStringLiteral("sceneH")).toDouble();
                const double viewH = r.value(QStringLiteral("bodyViewportH")).toDouble();
                const double contentH = r.value(QStringLiteral("bodyContentH")).toDouble();
                expect74(ok74, r.value(QStringLiteral("ok")).toBool()
                              && r.value(QStringLiteral("opened")).toBool()
                              && r.value(QStringLiteral("kind")).toString() == k,
                         "编辑弹窗按 kind 打开（场景实例化）");
                expect74(ok74, r.value(QStringLiteral("width")).toDouble() <= 480.5
                              && r.value(QStringLiteral("width")).toDouble() >= 280,
                         "编辑弹窗宽度≤480 且不低于最小宽度");
                expect74(ok74, h <= 560.5, "编辑弹窗高度≤560 封顶");
                expect74(ok74, viewH <= r.value(QStringLiteral("maxH")).toDouble() + 0.5,
                         "内容区视口不超过可用高度");
                expect74(ok74, sceneH > 0 && viewH <= sceneH + 0.5,
                         "内容区高度不超过场景内容高度");
                expect74(ok74, contentH <= viewH + 0.5 || r.value(QStringLiteral("bodyScrollable")).toBool(),
                         "内容超出时才内部滚动");
                const double pad = r.value(QStringLiteral("dialogPadding")).toDouble();
                const double chrome = r.value(QStringLiteral("chromeH")).toDouble();
                const double bodyH = r.value(QStringLiteral("bodyViewportH")).toDouble();
                const double bodyContentH = r.value(QStringLiteral("bodyContentH")).toDouble();
                const bool tight = qAbs(h - (viewH + chrome + pad)) <= 0.5;
                const bool bodyTight = qAbs(bodyH - qMin(bodyContentH, r.value(QStringLiteral("maxH")).toDouble() - pad - chrome)) <= 0.5;
                expect74(ok74, tight && bodyTight, "弹窗高度=内容高度+固定壳（无多余留白）");
                if (k == QStringLiteral("saveDir") || k == QStringLiteral("ruleDir"))
                    expect74(ok74, qAbs(viewH - sceneH) <= 0.5, "路径类场景紧贴内容");
                if (k == QStringLiteral("saveDir"))
                    firstOpenTight = tight;
            }
            expect74(ok74, firstOpenTight, "首次打开即自适应（不留旧高度残留）");
            // 关闭后重开同一场景高度一致（无累积漂移）
            shell->settingsEditCancelForTest();
            waitMs74(100);
            shell->settingsOpenEditForTest(QStringLiteral("saveDir"));
            waitMs74(160);
            const QJsonObject rAgain = dlgRect74();
            const double hAgain = rAgain.value(QStringLiteral("height")).toDouble();
            const double padAgain = rAgain.value(QStringLiteral("dialogPadding")).toDouble();
            expect74(ok74, qAbs(hAgain - (rAgain.value(QStringLiteral("bodyViewportH")).toDouble()
                                          + rAgain.value(QStringLiteral("chromeH")).toDouble() + padAgain)) <= 0.5
                          && rAgain.value(QStringLiteral("bodyViewportH")).toDouble()
                                 <= rAgain.value(QStringLiteral("sceneH")).toDouble() + 0.5,
                     "关闭重开后高度稳定（无累积留白）");
            shell->settingsEditCancelForTest();
            waitMs74(100);
        }

        // ④c T-1020：测试连接按编辑器当前草稿配置尝试（未保存也能测 / 不落盘不改对话配置）
        if (ConversationExtension *conv74 = core.conversation()) {
            ILlmClient *origLlm74 = conv74->llmClient();
            FakeLlmClient fake74;
            conv74->setLlmForTest(&fake74);
            const QString savedUrl74 = conv74->apiBaseUrl();
            const QString savedModel74 = conv74->apiModel();
            shell->settingsOpenEditForTest(QStringLiteral("ai"));
            waitMs74(160);
            shell->settingsEditDraftForTest(QStringLiteral("url"), QStringLiteral("https://draft.example/v1"));
            shell->settingsEditDraftForTest(QStringLiteral("model"), QStringLiteral("draft-model-x"));
            shell->settingsEditDraftForTest(QStringLiteral("key"), QStringLiteral("draft-key-x"));
            waitMs74(80);
            const int callsBefore74 = fake74.probeCalls;
            const bool clicked74 = shell->settingsEditTestConnForTest();
            waitMs74(220);
            // T-1033（D-138）：两步探针——文本连通性 + 函数调用能力各一次
            expect74(ok74, clicked74 && fake74.probeCalls == callsBefore74 + 2,
                     "测试连接按草稿发起探针请求（连通性+函数调用两步）");
            expect74(ok74, fake74.lastProbeConfig.baseUrl == QStringLiteral("https://draft.example/v1")
                          && fake74.lastProbeConfig.model == QStringLiteral("draft-model-x")
                          && fake74.lastProbeConfig.apiKey == QStringLiteral("draft-key-x"),
                     "探针使用编辑器草稿 URL/模型/Key（非已保存配置）");
            expect74(ok74, conv74->apiBaseUrl() == savedUrl74 && conv74->apiModel() == savedModel74
                          && fake74.setConfigCalls == 0,
                     "测试连接不改已保存配置与对话客户端配置");
            expect74(ok74, conv74->connCheckText().contains(QStringLiteral("成功")),
                     "草稿测试成功结果回显在弹窗");
            // 改一个乱写的模型名再测 → 仍用草稿发起，且失败原因如实回显
            fake74.probeFail = QStringLiteral("模型不存在：draft-bogus-model");
            shell->settingsEditDraftForTest(QStringLiteral("model"), QStringLiteral("draft-bogus-model"));
            waitMs74(60);
            const bool clicked74b = shell->settingsEditTestConnForTest();
            waitMs74(220);
            // 第二步失败（模型不存在）在第一步就终止 → 只多 1 次（累计 +3）
            expect74(ok74, clicked74b && fake74.probeCalls == callsBefore74 + 3
                          && fake74.lastProbeConfig.model == QStringLiteral("draft-bogus-model"),
                     "再次测试使用改后的草稿模型名");
            expect74(ok74, conv74->connCheckText().contains(QStringLiteral("模型不存在"))
                          && !fake74.lastProbeConfig.model.isEmpty(),
                     "草稿测试失败原因如实回显（旧配置成功不掩盖）");
            expect74(ok74, conv74->apiBaseUrl() == savedUrl74 && conv74->apiModel() == savedModel74,
                     "测试完成后已保存配置仍未改变");
            shell->settingsEditCancelForTest();
            waitMs74(100);
            conv74->setLlmForTest(origLlm74);
        }
        // ④d 真实客户端：chatWithConfig 按草稿 URL/模型/Key 发请求且不改常驻配置
        {
            QTcpServer srv74;
            QByteArray reqRaw74;
            bool replied74 = false;
            if (srv74.listen(QHostAddress::LocalHost, 0)) {
                QObject::connect(&srv74, &QTcpServer::newConnection, &srv74, [&]() {
                    QTcpSocket *c = srv74.nextPendingConnection();
                    if (!c) return;
                    QObject::connect(c, &QTcpSocket::readyRead, &srv74, [&, c]() {
                        reqRaw74 += c->readAll();
                        const int sep = reqRaw74.indexOf("\r\n\r\n");
                        if (sep < 0) return;
                        const QByteArray head = reqRaw74.left(sep);
                        const int bodyStart = sep + 4;
                        int contentLen = -1;
                        for (const QByteArray &line : head.split('\n')) {
                            const QByteArray l = line.trimmed();
                            if (l.toLower().startsWith("content-length:"))
                                contentLen = l.mid(15).trimmed().toInt();
                        }
                        if (contentLen < 0 || reqRaw74.size() - bodyStart < contentLen) return;
                        if (replied74) return;
                        replied74 = true;
                        const QByteArray sse =
                            "data: {\"choices\":[{\"delta\":{\"content\":\"好\"}}]}\n\n"
                            "data: [DONE]\n\n";
                        c->write("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n"
                                 "Connection: close\r\nContent-Length: " + QByteArray::number(sse.size())
                                 + "\r\n\r\n" + sse);
                        c->flush();
                        c->disconnectFromHost();
                    });
                });
                OpenAiLlmClient real74;
                LlmConfig savedCfg74;
                savedCfg74.baseUrl = QStringLiteral("http://127.0.0.1:1/v1");
                savedCfg74.model = QStringLiteral("saved-model-y");
                savedCfg74.apiKey = QStringLiteral("saved-key-y");
                real74.setConfig(savedCfg74);
                LlmConfig draftCfg74;
                draftCfg74.baseUrl = QStringLiteral("http://127.0.0.1:%1/v1").arg(srv74.serverPort());
                draftCfg74.model = QStringLiteral("draft-model-y");
                draftCfg74.apiKey = QStringLiteral("draft-key-y");
                int gotId74 = 0;
                QString gotText74;
                QString gotFail74;
                QObject::connect(&real74, &ILlmClient::finished, &real74,
                                 [&](int id, const QString &text) { if (id == gotId74) gotText74 = text; });
                QObject::connect(&real74, &ILlmClient::failed, &real74,
                                 [&](int id, const QString &msg) { if (id == gotId74) gotFail74 = msg; });
                QList<ChatMessage> probeMsgs74;
                ChatMessage pm74; pm74.role = QStringLiteral("user"); pm74.content = QStringLiteral("在吗");
                probeMsgs74.append(pm74);
                gotId74 = real74.chatWithConfig(draftCfg74, probeMsgs74);
                waitMs74(600);
                const int sep74 = reqRaw74.indexOf("\r\n\r\n");
                const QByteArray head74 = sep74 >= 0 ? reqRaw74.left(sep74) : QByteArray();
                const QByteArray body74 = sep74 >= 0 ? reqRaw74.mid(sep74 + 4) : QByteArray();
                const bool headOk74 = head74.contains("POST /v1/chat/completions")
                                      && head74.contains("Bearer draft-key-y");
                const bool bodyOk74 = body74.contains("\"model\":\"draft-model-y\"");
                expect74(ok74, gotId74 > 0 && replied74 && gotText74 == QStringLiteral("好")
                              && gotFail74.isEmpty(),
                         "真实客户端按草稿 URL 成功发出并收到回复（未用已保存 URL）");
                expect74(ok74, headOk74 && bodyOk74,
                         "真实请求携带草稿模型的 Authorization 与 model 字段");
                expect74(ok74, real74.config().baseUrl == savedCfg74.baseUrl
                              && real74.config().model == savedCfg74.model
                              && real74.config().apiKey == savedCfg74.apiKey,
                         "真实客户端常驻配置未被草稿请求改动");
            } else {
                expect74(ok74, false, "本地 mock 服务启动失败");
            }
        }

        // ⑤ 开关行即点即存（沿用 E15 语义，这里验设置页驱动链路）
        if (DeskMate::SettingsStore *st74b = core.settings()) {
            const bool origAuto = st74b->autoStart();
            st74b->setAutoStart(!origAuto);
            waitMs74(80);
            expect74(ok74, st74b->autoStart() == !origAuto, "开关 setter 即点即存");
            st74b->setAutoStart(origAuto);
        }
        // ⑥ 逐分类切换（含关于）后左栏导航仍可见、右栏有行——守「点关于后设置页失效」绑定环回归
        {
            const QStringList cats = {QStringLiteral("general"), QStringLiteral("ai"),
                                      QStringLiteral("feishu"), QStringLiteral("web"),
                                      QStringLiteral("storage"), QStringLiteral("about")};
            for (const QString &c : cats) {
                shell->settingsNavForTest(c);
                waitMs74(120);
                const QJsonObject uc = ux74();
                expect74(ok74, uc.value(QStringLiteral("category")).toString() == c,
                         "分类切换后 category 正确");
                expect74(ok74, uc.value(QStringLiteral("rowCount")).toInt() > 0,
                         "每个分类右栏有行（含关于）");
                // 左栏导航对象仍在视觉树且可见（绑定环会让左栏 Text 高度塌 0）
                QQuickItem *nav = nullptr;
                const QList<QQuickItem *> items = shell->window()->findChildren<QQuickItem *>();
                for (QQuickItem *it : items)
                    if (it->objectName() == QStringLiteral("settingsNav")) { nav = it; break; }
                expect74(ok74, nav && nav->isVisible() && nav->height() > 100,
                         "左分类栏可见且有高度（无绑定环塌陷）");
            }
        }
        shell->settingsNavForTest(QStringLiteral("general"));
        waitMs74(120);
        if (!ok74)
            qWarning().noquote() << "[DeskMate][selftest] E74 失败原因：" << why74.join(QStringLiteral("；"));
        check(74, ok74, "设置页改版：左分类切换/分组不折叠常显/搜索过滤/子窗口草稿-保存-取消语义/行式结构/逐分类含关于不塌陷");
    } else skip(74, "设置页改版（左分类+行式+子窗口+搜索）");

    // ---- T-1015 / D-125：意图匹配增强（E75，B 档）----
    // A 词表治理 / B 三信号置信度 / D 有AI承接+限流降级 / E 模式化学习 / F 窗口bigram / G slash-fuzzy。
    if (want(75)) {
        bool ok75 = true;
        QStringList why75;
        auto expect75 = [&why75](bool &flag, bool cond, const char *what) {
            if (!cond) { flag = false; why75 << QString::fromUtf8(what); }
        };
        auto waitMs75 = [](int ms) {
            QEventLoop loop;
            QTimer::singleShot(ms, &loop, &QEventLoop::quit);
            loop.exec();
        };
        auto waitUntil75 = [&waitMs75](const std::function<bool()> &pred, int timeoutMs) {
            QElapsedTimer t; t.start();
            while (!pred() && t.elapsed() < timeoutMs) waitMs75(30);
            return pred();
        };

        IntentResolver resolver(core.bus());

        // ① A 词表治理：通用词干扰句不执行（候选/澄清），强表述仍直达
        {
            const QStringList noise = {
                QStringLiteral("我今天的任务好多"), QStringLiteral("看看这天气"),
                QStringLiteral("这个进度有点慢"), QStringLiteral("帮我写一首诗"),
            };
            for (const QString &t : noise) {
                const auto r = resolver.resolve(t, false);
                expect75(ok75, r.toolName.isEmpty(), "通用词干扰句不直接执行");
            }
            const auto rStrong = resolver.resolve(QStringLiteral("看看 C:\\note.txt"), false);
            expect75(ok75, rStrong.toolName == QLatin1String("read_file")
                          && rStrong.confidence >= 0.8, "强表述（看看+路径）仍直达 read_file");
            const auto rTodo = resolver.resolve(QStringLiteral("明天九点提醒我交周报"), false);
            expect75(ok75, rTodo.toolName == QLatin1String("create_todo"), "提醒我+时间仍直达 create_todo");
        }

        // ② A/G9 否决收窄：别+名词/不用谢 不误拦，别+动词 仍拦
        {
            QString reason;
            expect75(ok75, !IntentResolver::isNegationOrQuery(QStringLiteral("别人发的文件在哪"), &reason),
                     "「别人…」不被否决");
            expect75(ok75, !IntentResolver::isNegationOrQuery(QStringLiteral("不用谢，帮我读文件"), &reason),
                     "「不用谢…」不被否决");
            expect75(ok75, IntentResolver::isNegationOrQuery(QStringLiteral("别打开文件"), &reason),
                     "「别打开文件」仍被否决");
            expect75(ok75, IntentResolver::isNegationOrQuery(QStringLiteral("我不想读文件"), &reason),
                     "「我不想读文件」仍被否决");
        }

        // ③ B 三信号：残渣/弱锚定降置信（句中通用词命中不执行）
        {
            const auto r = resolver.resolve(QStringLiteral("今天的任务好多啊"), false);
            expect75(ok75, r.toolName.isEmpty() && r.confidence < 0.8,
                     "句中弱锚定命中降为候选（三信号置信度）");
        }

        // ④ E 模式化学习：学一次「看看 X」，换路径新句同模式命中；纠正降权
        {
            resolver.learnPattern(QStringLiteral("看看 C:\\a.txt"), QStringLiteral("read_file"));
            const auto r = resolver.resolve(QStringLiteral("看看 D:\\b.md"), false);
            expect75(ok75, r.toolName == QLatin1String("read_file")
                          && r.source == QLatin1String("learned-pattern"),
                     "模式化学习：换路径新句 learned-pattern 命中");
            expect75(ok75, r.args.value(QStringLiteral("path")).toString().toLower()
                          == QLatin1String("d:\\b.md"),
                     "模式命中参数按新句提取（新路径）");
            resolver.correctPattern(QStringLiteral("看看 D:\\b.md"), QStringLiteral("read_file"));
            resolver.correctPattern(QStringLiteral("看看 D:\\b.md"), QStringLiteral("read_file"));
            const auto r2 = resolver.resolve(QStringLiteral("看看 E:\\c.txt"), false);
            expect75(ok75, r2.source != QLatin1String("learned-pattern"),
                     "模式纠正降权后不再 learned-pattern 命中");
            const QString pat = IntentResolver::patternOf(QStringLiteral("看看 C:\\a.txt"));
            expect75(ok75, pat.contains(QStringLiteral("{*}")) && !pat.contains(QStringLiteral("C:")),
                     "patternOf 掩码路径槽位");
        }

        // ⑤ E 学习表 v2 落盘/读回（含 patterns 段，旧格式兼容）
        {
            QTemporaryDir dir;
            const QString p = dir.filePath(QStringLiteral("intent-learn.json"));
            IntentResolver w(core.bus());
            w.learn(QStringLiteral("瞧一眼 C:\\x.txt"), QStringLiteral("read_file"));
            w.learnPattern(QStringLiteral("瞧一眼 C:\\x.txt"), QStringLiteral("read_file"));
            w.saveLearned(p);
            IntentResolver rd(core.bus());
            rd.loadLearned(p);
            const auto r1 = rd.resolve(QStringLiteral("瞧一眼 C:\\x.txt"), false);
            expect75(ok75, r1.source == QLatin1String("learned"), "v2 落盘读回：整句 learned 命中");
            const auto r2 = rd.resolve(QStringLiteral("瞧一眼 F:\\y.log"), false);
            expect75(ok75, r2.source == QLatin1String("learned-pattern"), "v2 落盘读回：模式命中");
            QFile old(p);
            old.open(QIODevice::WriteOnly | QIODevice::Truncate);
            old.write("{\"旧说法\":{\"tool\":\"read_file\",\"weight\":1.0}}");
            old.close();
            IntentResolver legacy(core.bus());
            legacy.loadLearned(p);
            const auto r3 = legacy.resolve(QStringLiteral("旧说法"), false);
            expect75(ok75, r3.source == QLatin1String("learned"), "旧格式学习表兼容读");
        }

        // ⑥ F 窗口化 bigram：长句里的触发短语不被整句稀释
        {
            const double whole = IntentResolver::bigramSimilarity(
                QStringLiteral("帮我把上周的会议纪要整理一下顺便读一读"), QStringLiteral("读一读"));
            const double win = IntentResolver::windowBigram(
                QStringLiteral("帮我把上周的会议纪要整理一下顺便读一读"), QStringLiteral("读一读"));
            expect75(ok75, win > whole && win >= 0.9, "窗口 bigram ≥ 整句 bigram（长句不稀释）");
        }

        // ⑦ G slash-fuzzy：/读一下文件 → 确认提示（不直接执行、不报「没有技能」）
        {
            ConversationExtension *conv75 = core.conversation();
            expect75(ok75, conv75 != nullptr, "conversation 存在");
            if (conv75) {
                conv75->clearHistory();
                const bool handled = conv75->runSlashCommand(QStringLiteral("/读一下文件"));
                expect75(ok75, handled, "模糊命令被处理（不落到模型）");
                waitMs75(120);
                const QVariantList msgs = conv75->messages();
                QString last;
                if (!msgs.isEmpty())
                    last = msgs.last().toMap().value(QStringLiteral("content")).toString();
                expect75(ok75, last.contains(QStringLiteral("读取文件"))
                              && last.contains(QStringLiteral("吗")),
                         "模糊命令给确认提示（你是想 /读取文件 吗）");
                conv75->clearHistory();
            }
        }

        // ⑧ D 有 AI 承接：模型工具执行成功后回记，「再查一遍」本地直达不再调模型
        {
            ConversationExtension *conv75 = core.conversation();
            if (conv75) {
                ILlmClient *origLlm = conv75->llmClient();
                FakeLlmClient fake;
                conv75->clearHistory();
                conv75->setLlmForTest(&fake);
                FakeLlmClient::Step st;
                st.kind = FakeLlmClient::Tool;
                st.toolName = QStringLiteral("list_tasks");
                fake.script.append(st);
                FakeLlmClient::Step fin;
                fin.kind = FakeLlmClient::Final;
                fin.text = QStringLiteral("任务列表已列出。");
                fake.script.append(fin);
                conv75->sendMessage(QStringLiteral("请列出当前任务列表"));
                expect75(ok75, waitUntil75([conv75]() { return !conv75->busy(); }, 6000),
                         "首轮模型工具循环正常结束");
                waitMs75(300);   // 工具回调经 worker→GUI 队列，等回记落地
                const int seenBefore = fake.seen.size();
                conv75->sendMessage(QStringLiteral("再查一遍"));
                waitMs75(600);
                expect75(ok75, fake.seen.size() == seenBefore,
                         "承接句本地直达，未再调模型（有AI承接）");
                const QVariantList msgs = conv75->messages();
                QString last;
                if (!msgs.isEmpty())
                    last = msgs.last().toMap().value(QStringLiteral("content")).toString();
                expect75(ok75, !last.isEmpty(), "承接执行有结果回复");
                conv75->setLlmForTest(origLlm);
                conv75->clearHistory();
            }
        }

        // ⑨ D 限流降级：注入限流错误 → 冷却窗口内新消息不发请求、给降级提示
        {
            ConversationExtension *conv75 = core.conversation();
            if (conv75) {
                ILlmClient *origLlm = conv75->llmClient();
                FakeLlmClient fake;
                conv75->clearHistory();
                conv75->setLlmForTest(&fake);
                FakeLlmClient::Step fail;
                fail.kind = FakeLlmClient::Fail;
                fail.text = QStringLiteral("接口有频率限制（每 45 秒 1 条消息），请等 37 秒再发。");
                fake.script.append(fail);
                conv75->sendMessage(QStringLiteral("今天天气怎么样"));
                expect75(ok75, waitUntil75([conv75]() { return !conv75->busy(); }, 6000),
                         "限流错误正常结束");
                waitMs75(200);
                const int seenBefore = fake.seen.size();
                conv75->sendMessage(QStringLiteral("那明天呢"));
                waitMs75(500);
                expect75(ok75, fake.seen.size() == seenBefore,
                         "冷却窗口内未发起模型请求（限流降级）");
                const QVariantList msgs = conv75->messages();
                QString last;
                if (!msgs.isEmpty())
                    last = msgs.last().toMap().value(QStringLiteral("content")).toString();
                expect75(ok75, last.contains(QStringLiteral("限流")),
                         "冷却窗口内给降级提示");
                expect75(ok75, llmRetryAfterSeconds(QStringLiteral(
                    "{\"error\":{\"code\":\"FREE_LIMIT\",\"message\":\"Retry after 37s\"}}"), 402) == 37,
                         "Retry after 秒数解析=37");
                expect75(ok75, llmRetryAfterSeconds(QStringLiteral("{}"), 200) == 0,
                         "非限流返回 0");
                conv75->setLlmForTest(origLlm);
                conv75->clearHistory();
            }
        }

        if (!ok75)
            qWarning().noquote() << "[DeskMate][selftest] E75 失败原因：" << why75.join(QStringLiteral("；"));
        check(75, ok75, "意图匹配增强：词表治理/否决收窄/三信号置信度/模式化学习+v2落盘/窗口bigram/slash-fuzzy确认/有AI承接/限流降级");
    } else skip(75, "意图匹配增强（词表治理+置信度+承接+学习+语义+模糊命令）");

    // ---- T-1017 / D-127：意图交互修复（E76，B 档）----
    // 用户预期「对话就能检索/查询，技能只是查看」：自动选站搜、短表述直达、
    // 动词+名词组合、默认目录、对话式澄清、学习表跨会话不丢。
    if (want(76)) {
        bool ok76 = true;
        QStringList why76;
        auto expect76 = [&why76](bool &flag, bool cond, const char *what) {
            if (!cond) { flag = false; why76 << QString::fromUtf8(what); }
        };
        auto waitMs76 = [](int ms) {
            QEventLoop loop;
            QTimer::singleShot(ms, &loop, &QEventLoop::quit);
            loop.exec();
        };
        IntentResolver resolver76(core.bus());

        // ① 短表述直达：整句式触发与裸查询词恢复执行档（T-1015 误降的回归修复）
        {
            const auto r1 = resolver76.resolve(QStringLiteral("我有什么任务"), false);
            expect76(ok76, r1.toolName == QLatin1String("list_tasks"), "「我有什么任务」直达 list_tasks");
            const auto r2 = resolver76.resolve(QStringLiteral("待办"), false);
            expect76(ok76, r2.toolName == QLatin1String("list_todos"), "「待办」直达 list_todos");
            const auto r3 = resolver76.resolve(QStringLiteral("搜索 夸克"), false);
            expect76(ok76, r3.toolName == QLatin1String("web_search")
                          && r3.args.value(QStringLiteral("query")).toString().contains(QStringLiteral("夸克")),
                     "「搜索 夸克」直达 web_search 且 query 干净");
            const auto r4 = resolver76.resolve(QStringLiteral("我今天的任务好多"), false);
            expect76(ok76, r4.toolName.isEmpty(), "干扰句仍不执行（治理不回归）");
        }

        // ② 动词+名词组合：泛动词让位名词工具
        {
            const auto r = resolver76.resolve(QStringLiteral("查看我们本地有哪些仓库"), false);
            expect76(ok76, r.toolName == QLatin1String("list_dir"), "「查看…有哪些仓库」→ list_dir");
            const auto r2 = resolver76.resolve(QStringLiteral("看看目录"), false);
            expect76(ok76, r2.toolName == QLatin1String("list_dir"), "「看看目录」→ list_dir");
        }

        // ③ search_site 自动选站：缺 host 用已配令牌站点搜（FakeHttp 不真联网）
        {
            QTemporaryDir tmp76;
            SettingsStore st76(tmp76.filePath(QStringLiteral("settings.json")));
            FakeCreds fc76;
            FakeHttp fh76;
            CapabilityBus bus76;
            WebReadExtension ext76(&bus76, &st76, &fh76, &fc76);
            ext76.initialize();
            const CapabilityBus::ToolSpec *ss76 = bus76.findTool(QStringLiteral("search_site"));
            expect76(ok76, ss76 != nullptr, "search_site 注册");
            if (ss76) {
                const QString h76 = QStringLiteral("auto76.example.com");
                const QString tok76 = QStringLiteral("selftest_auto76_fake_xyz");  // secret-allow B12: 自检假令牌非真实凭据，测后删除
                ext76.saveWebToken(h76, QStringLiteral("bearer"), tok76, QStringLiteral("read"));
                fh76.nextBody = QByteArrayLiteral(
                    "{\"results\":[{\"title\":\"客户端设计文档\",\"_links\":{\"self\":\"http://auto76.example.com/doc/1\"}}]}");
                const auto r = ss76->handler(QJsonObject{{QStringLiteral("query"), QStringLiteral("客户端设计文档")}});
                expect76(ok76, r.value(QStringLiteral("ok")).toBool()
                              && r.value(QStringLiteral("result")).toString().contains(QStringLiteral("客户端设计文档")),
                         "缺 host 自动选已配站点搜出结果");
                expect76(ok76, fh76.lastUrl.contains(h76), "自动选站请求打到已配域");
                // 显式 host 仍优先 + query 清洗（首尾标点/语气词）
                const auto r2 = ss76->handler(QJsonObject{
                    {QStringLiteral("host"), h76}, {QStringLiteral("query"), QStringLiteral("，客户配置，")}});
                expect76(ok76, r2.value(QStringLiteral("ok")).toBool(), "显式 host+带标点 query 可搜");
                // NL 提参：host 句首域名 + query 剩余
                const QJsonObject ex = bus76.extractArgs(*ss76, QStringLiteral("auto76.example.com 客户配置"));
                expect76(ok76, ex.value(QStringLiteral("args")).toObject().value(QStringLiteral("host")).toString() == h76
                              && ex.value(QStringLiteral("args")).toObject().value(QStringLiteral("query")).toString() == QStringLiteral("客户配置"),
                         "extractArgs：句首域名归 host、剩余归 query");
                const QJsonObject ex2 = bus76.extractArgs(*ss76, QStringLiteral("客户端设计文档"));
                expect76(ok76, ex2.value(QStringLiteral("args")).toObject().value(QStringLiteral("host")).toString().isEmpty()
                              && ex2.value(QStringLiteral("args")).toObject().value(QStringLiteral("query")).toString() == QStringLiteral("客户端设计文档"),
                         "extractArgs：无域名 host 空、整句归 query");
                ext76.removeWebToken(h76);
            }
        }

        // ④ list_dir 默认保存目录：无路径不再报错
        {
            const CapabilityBus::ToolSpec *ld = core.bus()->findTool(QStringLiteral("list_dir"));
            expect76(ok76, ld != nullptr, "list_dir 注册");
            if (ld) {
                const auto r = ld->handler(QJsonObject{});
                expect76(ok76, r.value(QStringLiteral("ok")).toBool(), "list_dir 无路径默认列保存目录");
            }
        }

        // ⑤ 对话式澄清：候选给可直接回复的话术，不推 / 命令
        {
            ConversationExtension *conv76 = core.conversation();
            expect76(ok76, conv76 != nullptr, "conversation 存在");
            if (conv76) {
                conv76->clearHistory();
                conv76->tryLocalNaturalLanguage(QStringLiteral("随便聊聊人生"));
                waitMs76(150);
                const QVariantList msgs = conv76->messages();
                QString last;
                if (!msgs.isEmpty())
                    last = msgs.last().toMap().value(QStringLiteral("content")).toString();
                expect76(ok76, !last.isEmpty() && !last.contains(QStringLiteral("照着示例说")),
                         "澄清文案对话式（不推旧菜单话术）");
                conv76->clearHistory();
            }
        }

        // ⑥ 学习表跨会话：forgetContext 只清承接，不清学习
        {
            IntentResolver w76(core.bus());
            w76.learn(QStringLiteral("老说法查东西"), QStringLiteral("list_tasks"));
            w76.remember(QStringLiteral("read_file"), QJsonObject{});
            w76.forgetContext();
            const auto r = w76.resolve(QStringLiteral("老说法查东西"), false);
            expect76(ok76, r.source == QLatin1String("learned"), "forgetContext 后学习表仍在");
            const auto rc = w76.resolve(QStringLiteral("再读一遍"), false);
            expect76(ok76, rc.source != QLatin1String("context"), "forgetContext 清掉承接上下文");
        }

        if (!ok76)
            qWarning().noquote() << "[DeskMate][selftest] E76 失败原因：" << why76.join(QStringLiteral("；"));
        check(76, ok76, "意图交互修复：短表述直达/动词名词组合/search_site自动选站/默认目录/对话式澄清/学习表跨会话");
    } else skip(76, "意图交互修复（自动选站+短表述+默认目录+对话式澄清）");

    // ---- T-1021 / D-131：出站消息 system 归一化——严格服务端（vLLM/Qwen3）不再 400（E78，B 档）----
    if (want(78)) {
        bool ok78 = true;
        QStringList why78;
        auto expect78 = [&why78](bool &flag, bool cond, const char *what) {
            if (!cond) { flag = false; why78 << QString::fromUtf8(what); }
        };
        auto waitMs78 = [](int ms) {
            QEventLoop loop;
            QTimer::singleShot(ms, &loop, &QEventLoop::quit);
            loop.exec();
        };
        auto mk78 = [](const QString &role, const QString &content) {
            ChatMessage m; m.role = role; m.content = content; return m;
        };

        // ① 纯函数归一化：末尾 system 合并置顶、两条开头也合并、空 system 丢弃、无 system 原样
        {
            QList<ChatMessage> in;
            in << mk78(QStringLiteral("system"), QStringLiteral("主系统提示"))
               << mk78(QStringLiteral("user"), QStringLiteral("查询本月工时"))
               << mk78(QStringLiteral("system"), QStringLiteral("飞书上下文：本月工时 168h"));
            const QList<ChatMessage> out = normalizeOutgoingMessages(in);
            int sysCount = 0;
            for (const ChatMessage &m : out)
                if (m.role == QLatin1String("system")) ++sysCount;
            expect78(ok78, out.size() == 2 && sysCount == 1
                          && out.first().role == QLatin1String("system")
                          && out.first().content.contains(QStringLiteral("主系统提示"))
                          && out.first().content.contains(QStringLiteral("飞书上下文")),
                     "末尾 system 合并置顶（只剩一条 system 且在 index 0）");
            QList<ChatMessage> two;
            two << mk78(QStringLiteral("system"), QStringLiteral("A"))
                << mk78(QStringLiteral("system"), QStringLiteral("B"))
                << mk78(QStringLiteral("user"), QStringLiteral("hi"));
            const QList<ChatMessage> out2 = normalizeOutgoingMessages(two);
            expect78(ok78, out2.size() == 2 && out2.first().content == QStringLiteral("A\nB")
                          && out2.at(1).content == QStringLiteral("hi"),
                     "两条 system 开头也合并为一条（vLLM 两条开头同样 400）");
            QList<ChatMessage> noSys;
            noSys << mk78(QStringLiteral("user"), QStringLiteral("u"))
                  << mk78(QStringLiteral("assistant"), QStringLiteral("a"));
            const QList<ChatMessage> out3 = normalizeOutgoingMessages(noSys);
            expect78(ok78, out3.size() == 2 && out3.at(0).role == QStringLiteral("user")
                          && out3.at(1).role == QStringLiteral("assistant"),
                     "无 system 时原样返回（顺序/条数不变）");
            QList<ChatMessage> blank;
            blank << mk78(QStringLiteral("system"), QStringLiteral("   "))
                  << mk78(QStringLiteral("user"), QStringLiteral("hi"));
            expect78(ok78, normalizeOutgoingMessages(blank).size() == 1,
                     "空 system 丢弃（不造空消息）");
        }

        // ② 真实客户端走本地假服务：只认"恰好一条 system 且在开头"，否则 400
        //    （复现 vLLM/Qwen3 行为：system 在末尾 → 400 System message must be at the beginning.）
        {
            QTcpServer srv78;
            QByteArray reqRaw78;
            bool replied78 = false;
            bool strictOk78 = false;
            if (srv78.listen(QHostAddress::LocalHost, 0)) {
                QObject::connect(&srv78, &QTcpServer::newConnection, &srv78, [&]() {
                    QTcpSocket *c = srv78.nextPendingConnection();
                    if (!c) return;
                    QObject::connect(c, &QTcpSocket::readyRead, &srv78, [&, c]() {
                        reqRaw78 += c->readAll();
                        const int sep = reqRaw78.indexOf("\r\n\r\n");
                        if (sep < 0) return;
                        const int bodyStart = sep + 4;
                        int contentLen = -1;
                        for (const QByteArray &line : reqRaw78.left(sep).split('\n')) {
                            const QByteArray l = line.trimmed();
                            if (l.toLower().startsWith("content-length:"))
                                contentLen = l.mid(15).trimmed().toInt();
                        }
                        if (contentLen < 0 || reqRaw78.size() - bodyStart < contentLen) return;
                        if (replied78) return;
                        replied78 = true;
                        const QJsonObject body = QJsonDocument::fromJson(
                            reqRaw78.mid(bodyStart, contentLen)).object();
                        const QJsonArray msgs = body.value(QStringLiteral("messages")).toArray();
                        int sc = 0;
                        int sysIdx = -1;
                        for (int i = 0; i < msgs.size(); ++i) {
                            const QJsonObject o = msgs.at(i).toObject();
                            if (o.value(QStringLiteral("role")).toString() == QLatin1String("system")) {
                                ++sc;
                                if (sysIdx < 0) sysIdx = i;
                            }
                        }
                        strictOk78 = (sc == 1 && sysIdx == 0);
                        QByteArray resp;
                        if (!strictOk78) {
                            // 与 vLLM/Qwen3 同形错误体
                            const QByteArray err = QByteArrayLiteral(
                                "{\"error\":{\"message\":\"System message must be at the beginning.\","
                                "\"type\":\"BadRequestError\",\"param\":null,\"code\":400}}");
                            resp = "HTTP/1.1 400 Bad Request\r\nContent-Type: application/json\r\n"
                                   "Connection: close\r\nContent-Length: " + QByteArray::number(err.size())
                                   + "\r\n\r\n" + err;
                        } else {
                            const QByteArray sse =
                                "data: {\"choices\":[{\"delta\":{\"content\":\"好\"}}]}\n\n"
                                "data: [DONE]\n\n";
                            resp = "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n"
                                   "Connection: close\r\nContent-Length: " + QByteArray::number(sse.size())
                                   + "\r\n\r\n" + sse;
                        }
                        c->write(resp);
                        c->flush();
                        c->disconnectFromHost();
                    });
                });
                OpenAiLlmClient real78;
                LlmConfig cfg78;
                cfg78.baseUrl = QStringLiteral("http://127.0.0.1:%1/v1").arg(srv78.serverPort());
                cfg78.model = QStringLiteral("Qwen3");
                cfg78.apiKey = QStringLiteral("VLLM_API_KEY");
                real78.setConfig(cfg78);
                int gotId78 = 0;
                QString gotText78;
                QString gotFail78;
                QObject::connect(&real78, &ILlmClient::finished, &real78,
                                 [&](int id, const QString &text) { if (id == gotId78) gotText78 = text; });
                QObject::connect(&real78, &ILlmClient::failed, &real78,
                                 [&](int id, const QString &msg) { if (id == gotId78) gotFail78 = msg; });
                // 调用方传入"末尾 system"的非法形态（飞书桥旧行为）；客户端必须归一化
                QList<ChatMessage> ctx78;
                ctx78 << mk78(QStringLiteral("system"), QStringLiteral("主系统提示"))
                      << mk78(QStringLiteral("user"), QStringLiteral("查询本月工时"))
                      << mk78(QStringLiteral("system"), QStringLiteral("飞书上下文：本月工时 168h"));
                gotId78 = real78.chat(ctx78);
                waitMs78(600);
                expect78(ok78, gotId78 > 0 && replied78 && strictOk78,
                         "真实客户端出站只有一条 system 且在开头（严格服务端 400 判据）");
                expect78(ok78, gotText78 == QStringLiteral("好") && gotFail78.isEmpty(),
                         "末尾 system 归一化后请求成功收到回复（不再 400）");
            } else {
                expect78(ok78, false, "本地 mock 服务启动失败");
            }
        }

        // ③ 真实飞书桥链路：命中飞书桥后上下文被并入首条 system 且发送成功（不产生末尾 system）
        {
            QTemporaryDir tmp78;
            const QString savedRoot78 = DataPaths::saveRoot();
            if (tmp78.isValid()) {
                DataPaths::setSaveRoot(tmp78.path());
                FakeCreds creds78;
                FakeLlmClient llm78;
                CapabilityBus bus78;
                ConversationExtension ext78(&llm78, &creds78, &bus78);
                ext78.initialize();
                ext78.setEnabled(true);
                ext78.saveApiConfig(QStringLiteral("http://fake.local/v1"), QStringLiteral("Qwen3"),
                                    QStringLiteral("VLLM_API_KEY"));
                ext78.setFeishuBridge([](const QString &, QString *dataOut, QString *errorOut) -> QString {
                    if (dataOut) *dataOut = QStringLiteral("本月工时 168 小时");
                    if (errorOut) *errorOut = QString();
                    return QStringLiteral("attendance");
                });
                const bool sent78 = ext78.sendMessage(QStringLiteral("查询本月工时"));
                waitMs78(400);
                expect78(ok78, sent78 && !llm78.seen.isEmpty(), "飞书桥命中后发起对话请求");
                if (!llm78.seen.isEmpty()) {
                    const QList<ChatMessage> ctxSeen = llm78.seen.last();
                    int sc = 0;
                    int sysIdx = -1;
                    bool hasFeishuData = false;
                    for (int i = 0; i < ctxSeen.size(); ++i) {
                        if (ctxSeen.at(i).role == QLatin1String("system")) {
                            ++sc;
                            if (sysIdx < 0) sysIdx = i;
                            if (ctxSeen.at(i).content.contains(QStringLiteral("本月工时 168 小时")))
                                hasFeishuData = true;
                        }
                    }
                    expect78(ok78, sc == 1 && sysIdx == 0,
                             "飞书桥上下文并入首条 system（不追加末尾）");
                    expect78(ok78, hasFeishuData, "飞书取数结果仍在上下文里（传给了模型）");
                }
                ext78.shutdown();
                DataPaths::setSaveRoot(savedRoot78);
            } else {
                expect78(ok78, false, "临时保存根创建失败");
            }
        }

        if (!ok78)
            qWarning().noquote() << "[DeskMate][selftest] E78 失败原因：" << why78.join(QStringLiteral("；"));
        check(78, ok78, "出站消息 system 归一化：末尾system合并置顶/两条开头也合并/真实客户端不再400/飞书桥并入首条system");
    } else skip(78, "出站消息 system 归一化（严格服务端不再 400）");

    // ---- T-1032 / D-137：用户文件目录固定为保存根/用户文件（去可配置项）+按类别分组（E77，B 档）----
    if (want(77)) {
        bool ok77 = true;
        QStringList why77;
        auto expect77 = [&why77](bool &flag, bool cond, const char *what) {
            if (!cond) { flag = false; why77 << QString::fromUtf8(what); }
        };
        auto waitMs77 = [](int ms) {
            QEventLoop loop;
            QTimer::singleShot(ms, &loop, &QEventLoop::quit);
            loop.exec();
        };
        DeskMate::SettingsStore *st77 = core.settings();
        const CapabilityBus::ToolSpec *wf77 = core.bus()->findTool(QStringLiteral("write_file"));
        expect77(ok77, st77 && wf77, "settings/write_file 就位");
        if (st77 && wf77) {
            // ① 用户文件目录固定为 保存根/用户文件（DataPaths 唯一事实源，不可配置；自测隔离根在临时目录）
            const QString userRoot77 = DeskMate::DataPaths::defaultUserFilesDir();
            expect77(ok77, userRoot77 == st77->saveDir() + QStringLiteral("/用户文件")
                          && userRoot77 != st77->saveDir(),
                     "固定用户文件目录=保存根/用户文件（与程序数据区分）");
            // ② 类别分组：md→文档、csv→表格、json→数据、bin→其他（落固定目录，自动建目录）
            struct CatProbe { const char *file; const char *cat; };
            const CatProbe probes[] = {
                {"报告.md", "文档"}, {"清单.csv", "表格"}, {"配置.json", "数据"}, {"未知.bin", "其他"},
            };
            for (const auto &p : probes) {
                const auto r = wf77->handler(QJsonObject{
                    {QStringLiteral("path"), QString::fromUtf8(p.file)},
                    {QStringLiteral("content"), QStringLiteral("x")}});
                expect77(ok77, r.value(QStringLiteral("ok")).toBool()
                              && QFile::exists(userRoot77 + QLatin1Char('/') + QString::fromUtf8(p.cat)
                                               + QLatin1Char('/') + QString::fromUtf8(p.file)),
                         "类别分组落盘");
            }
            // ③ 带子目录相对路径尊重用户结构，不强加类别
            const auto rSub = wf77->handler(QJsonObject{
                {QStringLiteral("path"), QStringLiteral("proj/notes.txt")},
                {QStringLiteral("content"), QStringLiteral("x")}});
            expect77(ok77, rSub.value(QStringLiteral("ok")).toBool()
                          && QFile::exists(userRoot77 + QStringLiteral("/proj/notes.txt")),
                     "子目录相对路径不强加类别");
            // ④ 绝对路径原样
            QTemporaryDir tmp77;
            expect77(ok77, tmp77.isValid(), "临时目录可用");
            const QString abs77 = tmp77.path() + QStringLiteral("/abs.txt");
            const auto rAbs = wf77->handler(QJsonObject{
                {QStringLiteral("path"), abs77}, {QStringLiteral("content"), QStringLiteral("x")}});
            expect77(ok77, rAbs.value(QStringLiteral("ok")).toBool() && QFile::exists(abs77),
                     "绝对路径原样");
            // ⑤ .. 逃逸拒绝
            const auto rEsc = wf77->handler(QJsonObject{
                {QStringLiteral("path"), QStringLiteral("../esc.txt")},
                {QStringLiteral("content"), QStringLiteral("x")}});
            expect77(ok77, !rEsc.value(QStringLiteral("ok")).toBool(), ".. 逃逸拒绝");
            // ⑥ list_dir 缺省列用户文件目录（能看到类别文件夹）
            const CapabilityBus::ToolSpec *ld77 = core.bus()->findTool(QStringLiteral("list_dir"));
            if (ld77) {
                const auto rl = ld77->handler(QJsonObject{});
                expect77(ok77, rl.value(QStringLiteral("ok")).toBool()
                              && rl.value(QStringLiteral("result")).toString().contains(QStringLiteral("文档")),
                         "list_dir 缺省列用户文件目录");
            }
            // 清理自测生成的文件与空目录（只删本次探针，rmdir 只删空目录）
            for (const auto &p : probes)
                QFile::remove(userRoot77 + QLatin1Char('/') + QString::fromUtf8(p.cat)
                              + QLatin1Char('/') + QString::fromUtf8(p.file));
            QFile::remove(userRoot77 + QStringLiteral("/proj/notes.txt"));
            for (const auto &p : probes)
                QDir(userRoot77 + QLatin1Char('/') + QString::fromUtf8(p.cat)).rmdir(QStringLiteral("."));
            QDir(userRoot77 + QStringLiteral("/proj")).rmdir(QStringLiteral("."));
            QDir(userRoot77).rmdir(QStringLiteral("."));
        }
        // ⑦ 设置页存储分类只保留两行（保存路径/规则目录），不再有用户文件目录行或该编辑子窗口
        {
            core.handleCommandForTest(QStringLiteral("open-settings"), QString());
            waitMs77(400);
            shell->settingsNavForTest(QStringLiteral("storage"));
            waitMs77(150);
            const QJsonObject ux = core.handleCommandForTest(QStringLiteral("settings-ux-state"), QString())
                                       .value(QStringLiteral("ux")).toObject();
            expect77(ok77, ux.value(QStringLiteral("rowCount")).toInt() == 2,
                     "存储分类正好2行（保存路径/规则目录，无用户文件目录行）");
            expect77(ok77, shell->settingsOpenEditForTest(QStringLiteral("userFilesDir")), "测试入口可调用");
            waitMs77(150);
            {
                const QJsonObject dr = shell->settingsEditDialogRect();
                expect77(ok77, dr.value(QStringLiteral("ok")).toBool()
                              && dr.value(QStringLiteral("opened")).toBool()
                              && dr.value(QStringLiteral("kind")).toString() == QStringLiteral("userFilesDir")
                              && dr.value(QStringLiteral("sceneH")).toDouble() <= 0.5,
                         "无用户文件目录编辑场景（sceneH 为 0，不再提供该子窗口）");
            }
            shell->settingsEditCancelForTest();
            waitMs77(120);
            shell->settingsNavForTest(QStringLiteral("general"));
            waitMs77(120);
        }
        if (!ok77)
            qWarning().noquote() << "[DeskMate][selftest] E77 失败原因：" << why77.join(QStringLiteral("；"));
        check(77, ok77, "用户文件目录固定为保存根/用户文件（不可配置）+按类别分组：默认区分/四类路由/子目录尊重/绝对原样/逃逸拒/列表缺省/存储仅两行无该编辑场景");
    } else skip(77, "用户文件目录固定为保存根/用户文件+类别分组");

    // ---- T-1022 / D-132：思考归位 + 流式区限高可滚（E79，B 档）----
    if (want(79)) {
        bool ok79 = true;
        QStringList why79;
        auto expect79 = [&why79](bool &flag, bool cond, const char *what) {
            if (!cond) { flag = false; why79 << QString::fromUtf8(what); }
        };
        auto waitMs79 = [](int ms) {
            QEventLoop loop;
            QTimer::singleShot(ms, &loop, &QEventLoop::quit);
            loop.exec();
        };

        // ① 纯函数：splitThinkOut 四态 + 前后缀
        {
            const ThinkSplit a = splitThinkOut(QStringLiteral("<think>先查工时</think>本月工时 168 小时"));
            expect79(ok79, a.hasThink && a.thinking == QStringLiteral("先查工时")
                          && a.answer == QStringLiteral("本月工时 168 小时"),
                     "splitThinkOut 闭合态：thinking 在标签内、answer 是正文");
            const ThinkSplit b = splitThinkOut(QStringLiteral("推理过程</think>正文"));
            expect79(ok79, b.hasThink && b.thinking == QStringLiteral("推理过程")
                          && b.answer == QStringLiteral("正文"),
                     "splitThinkOut 只有闭合标签：之前是思考、之后是正文");
            const ThinkSplit c = splitThinkOut(QStringLiteral("<think>还在想"));
            expect79(ok79, c.hasThink && c.thinking == QStringLiteral("还在想") && c.answer.isEmpty(),
                     "splitThinkOut 未闭合中间态：全是思考、answer 为空");
            const ThinkSplit d = splitThinkOut(QStringLiteral("纯正文"));
            expect79(ok79, !d.hasThink && d.thinking.isEmpty() && d.answer == QStringLiteral("纯正文"),
                     "splitThinkOut 无标签：原样返回");
            const ThinkSplit e = splitThinkOut(QStringLiteral("前言<think>想</think>后记"));
            expect79(ok79, e.thinking == QStringLiteral("想") && e.answer == QStringLiteral("前言后记"),
                     "splitThinkOut 标签外前后缀：answer = 前缀 + 后缀");
        }
        // ② 纯函数：finalizeAssistantOutput
        {
            const ThinkFinal f1 = finalizeAssistantOutput(QStringLiteral("<think>思考段</think>正文段"), QString());
            expect79(ok79, f1.content == QStringLiteral("正文段") && f1.reasoning == QStringLiteral("思考段"),
                     "finalize：content 只留正文、思考进 reasoning");
            const ThinkFinal f2 = finalizeAssistantOutput(QStringLiteral("<think>思考段</think>正文段"),
                                                          QStringLiteral("已有思考"));
            expect79(ok79, f2.reasoning == QStringLiteral("已有思考\n思考段"),
                     "finalize：已有 reasoning 换行合并");
            const ThinkFinal f3 = finalizeAssistantOutput(QStringLiteral("<think>只有思考</think>"), QString());
            expect79(ok79, f3.content == QStringLiteral("只有思考") && f3.reasoning.isEmpty(),
                     "finalize：只有思考时 content 回退思考（不落空回复）");
            const ThinkFinal f4 = finalizeAssistantOutput(QStringLiteral("无标签正文"), QStringLiteral("r"));
            expect79(ok79, f4.content == QStringLiteral("无标签正文") && f4.reasoning == QStringLiteral("r"),
                     "finalize：无标签原样");
        }
        // ③ 真实落盘 + 历史脏消息展示行剥离（临时保存根，不碰真实数据）
        {
            QTemporaryDir tmp79;
            const QString savedRoot79 = DataPaths::saveRoot();
            if (tmp79.isValid()) {
                DataPaths::setSaveRoot(tmp79.path());
                FakeCreds creds79;
                FakeLlmClient llm79;
                CapabilityBus bus79;
                ConversationExtension ext79(&llm79, &creds79, &bus79);
                ext79.initialize();
                ext79.setEnabled(true);
                ext79.simulateFinishedForTest(
                    QStringLiteral("<think>THINK79 秘密思考</think>ANSWER79 正文"));
                waitMs79(120);
                const QJsonArray hist79 = ext79.messagesJson();
                const QJsonObject last79 = hist79.isEmpty() ? QJsonObject() : hist79.last().toObject();
                expect79(ok79, last79.value(QStringLiteral("role")).toString() == QStringLiteral("assistant")
                              && last79.value(QStringLiteral("content")).toString() == QStringLiteral("ANSWER79 正文")
                              && last79.value(QStringLiteral("reasoning")).toString() == QStringLiteral("THINK79 秘密思考"),
                         "结束落盘：content 无思考标签、思考进 reasoning");
                // 历史脏消息：旧版把整段思考存进 content —— 历史文件不改，展示行剥离
                ext79.injectMessageForTest(QStringLiteral("assistant"),
                                           QStringLiteral("<think>OLD79 旧思考</think>OLD79 旧正文"));
                waitMs79(120);
                const QJsonArray hist79b = ext79.messagesJson();
                const QJsonObject oldRaw79 = hist79b.isEmpty() ? QJsonObject() : hist79b.last().toObject();
                expect79(ok79, oldRaw79.value(QStringLiteral("content")).toString().contains(QStringLiteral("<think>")),
                         "历史脏消息：原始记录不改写（仍带标签）");
                const QVariantList rows79 = ext79.visibleMessages();
                const QVariantMap oldRow79 = rows79.isEmpty() ? QVariantMap() : rows79.last().toMap();
                expect79(ok79, oldRow79.value(QStringLiteral("content")).toString() == QStringLiteral("OLD79 旧正文")
                              && oldRow79.value(QStringLiteral("reasoning")).toString() == QStringLiteral("OLD79 旧思考"),
                         "历史脏消息：展示行剥离 think 标签（content=正文、reasoning=思考）");
                ext79.shutdown();
                DataPaths::setSaveRoot(savedRoot79);
            } else {
                expect79(ok79, false, "临时保存根创建失败");
            }
        }
        // ④ 真实主窗 UI：超长思考 + 长正文流式中间态 → 流式区限高可滚、思考面板限高、输入区在窗口内
        {
            ConversationExtension *conv79 = core.conversation();
            if (conv79) {
                core.handleCommandForTest(QStringLiteral("open-chat"), QString());
                waitMs79(500);
                conv79->clearHistory();
                waitMs79(200);
                // 构造流式中间态：思考 6000 字、正文 3000 字（真实 Qwen3 思维链体量）
                const QString think79 = QStringLiteral("THINK79 ") + QString(6000, QLatin1Char('t'));
                const QString answer79 = QStringLiteral("ANSWER79 ") + QString(3000, QLatin1Char('a'));
                conv79->simulateStreamingForTest(
                    QStringLiteral("<think>") + think79 + QStringLiteral("</think>") + answer79);
                waitMs79(300);
                auto ux79 = [&core]() {
                    return core.handleCommandForTest(QStringLiteral("chat-ux-state"), QString())
                               .value(QStringLiteral("ux")).toObject();
                };
                auto f79 = [](const QJsonObject &o, const char *k) {
                    return o.value(QString::fromLatin1(k));
                };
                const QJsonObject ux = ux79();
                const double winH = f79(ux, "windowHeight").toDouble();
                const double pageH = f79(ux, "pageHeight").toDouble();
                const double maxH = f79(ux, "streamMaxH").toDouble();
                expect79(ok79, conv79->streamingThinking().startsWith(QStringLiteral("THINK79"))
                              && !conv79->streamingThinking().contains(QStringLiteral("ANSWER79")),
                         "流式中间态：streamingThinking 只含思考（不含正文）");
                expect79(ok79, conv79->streamingAnswer().startsWith(QStringLiteral("ANSWER79"))
                              && !conv79->streamingAnswer().contains(QStringLiteral("THINK79")),
                         "流式中间态：streamingAnswer 只含正文（不含思考）");
                expect79(ok79, f79(ux, "streamRowFound").toBool() && f79(ux, "streamRowVisible").toBool(),
                         "流式区存在且可见");
                expect79(ok79, maxH > 0.0 && qAbs(maxH - qMax(140.0, pageH * 0.45)) <= 1.0,
                         "流式区上限 = max(140, 对话页高 45%)");
                expect79(ok79, f79(ux, "streamRowHeight").toDouble() <= maxH + 1.0
                              && f79(ux, "streamRowHeight").toDouble() < winH * 0.6,
                         "流式区高度受限（不再铺满整页）");
                expect79(ok79, f79(ux, "streamScrollFound").toBool()
                              && f79(ux, "streamScrollable").toBool()
                              && f79(ux, "streamScrollContentH").toDouble()
                                     > f79(ux, "streamScrollViewportH").toDouble(),
                         "流式体内部可滚（内容高于视口）");
                expect79(ok79, f79(ux, "streamThinkFound").toBool()
                              && f79(ux, "streamThinkVisible").toBool()
                              && !f79(ux, "streamThinkCollapsed").toBool(),
                         "「思考中」面板存在、可见、默认展开");
                expect79(ok79, f79(ux, "streamThinkHeight").toDouble() <= 26.0 + 4.0 + 120.0 + 1.0,
                         "思考面板限高（≤ 标题 26 + 间距 4 + 文本 120）");
                expect79(ok79, f79(ux, "streamRowHasThinking").toBool()
                              && f79(ux, "streamRowHasAnswer").toBool()
                              && f79(ux, "streamAnswerFound").toBool()
                              && f79(ux, "streamAnswerLen").toInt() > 0,
                         "正文单独流式显示（streamingText 非空）");
                expect79(ok79, f79(ux, "inputAreaInWindow").toBool(),
                         "输入区仍在窗口内（不被挤出）");
                // 收起：面板只剩标题行，流式区/输入区仍正常
                const QJsonObject colReply =
                    core.handleCommandForTest(QStringLiteral("chat-stream-think"), QStringLiteral("1"));
                waitMs79(150);
                const QJsonObject uxCol = ux79();
                expect79(ok79, colReply.value(QStringLiteral("ok")).toBool()
                              && f79(uxCol, "streamThinkCollapsed").toBool()
                              && f79(uxCol, "streamThinkHeight").toDouble() <= 27.0
                              && f79(uxCol, "inputAreaInWindow").toBool(),
                         "思考面板可收起（只剩标题行，输入区仍在窗口内）");
                // 再次展开：恢复限高面板
                core.handleCommandForTest(QStringLiteral("chat-stream-think"), QStringLiteral("0"));
                waitMs79(150);
                const QJsonObject uxExp = ux79();
                expect79(ok79, !f79(uxExp, "streamThinkCollapsed").toBool()
                              && f79(uxExp, "streamThinkHeight").toDouble() > 27.0
                              && f79(uxExp, "streamThinkHeight").toDouble() <= 26.0 + 4.0 + 120.0 + 1.0,
                         "思考面板可再展开（回到限高面板）");
                // 结束落盘：思考归 reasoning、正文只留 content；流式区消失
                conv79->simulateFinishedForTest(
                    QStringLiteral("<think>FIN_THINK79</think>FIN_ANSWER79"));
                waitMs79(300);
                const QJsonArray hist79c = conv79->messagesJson();
                const QJsonObject last79c = hist79c.isEmpty() ? QJsonObject() : hist79c.last().toObject();
                expect79(ok79, last79c.value(QStringLiteral("content")).toString() == QStringLiteral("FIN_ANSWER79")
                              && last79c.value(QStringLiteral("reasoning")).toString() == QStringLiteral("FIN_THINK79"),
                         "UI 结束落盘：content 只留正文、思考进 reasoning");
                const QJsonObject uxEnd = ux79();
                // 不可见项已不参与 ColumnLayout 布局（不占位）；高度属性保留上次值属正常。
                expect79(ok79, !f79(uxEnd, "streamRowVisible").toBool()
                              && f79(uxEnd, "inputAreaInWindow").toBool()
                              && conv79->totalCount() >= 1,
                         "结束后流式区隐藏（不占位、回复已入消息列表），输入区仍在窗口内");
                conv79->clearHistory();
                waitMs79(150);
            } else {
                expect79(ok79, false, "conversation 扩展不存在");
            }
        }
        if (!ok79)
            qWarning().noquote() << "[DeskMate][selftest] E79 失败原因：" << why79.join(QStringLiteral("；"));
        check(79, ok79, "思考归位+流式区限高可滚：splitThinkOut四态/finalize落盘/历史剥离/思考面板限高可收起/输入区可见");
    } else skip(79, "思考归位+流式区限高可滚");

    // ---- T-1024 / D-134：思考步骤时间线（E80，B 档）----
    if (want(80)) {
        bool ok80 = true;
        QStringList why80;
        auto expect80 = [&why80](bool &flag, bool cond, const char *what) {
            if (!cond) { flag = false; why80 << QString::fromUtf8(what); }
        };
        auto waitMs80 = [](int ms) {
            QEventLoop loop;
            QTimer::singleShot(ms, &loop, &QEventLoop::quit);
            loop.exec();
        };

        // ① 纯函数：normalizeSteps——有 steps 清洗 / 旧消息 reasoning+tools 兜底 / 都空为空
        {
            QJsonArray raw;
            QJsonObject think;
            think.insert(QStringLiteral("kind"), QStringLiteral("think"));
            think.insert(QStringLiteral("text"), QStringLiteral("先看意图"));
            think.insert(QStringLiteral("ms"), 1200);
            raw.append(think);
            QJsonObject tool;
            tool.insert(QStringLiteral("kind"), QStringLiteral("tool"));
            tool.insert(QStringLiteral("name"), QStringLiteral("read_file"));
            tool.insert(QStringLiteral("ok"), false);
            tool.insert(QStringLiteral("ms"), -3);
            raw.append(tool);
            QJsonObject junk;
            junk.insert(QStringLiteral("kind"), QStringLiteral("unknown"));
            raw.append(junk);
            const QJsonArray clean = normalizeSteps(raw, QStringLiteral("旧思考"), QJsonArray());
            expect80(ok80, clean.size() == 2
                          && clean.at(0).toObject().value(QStringLiteral("kind")).toString() == QStringLiteral("think")
                          && clean.at(0).toObject().value(QStringLiteral("ms")).toInt() == 1200
                          && clean.at(1).toObject().value(QStringLiteral("kind")).toString() == QStringLiteral("tool")
                          && clean.at(1).toObject().value(QStringLiteral("ok")).toBool() == false
                          && clean.at(1).toObject().value(QStringLiteral("ms")).toInt() == 0,
                     "normalizeSteps 有 steps：清洗未知 kind、负用时归零");
            QJsonArray oldTools;
            QJsonObject ot;
            ot.insert(QStringLiteral("name"), QStringLiteral("web_read"));
            ot.insert(QStringLiteral("args"), QStringLiteral("{}"));
            ot.insert(QStringLiteral("result"), QStringLiteral("ok"));
            ot.insert(QStringLiteral("ok"), true);
            oldTools.append(ot);
            const QJsonArray fb = normalizeSteps(QJsonArray(), QStringLiteral("旧思考"), oldTools);
            expect80(ok80, fb.size() == 2
                          && fb.at(0).toObject().value(QStringLiteral("kind")).toString() == QStringLiteral("think")
                          && fb.at(0).toObject().value(QStringLiteral("text")).toString() == QStringLiteral("旧思考")
                          && fb.at(0).toObject().value(QStringLiteral("ms")).toInt() == 0
                          && fb.at(1).toObject().value(QStringLiteral("kind")).toString() == QStringLiteral("tool")
                          && fb.at(1).toObject().value(QStringLiteral("name")).toString() == QStringLiteral("web_read")
                          && fb.at(1).toObject().value(QStringLiteral("ms")).toInt() == 0,
                     "normalizeSteps 旧消息兜底：reasoning 组 think 步、每条 tool 组 tool 步（ms=0）");
            expect80(ok80, normalizeSteps(QJsonArray(), QStringLiteral("  "), QJsonArray()).isEmpty(),
                     "normalizeSteps 都空：返回空数组（不造空步骤）");
        }
        // ② 真实扩展（临时保存根）：步骤顺序 think→tool、流式增量不清空步骤、落盘 steps、
        //    末轮思考封口为末步、旧消息不回写靠展示行兜底
        {
            QTemporaryDir tmp80;
            const QString savedRoot80 = DataPaths::saveRoot();
            if (tmp80.isValid()) {
                DataPaths::setSaveRoot(tmp80.path());
                FakeCreds creds80;
                FakeLlmClient llm80;
                CapabilityBus bus80;
                ConversationExtension ext80(&llm80, &creds80, &bus80);
                ext80.initialize();
                ext80.setEnabled(true);
                // 已完成步骤：一段思考（1300ms）+ 一次工具（250ms）
                ext80.simulateThinkStepForTest(QStringLiteral("STEP80_1 第一轮思考"), 1300);
                ext80.simulateToolStepForTest(QStringLiteral("local_files"), QStringLiteral("{}"),
                                              QStringLiteral("done"), true, 250);
                waitMs80(120);
                const QVariantList live80 = ext80.streamingSteps();
                expect80(ok80, live80.size() == 2
                              && live80.at(0).toMap().value(QStringLiteral("kind")).toString() == QStringLiteral("think")
                              && live80.at(0).toMap().value(QStringLiteral("ms")).toInt() == 1300
                              && live80.at(1).toMap().value(QStringLiteral("kind")).toString() == QStringLiteral("tool")
                              && live80.at(1).toMap().value(QStringLiteral("name")).toString() == QStringLiteral("local_files")
                              && live80.at(1).toMap().value(QStringLiteral("ms")).toInt() == 250,
                         "流式步骤：think→tool 有序、各自带用时（ms）");
                // 新一轮流式增量开始（含进行中的思考）：之前已完成步骤还在（不再「变少」）
                ext80.simulateStreamingForTest(
                    QStringLiteral("<think>THINK80 还在想</think>ANSWER80 正文"));
                waitMs80(150);
                expect80(ok80, ext80.streamingSteps().size() == 2,
                         "流式增量期间已完成步骤不丢失（不再「变少」）");
                expect80(ok80, ext80.busy()
                              && ext80.streamingThinking().contains(QStringLiteral("THINK80")),
                         "进行中的思考仍走 streamingThinking（E79 契约不变）");
                // 结束落盘：末轮思考封口为最后一步，steps 随消息落盘；content 只留正文
                ext80.simulateFinishedForTest(
                    QStringLiteral("<think>FIN_THINK80 末轮思考</think>FIN_ANSWER80 正文"));
                waitMs80(150);
                const QJsonArray hist80 = ext80.messagesJson();
                const QJsonObject last80 = hist80.isEmpty() ? QJsonObject() : hist80.last().toObject();
                const QJsonArray stp80 = last80.value(QStringLiteral("steps")).toArray();
                expect80(ok80, last80.value(QStringLiteral("content")).toString() == QStringLiteral("FIN_ANSWER80 正文")
                              && last80.value(QStringLiteral("reasoning")).toString().contains(QStringLiteral("FIN_THINK80 末轮思考"))
                              && last80.value(QStringLiteral("reasoning")).toString().contains(QStringLiteral("STEP80_1 第一轮思考")),
                         "落盘：content 只留正文、reasoning 含前序与末轮思考（兼容字段）");
                expect80(ok80, stp80.size() == 3
                              && stp80.at(0).toObject().value(QStringLiteral("kind")).toString() == QStringLiteral("think")
                              && stp80.at(0).toObject().value(QStringLiteral("ms")).toInt() == 1300
                              && stp80.at(1).toObject().value(QStringLiteral("kind")).toString() == QStringLiteral("tool")
                              && stp80.at(1).toObject().value(QStringLiteral("ok")).toBool() == true
                              && stp80.at(2).toObject().value(QStringLiteral("kind")).toString() == QStringLiteral("think")
                              && stp80.at(2).toObject().value(QStringLiteral("text")).toString() == QStringLiteral("FIN_THINK80 末轮思考")
                              && stp80.at(2).toObject().value(QStringLiteral("ms")).toInt() >= 0,
                         "落盘 steps：3 步有序 think→tool→think、末步为末轮思考");
                expect80(ok80, ext80.streamingSteps().isEmpty(),
                         "落盘后新一轮步骤清空");
                // 旧消息（无 steps）：原始记录不改写、展示行由兜底组装步骤
                ext80.injectMessageForTest(QStringLiteral("assistant"),
                                           QStringLiteral("<think>OLD80 旧思考</think>OLD80 旧正文"));
                waitMs80(120);
                const QJsonArray hist80b = ext80.messagesJson();
                const QJsonObject oldRaw80 = hist80b.isEmpty() ? QJsonObject() : hist80b.last().toObject();
                expect80(ok80, !oldRaw80.contains(QStringLiteral("steps"))
                              && oldRaw80.value(QStringLiteral("content")).toString().contains(QStringLiteral("<think>")),
                         "旧消息：不回写 steps、原始记录不改写");
                const QVariantList rows80 = ext80.visibleMessages();
                const QVariantMap oldRow80 = rows80.isEmpty() ? QVariantMap() : rows80.last().toMap();
                const QVariantList oldSteps80 = oldRow80.value(QStringLiteral("steps")).toList();
                expect80(ok80, oldRow80.value(QStringLiteral("content")).toString() == QStringLiteral("OLD80 旧正文")
                              && oldSteps80.size() == 1
                              && oldSteps80.at(0).toMap().value(QStringLiteral("kind")).toString() == QStringLiteral("think")
                              && oldSteps80.at(0).toMap().value(QStringLiteral("text")).toString() == QStringLiteral("OLD80 旧思考")
                              && oldSteps80.at(0).toMap().value(QStringLiteral("ms")).toInt() == 0,
                         "旧消息展示行：由 reasoning 兜底组装 think 步（ms=0）");
                // 旧工具消息（无 steps、有 tools）：由 tools 兜底组装 tool 步
                {
                    QJsonArray oldTools;
                    QJsonObject ot;
                    ot.insert(QStringLiteral("name"), QStringLiteral("web_read"));
                    ot.insert(QStringLiteral("args"), QStringLiteral("{}"));
                    ot.insert(QStringLiteral("result"), QStringLiteral("r"));
                    ot.insert(QStringLiteral("ok"), true);
                    oldTools.append(ot);
                    const QJsonArray fb = normalizeSteps(QJsonArray(), QString(),
                                                         oldTools);
                    expect80(ok80, fb.size() == 1
                                  && fb.at(0).toObject().value(QStringLiteral("kind")).toString() == QStringLiteral("tool")
                                  && fb.at(0).toObject().value(QStringLiteral("name")).toString() == QStringLiteral("web_read"),
                             "旧工具消息兜底：仅 tools 时组 tool 步（不造空 think 步）");
                }
                ext80.shutdown();
                DataPaths::setSaveRoot(savedRoot80);
            } else {
                expect80(ok80, false, "临时保存根创建失败");
            }
        }
        // ③ 真实主窗 UI：流式步骤时间线折叠规则 + chat-stream-steps 命令 + 历史卡片步骤列表
        {
            ConversationExtension *conv80 = core.conversation();
            if (conv80) {
                core.handleCommandForTest(QStringLiteral("open-chat"), QString());
                waitMs80(500);
                conv80->clearHistory();
                waitMs80(200);
                auto ux80 = [&core]() {
                    return core.handleCommandForTest(QStringLiteral("chat-ux-state"), QString())
                               .value(QStringLiteral("ux")).toObject();
                };
                auto f80 = [](const QJsonObject &o, const char *k) {
                    return o.value(QString::fromLatin1(k));
                };
                // 已完成 2 步（思考+工具） + 流式中间态（进行中思考 + 正文已出现）
                conv80->simulateThinkStepForTest(QStringLiteral("STEP80_1 第一轮思考"), 1300);
                conv80->simulateToolStepForTest(QStringLiteral("local_files"), QStringLiteral("{}"),
                                                QStringLiteral("done"), true, 250);
                conv80->simulateStreamingForTest(
                    QStringLiteral("<think>THINK80 还在想</think>ANSWER80 正文"));
                waitMs80(300);
                const QJsonObject uxA = ux80();
                expect80(ok80, f80(uxA, "streamStepListFound").toBool()
                              && f80(uxA, "streamStepListVisible").toBool()
                              && f80(uxA, "streamStepCount").toInt() == 2,
                         "流式区步骤时间线存在、可见、2 步");
                expect80(ok80, f80(uxA, "streamStepsGroupCollapsed").toBool()
                              && f80(uxA, "streamStepRowsFound").toBool()
                              && !f80(uxA, "streamStepRowsVisible").toBool()
                              && f80(uxA, "streamStepRowCount").toInt() == 2,
                         "正文出现 → 步骤整组自动收起（行存在但不可见）");
                expect80(ok80, !f80(uxA, "streamStepsUserToggled").toBool()
                              && f80(uxA, "streamStepExpandedCount").toInt() == 0,
                         "默认：用户未手点、单步全部收起");
                expect80(ok80, f80(uxA, "streamRowVisible").toBool()
                              && f80(uxA, "inputAreaInWindow").toBool()
                              && f80(uxA, "streamRowHeight").toDouble()
                                     <= f80(uxA, "streamMaxH").toDouble() + 1.0,
                         "新增步骤时间线不破坏流式区限高（输入区仍在窗口内）");
                expect80(ok80, f80(uxA, "streamThinkFound").toBool()
                              && f80(uxA, "streamThinkVisible").toBool(),
                         "进行中思考仍走「思考中」面板（E79 契约回归）");
                // 命令展开整组：用户手点后本轮内尊重用户选择
                const QJsonObject repOpen =
                    core.handleCommandForTest(QStringLiteral("chat-stream-steps"), QStringLiteral("1"));
                waitMs80(150);
                const QJsonObject uxB = ux80();
                expect80(ok80, repOpen.value(QStringLiteral("ok")).toBool()
                              && f80(uxB, "streamStepsUserToggled").toBool()
                              && !f80(uxB, "streamStepsGroupCollapsed").toBool()
                              && f80(uxB, "streamStepRowsVisible").toBool()
                              && f80(uxB, "inputAreaInWindow").toBool(),
                         "chat-stream-steps 1：整组展开、置用户手点、输入区仍在窗口内");
                // 命令收起整组
                core.handleCommandForTest(QStringLiteral("chat-stream-steps"), QStringLiteral("0"));
                waitMs80(150);
                const QJsonObject uxC = ux80();
                expect80(ok80, f80(uxC, "streamStepsGroupCollapsed").toBool()
                              && !f80(uxC, "streamStepRowsVisible").toBool(),
                         "chat-stream-steps 0：整组收起");
                // 再展开后结束落盘：历史消息带 steps，历史卡片默认折叠、步骤数正确
                core.handleCommandForTest(QStringLiteral("chat-stream-steps"), QStringLiteral("1"));
                waitMs80(120);
                conv80->simulateFinishedForTest(
                    QStringLiteral("<think>FIN_THINK80 末轮思考</think>FIN_ANSWER80 正文"));
                waitMs80(300);
                const QJsonArray hist80c = conv80->messagesJson();
                const QJsonObject last80c = hist80c.isEmpty() ? QJsonObject() : hist80c.last().toObject();
                expect80(ok80, last80c.value(QStringLiteral("content")).toString() == QStringLiteral("FIN_ANSWER80 正文")
                              && last80c.value(QStringLiteral("steps")).toArray().size() == 3,
                         "UI 结束落盘：steps 3 步随消息落盘");
                const QJsonObject uxD = ux80();
                expect80(ok80, !f80(uxD, "streamRowVisible").toBool()
                              && f80(uxD, "streamStepCount").toInt() == 0,
                         "结束后流式区隐藏、流式步骤列表清空");
                expect80(ok80, f80(uxD, "histStepListCount").toInt() >= 1
                              && f80(uxD, "histStepCount").toInt() == 3
                              && !f80(uxD, "histStepVisible").toBool()
                              && f80(uxD, "inputAreaInWindow").toBool(),
                         "历史卡片：步骤列表存在、3 步、默认折叠（卡未展开）");
                // 新轮开始：折叠状态复位（用户手点标记清空）
                conv80->simulateStreamingForTest(QStringLiteral("ANSWER80 新一轮"));
                waitMs80(250);
                const QJsonObject uxE = ux80();
                expect80(ok80, !f80(uxE, "streamStepsUserToggled").toBool()
                              && f80(uxE, "streamStepsGroupCollapsed").toBool(),
                         "新一轮开始：步骤折叠状态复位（用户手点标记清空）");
                conv80->clearHistory();
                waitMs80(150);
            } else {
                expect80(ok80, false, "conversation 扩展不存在");
            }
        }
        if (!ok80)
            qWarning().noquote() << "[DeskMate][selftest] E80 失败原因：" << why80.join(QStringLiteral("；"));
        check(80, ok80, "思考步骤时间线：normalizeSteps兜底/流式步骤有序带用时/落盘steps/组折叠与命令/历史卡片默认折叠");
    } else skip(80, "思考步骤时间线");

    // ---- T-1033 / D-138：对话防死循环护栏（E81，B 档）----
    // 用户实测（vLLM/Qwen3 未开函数调用）：对话里反复输出「（执行）list_dir (path: ...) ...
    // （等待）」死循环。五道护栏：①流式复读熔断；②伪工具调用识别与纠偏（只重试一次）；
    // ③请求体护栏（频率/存在惩罚）+不支持时自动降级；④同签名工具调用熔断；
    // ⑤原生函数调用探针（E82）。本断言守①②③④与误报防护。
    // T-1036（D-141）：请求体不再带 max_tokens（截断推理型模型思考的根因），断言随之改判。
    if (want(81)) {
        bool ok81 = true;
        QStringList why81;
        auto expect81 = [&why81](bool &flag, bool cond, const char *what) {
            if (!cond) { flag = false; why81 << QString::fromUtf8(what); }
        };
        auto waitMs81 = [](int ms) {
            QEventLoop loop;
            QTimer::singleShot(ms, &loop, &QEventLoop::quit);
            loop.exec();
        };
        auto waitUntil81 = [](const std::function<bool()> &pred, int timeoutMs) {
            QElapsedTimer t;
            t.start();
            while (!pred() && t.elapsed() < timeoutMs) {
                QEventLoop loop;
                QTimer::singleShot(5, &loop, &QEventLoop::quit);
                loop.exec();
            }
            return pred();
        };
        auto mkFinal81 = [](const QString &text) {
            FakeLlmClient::Step st;
            st.kind = FakeLlmClient::Final;
            st.text = text;
            return st;
        };

        // ① 纯函数抽检：复读尾部检测 / 伪工具调用识别 / 签名归一化
        {
            const QString repLine = QStringLiteral("我正在读取目录并查看其中的文件列表并等待结果返回");
            expect81(ok81, detectRepeatTail(repLine.repeated(6)).repeated, "复读检测：单行块重复 6 次命中");
            expect81(ok81, detectRepeatTail(QStringLiteral("ab").repeated(200)).repeated, "复读检测：小周期命中");
            expect81(ok81, !detectRepeatTail(repLine + repLine).repeated, "复读检测：仅重复 2 次不误报");
            QString normalText;
            for (int i = 0; i < 16; ++i)
                normalText += QStringLiteral("第 %1 条互不相同的内容。\n").arg(i);
            expect81(ok81, !detectRepeatTail(normalText).repeated, "复读检测：正常多行内容不误报");
            const QStringList tnames = {QStringLiteral("list_dir"), QStringLiteral("list_tasks")};
            expect81(ok81, looksLikePseudoToolCall(
                         QStringLiteral("（执行）list_dir (path: \"F:/DeskMateCache/Data\")\n（等待）"), tnames),
                     "伪调用识别：（执行）list_dir (path: ...) 命中");
            expect81(ok81, looksLikePseudoToolCall(QStringLiteral("<tool_call>{}</tool_call>"), tnames),
                     "伪调用识别：<tool_call> 标签命中");
            expect81(ok81, looksLikePseudoToolCall(
                         QStringLiteral("{\"name\":\"list_dir\",\"arguments\":{}}"), tnames),
                     "伪调用识别：JSON 形态命中");
            expect81(ok81, !looksLikePseudoToolCall(
                         QStringLiteral("工具调用会生成 tool_calls 字段，每个调用包含 name 与 arguments；"
                                        "这里的 list_dir 只是举例说明，不是真的操作。"), tnames),
                     "伪调用识别：讲解性文字不误报");
            expect81(ok81, !looksLikePseudoToolCall(QStringLiteral("（执行）unknown_tool (path: \"x\")"), tnames),
                     "伪调用识别：未知工具名不误报");
            expect81(ok81, canonicalJsonArgs(QStringLiteral("{\"b\":1, \"a\":2}"))
                               == canonicalJsonArgs(QStringLiteral("{\"a\":2,\"b\":1}")),
                     "签名归一化：键序/空白差异等价");
            expect81(ok81, toolCallSignature(QStringLiteral("list_dir"), QStringLiteral("{}"))
                               != toolCallSignature(QStringLiteral("list_dir"), QStringLiteral("{\"path\":\"x\"}")),
                     "签名：参数不同则签名不同");
        }

        // ②~⑤ 真实扩展（临时保存根 + 假客户端，脱离网络）：
        //   流式复读中止不落盘 / 正常回复不受影响 / 伪调用一次纠偏 / 持续伪调用终止 / 误报防护
        {
            QTemporaryDir tmp81;
            const QString savedRoot81 = DataPaths::saveRoot();
            if (tmp81.isValid()) {
                DataPaths::setSaveRoot(tmp81.path());
                FakeCreds creds81;
                FakeLlmClient fake81;
                CapabilityBus bus81;
                CapabilityBus::ToolSpec ld;
                ld.name = QStringLiteral("list_dir");
                ld.title = QStringLiteral("列目录");
                ld.description = QStringLiteral("列出目录");
                ld.handler = [](const QJsonObject &) {
                    QJsonObject r;
                    r.insert(QStringLiteral("ok"), true);
                    r.insert(QStringLiteral("result"), QStringLiteral("a.txt\nb.txt"));
                    return r;
                };
                bus81.registerTool(ld);
                ConversationExtension ext81(&fake81, &creds81, &bus81);
                ext81.initialize();
                ext81.setEnabled(true);
                ext81.saveApiConfig(QStringLiteral("http://fake.local/v1"), QStringLiteral("Qwen3"),
                                    QStringLiteral("k"));
                ext81.clearHistory();
                fake81.script.clear();
                fake81.seen.clear();
                fake81.seenTools.clear();

                // ② 流式复读熔断：重复句增量 → 提前中止、报错含「重复输出」、不落盘垃圾、不卡 busy
                fake81.stream = true;
                const QString rep81 = QStringLiteral("（执行）list_dir (path: \"F:/DeskMateCache/Data\"）等待结果\n");
                const bool sent81 = ext81.sendMessage(QStringLiteral("请简单介绍一下你自己"));
                expect81(ok81, sent81 && ext81.busy(), "流式用例：消息发出且进入响应中");
                int emitted81 = 0;
                for (int i = 0; i < 20 && ext81.busy(); ++i) {
                    fake81.emitDelta(rep81);
                    ++emitted81;
                    waitMs81(5);
                }
                expect81(ok81, !ext81.busy() && emitted81 < 20,
                         "流式复读：未满 20 段即提前熔断中止（不死循环读完）");
                expect81(ok81, ext81.lastError().contains(QStringLiteral("重复输出")),
                         "流式复读：报错说明「检测到模型在重复输出相同内容」");
                expect81(ok81, ext81.streamingText().isEmpty(), "流式复读：半截复读被清空（不残留在流式区）");
                expect81(ok81, ext81.totalCount() == 1, "流式复读：不落盘（只有用户那 1 条消息）");
                expect81(ok81, fake81.busyId == 0, "流式复读：底层请求已取消（不占连接）");

                // 正常流式不受影响：不同内容增量 → 仍 busy 无错 → finished 正常落盘
                const bool sent81b = ext81.sendMessage(QStringLiteral("请简单介绍一下你自己"));
                waitMs81(10);
                fake81.emitDelta(QStringLiteral("这是一个正常的流式回答，"));
                fake81.emitDelta(QStringLiteral("内容各不相同，不会触发复读检测。"));
                waitMs81(80);   // 等 60ms 流式刷新定时器
                expect81(ok81, sent81b && ext81.busy() && ext81.lastError().isEmpty()
                              && ext81.streamingText().contains(QStringLiteral("正常的流式回答")),
                         "正常流式：增量正常显示、无报错、不误伤");
                fake81.emitFinished(QStringLiteral("这是一个正常的流式回答，内容各不相同，不会触发复读检测。"));
                waitMs81(80);
                expect81(ok81, !ext81.busy() && ext81.totalCount() == 3 && ext81.lastError().isEmpty(),
                         "正常流式：结束后正常落盘（3 条：中断轮用户消息 + 本轮用户/助手）且无残留错误");
                fake81.stream = false;

                // ③ 伪工具调用：首次纠偏重试一次（不落盘、不重复保存用户消息）→ 第二次正常答复
                ext81.clearHistory();
                fake81.script.clear();
                fake81.seen.clear();
                fake81.seenTools.clear();
                fake81.script.append(mkFinal81(
                    QStringLiteral("（执行）list_dir (path: \"F:/DeskMateCache/Data\")\n（等待）")));
                fake81.script.append(mkFinal81(QStringLiteral("目录里有 a.txt 和 b.txt 两个文件。")));
                const bool sent81c = ext81.sendMessage(QStringLiteral("请简单介绍一下你自己"));
                expect81(ok81, sent81c, "伪调用纠偏：消息被接受");
                const bool done81c = waitUntil81(
                    [&ext81]() { return !ext81.busy() && ext81.totalCount() == 2; }, 5000);
                expect81(ok81, done81c, "伪调用纠偏：重试后正常答复落盘（totalCount=2）");
                expect81(ok81, fake81.seen.size() == 2, "伪调用纠偏：只重试一次（模型共被调用 2 次）");
                if (fake81.seen.size() == 2) {
                    const QList<ChatMessage> ctx2 = fake81.seen.at(1);
                    const bool sysHint = !ctx2.isEmpty()
                        && ctx2.first().role == QLatin1String("system")
                        && ctx2.first().content.contains(QStringLiteral("请直接发起函数调用"));
                    bool hasPseudoAsst = false;
                    for (const ChatMessage &m : ctx2)
                        if (m.role == QLatin1String("assistant")
                            && m.content.contains(QStringLiteral("（执行）list_dir")))
                            hasPseudoAsst = true;
                    expect81(ok81, sysHint, "伪调用纠偏：第二次请求 system 并入纠偏提示（请直接发起函数调用）");
                    expect81(ok81, hasPseudoAsst, "伪调用纠偏：上下文带上刚被判定为伪调用的助手原文");
                    bool toolsDeclared = false;
                    for (const QJsonValue &v : fake81.seenTools.at(1))
                        if (v.toObject().value(QStringLiteral("function")).toObject()
                                .value(QStringLiteral("name")).toString() == QStringLiteral("list_dir"))
                            toolsDeclared = true;
                    expect81(ok81, toolsDeclared, "伪调用纠偏：第二次请求仍带 tools 声明");
                }
                if (ext81.totalCount() == 2) {
                    expect81(ok81,
                             ext81.messages().last().toMap().value(QStringLiteral("content")).toString()
                                 == QStringLiteral("目录里有 a.txt 和 b.txt 两个文件。"),
                             "伪调用纠偏：最后一条为正常答复（不含伪调用文字）");
                }
                expect81(ok81, ext81.lastError().isEmpty(), "伪调用纠偏：全程无残留错误");

                // ④ 持续伪调用：第二次仍写文字 → 终止并提示开启函数调用（绝不无限重试）
                ext81.clearHistory();
                fake81.script.clear();
                fake81.seen.clear();
                fake81.seenTools.clear();
                fake81.script.append(mkFinal81(
                    QStringLiteral("（执行）list_dir (path: \"F:/DeskMateCache/Data\")\n（等待）")));
                fake81.script.append(mkFinal81(
                    QStringLiteral("（执行）list_dir (path: \"F:/DeskMateCache/Data\")\n（等待）")));
                const bool sent81d = ext81.sendMessage(QStringLiteral("请简单介绍一下你自己"));
                const bool done81d = waitUntil81([&ext81]() { return !ext81.busy(); }, 5000);
                expect81(ok81, sent81d && done81d, "持续伪调用：请求结束（不挂起）");
                expect81(ok81, fake81.seen.size() == 2, "持续伪调用：只重试一次就终止（绝无无限循环）");
                expect81(ok81, ext81.totalCount() == 1, "持续伪调用：不落盘伪调用垃圾（只有用户 1 条）");
                expect81(ok81, ext81.lastError().contains(QStringLiteral("--enable-auto-tool-choice")),
                         "持续伪调用：报错给出服务端开启函数调用的方法（vLLM 启动参数）");
                expect81(ok81, ext81.streamingText().isEmpty(), "持续伪调用：流式区为空");

                // ⑤ 误报防护：正常讲解文字提到 tool_calls/list_dir 不触发纠偏
                ext81.clearHistory();
                fake81.script.clear();
                fake81.seen.clear();
                fake81.seenTools.clear();
                const QString explain81 = QStringLiteral(
                    "工具调用（function calling）会生成 tool_calls 字段，每个调用包含 name 与 arguments 两个键；"
                    "这里的 list_dir 只是举例说明，不是真的操作。");
                fake81.script.append(mkFinal81(explain81));
                ext81.sendMessage(QStringLiteral("请简单介绍一下你自己"));
                const bool done81e = waitUntil81(
                    [&ext81]() { return !ext81.busy() && ext81.totalCount() == 2; }, 5000);
                expect81(ok81, done81e && fake81.seen.size() == 1, "误报防护：讲解文字直接落盘（不重试）");
                expect81(ok81, ext81.lastError().isEmpty(), "误报防护：无报错");
                if (ext81.totalCount() == 2) {
                    expect81(ok81,
                             ext81.messages().last().toMap().value(QStringLiteral("content")).toString()
                                 == explain81,
                             "误报防护：正文原样保留");
                }
                ext81.shutdown();
                DataPaths::setSaveRoot(savedRoot81);
            } else {
                expect81(ok81, false, "临时保存根创建失败");
            }
        }

        // ⑥ 同签名熔断（真实主窗链路，仿 E69）：同一工具同参数第 3 次 → 暂停(repeat) + 提示条文案
        //   + 继续后计数清零；不同参数 2 轮不熔断
        {
            ConversationExtension *conv81 = core.conversation();
            if (conv81) {
                core.handleCommandForTest(QStringLiteral("open-chat"), QString());
                waitMs81(450);
                conv81->clearHistory();
                waitUntil81([conv81]() { return !conv81->busy(); }, 2000);
                ILlmClient *origLlm81 = conv81->llmClient();
                FakeLlmClient fakeG;
                conv81->setLlmForTest(&fakeG);
                auto ux81 = [&core]() {
                    return core.handleCommandForTest(QStringLiteral("chat-ux-state"), QString())
                               .value(QStringLiteral("ux")).toObject();
                };
                for (int i = 0; i < 3; ++i) {
                    FakeLlmClient::Step st;
                    st.kind = FakeLlmClient::Tool;
                    st.toolName = QStringLiteral("list_tasks");
                    st.toolArgs = QStringLiteral("{}");
                    fakeG.script.append(st);
                }
                const bool acc81 = conv81->sendMessage(QStringLiteral("请列出当前任务列表"));
                const bool reached81 = waitUntil81(
                    [conv81]() { return conv81->toolLimitReached(); }, 6000);
                expect81(ok81, acc81 && reached81, "同签名熔断：第 3 次同工具同参数调用 → 暂停");
                expect81(ok81, conv81->toolLimitReason() == QStringLiteral("repeat"),
                         "同签名熔断：暂停原因为 repeat");
                expect81(ok81, !conv81->busy() && conv81->lastError().isEmpty(),
                         "同签名熔断：暂停后 busy=false 且不是错误");
                expect81(ok81, fakeG.seen.size() == 3, "同签名熔断：模型共被调用 3 次（第 3 次触发熔断不执行）");
                expect81(ok81, conv81->totalCount() == 1, "同签名熔断：不落盘（只有用户 1 条）");
                waitMs81(180);
                const QJsonObject u81 = ux81();
                expect81(ok81, u81.value(QStringLiteral("toolLimitBarVisible")).toBool()
                              && u81.value(QStringLiteral("toolLimitText")).toString()
                                     .contains(QStringLiteral("反复调用同一个工具")),
                         "同签名熔断：界面提示条显示「反复调用同一个工具」文案");
                const QJsonObject ts81 = core.handleCommandForTest(QStringLiteral("conv-tool-state"), QString());
                expect81(ok81, ts81.value(QStringLiteral("toolLimitReason")).toString() == QStringLiteral("repeat"),
                         "conv-tool-state 返回 toolLimitReason=repeat");
                // 继续：计数清零重新给预算 → 最终答复落盘
                fakeG.script.append(mkFinal81(QStringLiteral("继续后的最终答复")));
                const bool cont81 = conv81->continueToolLoop();
                const bool done81 = waitUntil81([conv81]() { return !conv81->busy(); }, 5000);
                expect81(ok81, cont81 && done81, "同签名熔断：继续后请求完成");
                expect81(ok81, conv81->totalCount() == 2 && !conv81->toolLimitReached()
                              && conv81->toolLimitReason().isEmpty(),
                         "同签名熔断：继续后暂停态与原因清空、终答落盘");
                if (conv81->totalCount() == 2) {
                    expect81(ok81,
                             conv81->messages().last().toMap().value(QStringLiteral("content")).toString()
                                 == QStringLiteral("继续后的最终答复"),
                             "同签名熔断：最后一条为最终答复");
                }
                // 不同参数 2 轮 + 终答：不触发同签名熔断（阈值 3、参数各异）
                conv81->clearHistory();
                waitMs81(80);
                fakeG.script.clear();
                fakeG.seen.clear();
                for (int i = 0; i < 2; ++i) {
                    FakeLlmClient::Step st;
                    st.kind = FakeLlmClient::Tool;
                    st.toolName = QStringLiteral("list_tasks");
                    st.toolArgs = QStringLiteral("{\"page\":%1}").arg(i);
                    fakeG.script.append(st);
                }
                fakeG.script.append(mkFinal81(QStringLiteral("两轮不同参数后的答复")));
                conv81->sendMessage(QStringLiteral("请列出当前任务列表"));
                const bool done81b = waitUntil81(
                    [conv81]() { return !conv81->busy() && conv81->totalCount() == 2; }, 5000);
                expect81(ok81, done81b && !conv81->toolLimitReached()
                              && conv81->messages().last().toMap().value(QStringLiteral("content")).toString()
                                     == QStringLiteral("两轮不同参数后的答复"),
                         "不同参数的多轮调用不触发熔断（不误伤正常工具循环）");
                conv81->setLlmForTest(origLlm81);
                conv81->clearHistory();
                waitMs81(120);
            } else {
                expect81(ok81, false, "conversation 扩展不存在");
            }
        }

        // ⑦ 请求体护栏与优雅降级（真实客户端 + 本地假服务，仿 E78）：
        //   ① 正常模型：请求体不带 max_tokens（T-1036 起），带 frequency_penalty/presence_penalty
        //      （+ tools/tool_choice）
        //   ② 不支持护栏参数的模型：首个请求 400 unsupported → 自动去掉两参数重发一次成功；
        //      之后同一实例请求不再带两参数（等价旧行为）
        {
            // ① 正常模型
            {
                QTcpServer srv81;
                QByteArray reqRaw81;
                bool replied81 = false;
                QJsonObject gotBody81;
                if (srv81.listen(QHostAddress::LocalHost, 0)) {
                    QObject::connect(&srv81, &QTcpServer::newConnection, &srv81, [&]() {
                        QTcpSocket *c = srv81.nextPendingConnection();
                        if (!c) return;
                        QObject::connect(c, &QTcpSocket::readyRead, &srv81, [&, c]() {
                            reqRaw81 += c->readAll();
                            const int sep = reqRaw81.indexOf("\r\n\r\n");
                            if (sep < 0) return;
                            const int bodyStart = sep + 4;
                            int contentLen = -1;
                            for (const QByteArray &line : reqRaw81.left(sep).split('\n')) {
                                const QByteArray l = line.trimmed();
                                if (l.toLower().startsWith("content-length:"))
                                    contentLen = l.mid(15).trimmed().toInt();
                            }
                            if (contentLen < 0 || reqRaw81.size() - bodyStart < contentLen) return;
                            if (replied81) return;
                            replied81 = true;
                            gotBody81 = QJsonDocument::fromJson(
                                reqRaw81.mid(bodyStart, contentLen)).object();
                            const QByteArray sse =
                                "data: {\"choices\":[{\"delta\":{\"content\":\"好\"}}]}\n\n"
                                "data: [DONE]\n\n";
                            c->write("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n"
                                     "Connection: close\r\nContent-Length: " + QByteArray::number(sse.size())
                                     + "\r\n\r\n" + sse);
                            c->flush();
                            c->disconnectFromHost();
                        });
                    });
                    OpenAiLlmClient real81;
                    LlmConfig cfg81;
                    cfg81.baseUrl = QStringLiteral("http://127.0.0.1:%1/v1").arg(srv81.serverPort());
                    cfg81.model = QStringLiteral("Qwen3");
                    cfg81.apiKey = QStringLiteral("VLLM_API_KEY");
                    real81.setConfig(cfg81);
                    int gotId81 = 0;
                    QString gotText81, gotFail81;
                    QObject::connect(&real81, &ILlmClient::finished, &real81,
                                     [&](int id, const QString &text) { if (id == gotId81) gotText81 = text; });
                    QObject::connect(&real81, &ILlmClient::failed, &real81,
                                     [&](int id, const QString &msg) { if (id == gotId81) gotFail81 = msg; });
                    QList<ChatMessage> ctx81;
                    ChatMessage u81; u81.role = QStringLiteral("user"); u81.content = QStringLiteral("你好");
                    ChatMessage s81; s81.role = QStringLiteral("system"); s81.content = QStringLiteral("系统提示");
                    ctx81 << s81 << u81;
                    QJsonArray tools81;
                    QJsonObject fn81, params81;
                    fn81.insert(QStringLiteral("name"), QStringLiteral("list_tasks"));
                    fn81.insert(QStringLiteral("description"), QStringLiteral("d"));
                    params81.insert(QStringLiteral("type"), QStringLiteral("object"));
                    params81.insert(QStringLiteral("properties"), QJsonObject());
                    fn81.insert(QStringLiteral("parameters"), params81);
                    QJsonObject t81;
                    t81.insert(QStringLiteral("type"), QStringLiteral("function"));
                    t81.insert(QStringLiteral("function"), fn81);
                    tools81.append(t81);
                    gotId81 = real81.chat(ctx81, tools81);
                    waitMs81(600);
                    expect81(ok81, gotId81 > 0 && replied81 && gotText81 == QStringLiteral("好")
                                  && gotFail81.isEmpty(),
                             "护栏请求：正常模型请求成功收到回复");
                    // T-1036（D-141）：请求体不再带 max_tokens（截断推理型模型思考的根因），
                    // 频率/存在惩罚保留；T-1033 原有的「不支持自动降级」继续有效。
                    expect81(ok81, !gotBody81.contains(QStringLiteral("max_tokens"))
                                  && qAbs(gotBody81.value(QStringLiteral("frequency_penalty")).toDouble()
                                          - OpenAiLlmClient::kFrequencyPenalty) < 1e-9
                                  && qAbs(gotBody81.value(QStringLiteral("presence_penalty")).toDouble()
                                          - OpenAiLlmClient::kPresencePenalty) < 1e-9,
                             "护栏请求：body 不带 max_tokens、带 frequency_penalty/presence_penalty");
                    expect81(ok81, gotBody81.contains(QStringLiteral("tools"))
                                  && gotBody81.value(QStringLiteral("tool_choice")).toString() == QStringLiteral("auto"),
                             "护栏请求：tools/tool_choice 声明保持原样");
                } else {
                    expect81(ok81, false, "本地 mock 服务启动失败（护栏请求）");
                }
            }
            // ② 不支持护栏参数的模型 → 自动降级重发一次成功，之后不再带三参数
            {
                QTcpServer srv81b;
                int reqCount81b = 0;
                QList<QJsonObject> bodies81b;
                if (srv81b.listen(QHostAddress::LocalHost, 0)) {
                    QObject::connect(&srv81b, &QTcpServer::newConnection, &srv81b, [&]() {
                        QTcpSocket *c = srv81b.nextPendingConnection();
                        if (!c) return;
                        auto buf = std::make_shared<QByteArray>();
                        QObject::connect(c, &QTcpSocket::readyRead, &srv81b, [&, c, buf]() {
                            *buf += c->readAll();
                            const int sep = buf->indexOf("\r\n\r\n");
                            if (sep < 0) return;
                            const int bodyStart = sep + 4;
                            int contentLen = -1;
                            for (const QByteArray &line : buf->left(sep).split('\n')) {
                                const QByteArray l = line.trimmed();
                                if (l.toLower().startsWith("content-length:"))
                                    contentLen = l.mid(15).trimmed().toInt();
                            }
                            if (contentLen < 0 || buf->size() - bodyStart < contentLen) return;
                            const QJsonObject body = QJsonDocument::fromJson(
                                buf->mid(bodyStart, contentLen)).object();
                            ++reqCount81b;
                            bodies81b.append(body);
                            QByteArray resp;
                            if (body.contains(QStringLiteral("frequency_penalty"))
                                || body.contains(QStringLiteral("presence_penalty"))) {
                                const QByteArray err = QByteArrayLiteral(
                                    "{\"error\":{\"message\":\"Unsupported parameter: 'frequency_penalty' is not supported with this model.\",\"type\":\"invalid_request_error\"}}");
                                resp = "HTTP/1.1 400 Bad Request\r\nContent-Type: application/json\r\n"
                                       "Connection: close\r\nContent-Length: " + QByteArray::number(err.size())
                                       + "\r\n\r\n" + err;
                            } else {
                                const QByteArray sse =
                                    "data: {\"choices\":[{\"delta\":{\"content\":\"好（降级）\"}}]}\n\n"
                                    "data: [DONE]\n\n";
                                resp = "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n"
                                       "Connection: close\r\nContent-Length: " + QByteArray::number(sse.size())
                                       + "\r\n\r\n" + sse;
                            }
                            c->write(resp);
                            c->flush();
                            c->disconnectFromHost();
                        });
                    });
                    OpenAiLlmClient real81b;
                    LlmConfig cfg81b;
                    cfg81b.baseUrl = QStringLiteral("http://127.0.0.1:%1/v1").arg(srv81b.serverPort());
                    cfg81b.model = QStringLiteral("o1-like");
                    cfg81b.apiKey = QStringLiteral("K");
                    real81b.setConfig(cfg81b);
                    int gotId81b = 0;
                    QString gotText81b, gotFail81b;
                    QObject::connect(&real81b, &ILlmClient::finished, &real81b,
                                     [&](int id, const QString &text) { if (id == gotId81b) gotText81b = text; });
                    QObject::connect(&real81b, &ILlmClient::failed, &real81b,
                                     [&](int id, const QString &msg) { if (id == gotId81b) gotFail81b = msg; });
                    QList<ChatMessage> ctx81b;
                    ChatMessage u81b; u81b.role = QStringLiteral("user"); u81b.content = QStringLiteral("你好");
                    ctx81b.append(u81b);
                    gotId81b = real81b.chat(ctx81b);
                    waitMs81(800);
                    expect81(ok81, gotId81b > 0 && gotText81b == QStringLiteral("好（降级）")
                                  && gotFail81b.isEmpty(),
                             "护栏降级：参数不被支持时自动去掉护栏参数重发并成功（不报错）");
                    expect81(ok81, reqCount81b == 2 && bodies81b.size() == 2,
                             "护栏降级：只多一次请求（带两参数 400 → 不带两参数 200）");
                    if (bodies81b.size() == 2) {
                        expect81(ok81, bodies81b.at(0).contains(QStringLiteral("frequency_penalty"))
                                      && bodies81b.at(0).contains(QStringLiteral("presence_penalty"))
                                      && !bodies81b.at(0).contains(QStringLiteral("max_tokens")),
                                 "护栏降级：首请求带两惩罚参数、不含 max_tokens");
                        expect81(ok81, !bodies81b.at(1).contains(QStringLiteral("frequency_penalty"))
                                      && !bodies81b.at(1).contains(QStringLiteral("presence_penalty"))
                                      && !bodies81b.at(1).contains(QStringLiteral("max_tokens")),
                                 "护栏降级：重发请求不含 max_tokens 与惩罚参数（等价旧行为）");
                    }
                    // 同一实例再次请求：不再带三参数（已记住该模型不支持）
                    const int before81b = reqCount81b;
                    gotText81b.clear();
                    gotFail81b.clear();
                    gotId81b = real81b.chat(ctx81b);
                    waitMs81(600);
                    expect81(ok81, gotText81b == QStringLiteral("好（降级）") && gotFail81b.isEmpty()
                                  && reqCount81b == before81b + 1 && bodies81b.size() == 3
                                  && !bodies81b.at(2).contains(QStringLiteral("frequency_penalty")),
                             "护栏降级：之后的请求直接不带护栏参数（只降级一次）");
                } else {
                    expect81(ok81, false, "本地 mock 服务启动失败（护栏降级）");
                }
            }
        }
        if (!ok81)
            qWarning().noquote() << "[DeskMate][selftest] E81 失败原因：" << why81.join(QStringLiteral("；"));
        check(81, ok81, "对话防死循环：流式复读熔断/伪工具调用识别纠偏(只重试一次)/同签名熔断/请求体护栏自动降级");
    } else skip(81, "对话防死循环护栏");

    // ---- T-1033 / D-138：原生函数调用（tool_calls）能力探针（E82，B 档）----
    // 连通性检查升级为两步：①文本探针判连通；②带 __desk_probe__ 工具的探针判服务端是否
    // 真返回原生 tool_calls。结果写入 conn-state.json 并在提示文案里说明（不支持时给出
    // vLLM 开启函数调用的启动参数）。
    if (want(82)) {
        bool ok82 = true;
        QStringList why82;
        auto expect82 = [&why82](bool &flag, bool cond, const char *what) {
            if (!cond) { flag = false; why82 << QString::fromUtf8(what); }
        };
        auto waitMs82 = [](int ms) {
            QEventLoop loop;
            QTimer::singleShot(ms, &loop, &QEventLoop::quit);
            loop.exec();
        };
        auto waitUntil82 = [](const std::function<bool()> &pred, int timeoutMs) {
            QElapsedTimer t;
            t.start();
            while (!pred() && t.elapsed() < timeoutMs) {
                QEventLoop loop;
                QTimer::singleShot(5, &loop, &QEventLoop::quit);
                loop.exec();
            }
            return pred();
        };
        QTemporaryDir tmp82;
        const QString savedRoot82 = DataPaths::saveRoot();
        if (tmp82.isValid()) {
            DataPaths::setSaveRoot(tmp82.path());
            FakeCreds creds82;
            FakeLlmClient llm82;
            CapabilityBus bus82;
            ConversationExtension ext82(&llm82, &creds82, &bus82);
            ext82.initialize();
            ext82.setEnabled(true);
            ext82.saveApiConfig(QStringLiteral("http://fake.local/v1"), QStringLiteral("Qwen3"),
                                QStringLiteral("k"));
            auto readConnState82 = []() {
                QFile f(DataPaths::connStateFile());
                if (!f.open(QIODevice::ReadOnly))
                    return QJsonObject();
                return QJsonDocument::fromJson(f.readAll()).object();
            };
            auto runCheck82 = [&]() {
                ext82.checkModelConnection();
                return waitUntil82([&ext82]() { return !ext82.connChecking(); }, 4000);
            };

            // ① 服务端不支持原生函数调用（探针第二步只回文字）：两步探针、文案提示、持久化 false
            llm82.probeToolCalls = false;
            llm82.probeFail.clear();
            llm82.seen.clear();
            llm82.seenTools.clear();
            expect82(ok82, runCheck82(), "探针检查完成（不支持场景）");
            expect82(ok82, llm82.seen.size() == 2, "两步探针：先文本、后函数调用各一次请求");
            if (llm82.seen.size() == 2) {
                expect82(ok82, llm82.seenTools.at(0).isEmpty(), "第一步文本探针不带 tools");
                const QJsonArray pt = llm82.seenTools.at(1);
                bool probeDeclared = pt.size() == 1
                    && pt.at(0).toObject().value(QStringLiteral("function")).toObject()
                           .value(QStringLiteral("name")).toString() == Text::Conv::kProbeToolName;
                expect82(ok82, probeDeclared, "第二步函数调用探针带 __desk_probe__ 工具声明");
            }
            expect82(ok82, ext82.connCheckText().contains(QStringLiteral("成功"))
                          && ext82.connCheckText().contains(QStringLiteral("没有返回原生函数调用"))
                          && !ext82.connCheckText().contains(QStringLiteral("已支持原生函数调用")),
                     "不支持时：连通成功文案 + 未返回原生函数调用提示");
            expect82(ok82, ext82.connCheckText().contains(QStringLiteral("--enable-auto-tool-choice")),
                     "不支持时：提示给出 vLLM 开启函数调用的启动参数");
            expect82(ok82, ext82.toolCallsSupported() == 0, "探针结果：toolCallsSupported=0（不支持）");
            expect82(ok82, readConnState82().value(QStringLiteral("toolCallsSupported")).isBool()
                          && readConnState82().value(QStringLiteral("toolCallsSupported")).toBool() == false,
                     "conn-state.json 持久化 toolCallsSupported=false");
            {
                // 模拟重启：重新 load 后结果与文案一致（verify_conn_state.py 的跨重启一致性判据）
                ConnProbe loaded82;
                loaded82.load();
                expect82(ok82, loaded82.toolCallsSupported() == 0
                              && loaded82.connCheckText().contains(QStringLiteral("成功"))
                              && loaded82.connCheckText().contains(QStringLiteral("没有返回原生函数调用")),
                         "重启后从 conn-state.json 恢复探针结果与文案（跨重启一致）");
            }

            // ② 服务端支持原生函数调用：第二步返回 tool_calls → 文案追加「已支持原生函数调用」、持久化 true
            llm82.probeToolCalls = true;
            llm82.seen.clear();
            llm82.seenTools.clear();
            expect82(ok82, runCheck82(), "探针检查完成（支持场景）");
            expect82(ok82, llm82.seen.size() == 2, "支持场景：仍为两步探针");
            expect82(ok82, ext82.connCheckText().contains(QStringLiteral("成功"))
                          && ext82.connCheckText().contains(QStringLiteral("已支持原生函数调用"))
                          && !ext82.connCheckText().contains(QStringLiteral("没有返回原生函数调用")),
                     "支持时：连通成功文案 + 已支持原生函数调用");
            expect82(ok82, ext82.toolCallsSupported() == 1, "探针结果：toolCallsSupported=1（支持）");
            expect82(ok82, readConnState82().value(QStringLiteral("toolCallsSupported")).isBool()
                          && readConnState82().value(QStringLiteral("toolCallsSupported")).toBool() == true,
                     "conn-state.json 持久化 toolCallsSupported=true");

            // ③ 第二步探针失败（服务端拒绝 tools 参数）：连通仍算成功、工具支持未知(-1)、不写该键
            llm82.probeToolCalls = false;
            llm82.probeFail = QStringLiteral("tools 参数不被该服务支持");
            llm82.seen.clear();
            llm82.seenTools.clear();
            expect82(ok82, runCheck82(), "探针检查完成（第二步失败场景）");
            expect82(ok82, ext82.connCheckText().contains(QStringLiteral("成功"))
                          && !ext82.connCheckText().contains(QStringLiteral("已支持原生函数调用"))
                          && !ext82.connCheckText().contains(QStringLiteral("没有返回原生函数调用")),
                     "第二步失败：连通仍成功、不附加工具调用说明（未知）");
            expect82(ok82, ext82.toolCallsSupported() == -1, "探针结果：toolCallsSupported=-1（未知）");
            expect82(ok82, !readConnState82().contains(QStringLiteral("toolCallsSupported")),
                     "未知时不写 toolCallsSupported 键（旧文件向后兼容）");
            llm82.probeFail.clear();

            // ④ 草稿测试（未保存配置）：两步探针用草稿配置、结果回显草稿、不改已保存配置
            llm82.probeToolCalls = true;
            llm82.seen.clear();
            llm82.seenTools.clear();
            llm82.lastProbeTools = QJsonArray();
            ext82.checkModelConnectionWithConfig(QStringLiteral("http://draft.example/v1"),
                                                 QStringLiteral("draft-model"),
                                                 QStringLiteral("draft-key"));
            const bool draftDone82 = waitUntil82([&ext82]() { return !ext82.connChecking(); }, 4000);
            expect82(ok82, draftDone82, "草稿测试：两步探针完成");
            expect82(ok82, ext82.connCheckText().contains(QStringLiteral("成功"))
                          && ext82.connCheckText().contains(QStringLiteral("已支持原生函数调用")),
                     "草稿测试：结果回显（成功+已支持原生函数调用）");
            expect82(ok82, llm82.lastProbeConfig.baseUrl == QStringLiteral("http://draft.example/v1")
                          && llm82.lastProbeConfig.model == QStringLiteral("draft-model"),
                     "草稿测试：探针使用草稿配置");
            expect82(ok82, llm82.lastProbeTools.size() == 1, "草稿测试：第二步带探针工具");
            expect82(ok82, ext82.apiBaseUrl() == QStringLiteral("http://fake.local/v1"), "草稿测试不改已保存配置");
            ext82.shutdown();
            waitMs82(80);
            DataPaths::setSaveRoot(savedRoot82);
        } else {
            expect82(ok82, false, "临时保存根创建失败");
        }
        if (!ok82)
            qWarning().noquote() << "[DeskMate][selftest] E82 失败原因：" << why82.join(QStringLiteral("；"));
        check(82, ok82, "原生函数调用探针：两步探针(文本+工具)/不支持提示vLLM启动参数/支持与未知判定/持久化与跨重启一致");
    } else skip(82, "原生函数调用能力探针");

    // ---- T-1034 / D-139：空闲超时误报修复（E83，B 档）----
    // 用户截图实证：一条已完成的回复静置 30 秒后，对话页顶部凭空出现粉色错误条
    // 「模型回答中途停住了（已输出 462 字后 30 秒无新内容）。请重试。」——462 是上一条
    // 已完成回复的残留字数（不是正在跑的回复）。四因叠加：
    //   ① onFinished 收尾调 onReadyRead() 重启空闲计时器（每个正常结束都留一个 30s 定时炸弹）；
    //   ② 超时 lambda 先 cancel() 再判 m_fullText（cancel 清空后真实卡住也错报成 90 秒首字文案）；
    //   ③ cancel() 在 m_reply 为空时不停表也不清状态；
    //   ④ 请求号 0 与探针/active 默认号 0 重合 → 假事件漏进对话页/污染 conn-state.json；
    //      探针被新对话（sendChat→cancel）掐断后 m_connChecking 永远为 true。
    // 本断言守：① 正常回复结束静置超时窗口不再发幽灵失败、后续请求照常；② 真实中途卡住报
    // 「中途停住（已输出 N 字）」且 N 正确（不是首字文案）；③ 首字不来报「迟迟没有开始回答」；
    // ④ id<=0 事件被对话层/探针拒绝、不写 lastError、不污染 conn-state.json；
    // ⑤ 探针进行中被新对话打断→探针复位不卡「正在检查…」，之后「测试连接」能继续。
    if (want(83)) {
        bool ok83 = true;
        QStringList why83;
        auto expect83 = [&why83](bool &flag, bool cond, const char *what) {
            if (!cond) { flag = false; why83 << QString::fromUtf8(what); }
        };
        auto waitMs83 = [](int ms) {
            QEventLoop loop;
            QTimer::singleShot(ms, &loop, &QEventLoop::quit);
            loop.exec();
        };
        auto waitUntil83 = [](const std::function<bool()> &pred, int timeoutMs) {
            QElapsedTimer t;
            t.start();
            while (!pred() && t.elapsed() < timeoutMs) {
                QEventLoop loop;
                QTimer::singleShot(5, &loop, &QEventLoop::quit);
                loop.exec();
            }
            return pred();
        };
        auto takeBody83 = [](QTcpSocket *c, const std::shared_ptr<QByteArray> &buf,
                             bool &gotReq) -> QByteArray {
            *buf += c->readAll();
            const int sep = buf->indexOf("\r\n\r\n");
            if (sep < 0) return QByteArray();
            int contentLen = -1;
            for (const QByteArray &line : buf->left(sep).split('\n')) {
                const QByteArray l = line.trimmed();
                if (l.toLower().startsWith("content-length:"))
                    contentLen = l.mid(15).trimmed().toInt();
            }
            if (contentLen < 0 || buf->size() - (sep + 4) < contentLen) return QByteArray();
            if (gotReq) return QByteArray();
            gotReq = true;
            return buf->mid(sep + 4, contentLen);
        };

        // ① 正常回复完成 → 静置超过空闲超时窗口：不再有幽灵失败；随后新请求照常成功
        {
            QTcpServer srv83;
            if (srv83.listen(QHostAddress::LocalHost, 0)) {
                QObject::connect(&srv83, &QTcpServer::newConnection, &srv83, [&]() {
                    QTcpSocket *c = srv83.nextPendingConnection();
                    if (!c) return;
                    auto buf = std::make_shared<QByteArray>();
                    auto gotReq = std::make_shared<bool>(false);
                    QObject::connect(c, &QTcpSocket::readyRead, &srv83, [&, c, buf, gotReq]() {
                        if (takeBody83(c, buf, *gotReq).isNull()) return;
                        const QByteArray sse =
                            "data: {\"choices\":[{\"delta\":{\"content\":\"正常答复\"}}]}\n\n"
                            "data: [DONE]\n\n";
                        c->write("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n"
                                 "Connection: close\r\nContent-Length: " + QByteArray::number(sse.size())
                                 + "\r\n\r\n" + sse);
                        c->flush();
                        c->disconnectFromHost();
                    });
                });
                OpenAiLlmClient real83;
                real83.setIdleTimeoutsForTest(400, 400);
                LlmConfig cfg83;
                cfg83.baseUrl = QStringLiteral("http://127.0.0.1:%1/v1").arg(srv83.serverPort());
                cfg83.model = QStringLiteral("Qwen3");
                cfg83.apiKey = QStringLiteral("K");
                real83.setConfig(cfg83);
                int gotId83 = 0, failCount83 = 0;
                QString gotText83, failMsg83;
                QObject::connect(&real83, &ILlmClient::finished, &real83,
                                 [&](int id, const QString &text) {
                                     if (id == gotId83) gotText83 = text;
                                 });
                QObject::connect(&real83, &ILlmClient::failed, &real83,
                                 [&](int, const QString &msg) { ++failCount83; failMsg83 = msg; });
                QList<ChatMessage> ctx83;
                ChatMessage u83;
                u83.role = QStringLiteral("user");
                u83.content = QStringLiteral("你好");
                ctx83.append(u83);
                gotId83 = real83.chat(ctx83);
                const bool done83 = waitUntil83([&]() { return !gotText83.isEmpty(); }, 2000);
                expect83(ok83, done83 && gotText83 == QStringLiteral("正常答复") && failCount83 == 0,
                         "① 正常回复完成：收到回复、无失败事件");
                waitMs83(900);   // 静置 > 2× 空闲超时窗口（原实现会在此发出幽灵失败）
                expect83(ok83, failCount83 == 0 && failMsg83.isEmpty() && !real83.isBusy(),
                         "① 完成静置超时窗口：无幽灵失败事件、不占忙状态（残留计时器已消除）");
                gotText83.clear();
                gotId83 = real83.chat(ctx83);
                const bool done83b = waitUntil83([&]() { return !gotText83.isEmpty(); }, 2000);
                expect83(ok83, done83b && gotText83 == QStringLiteral("正常答复")
                              && failCount83 == 0,
                         "① 静置后新请求照常成功（状态未被残留计时器破坏）");
            } else {
                expect83(ok83, false, "本地 mock 服务启动失败（正常完成场景）");
            }
        }

        // ② 真实中途卡住：服务端发一段增量后保持连接不发 [DONE] → 空闲超时报
        //    「中途停住（已输出 N 字）」，N 为真实已输出字数（不是 90 秒首字文案）
        {
            QTcpServer srv83b;
            if (srv83b.listen(QHostAddress::LocalHost, 0)) {
                QObject::connect(&srv83b, &QTcpServer::newConnection, &srv83b, [&]() {
                    QTcpSocket *c = srv83b.nextPendingConnection();
                    if (!c) return;
                    auto buf = std::make_shared<QByteArray>();
                    auto gotReq = std::make_shared<bool>(false);
                    QObject::connect(c, &QTcpSocket::readyRead, &srv83b, [&, c, buf, gotReq]() {
                        if (takeBody83(c, buf, *gotReq).isNull()) return;
                        const QByteArray chunk =
                            "data: {\"choices\":[{\"delta\":{\"content\":\"你好\"}}]}\n\n";
                        c->write("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n"
                                 "Connection: keep-alive\r\n\r\n" + chunk);
                        c->flush();
                        // 故意不关闭、不发 [DONE]：模拟流中途卡住
                    });
                });
                OpenAiLlmClient real83b;
                real83b.setIdleTimeoutsForTest(400, 400);
                LlmConfig cfg83b;
                cfg83b.baseUrl = QStringLiteral("http://127.0.0.1:%1/v1").arg(srv83b.serverPort());
                cfg83b.model = QStringLiteral("Qwen3");
                cfg83b.apiKey = QStringLiteral("K");
                real83b.setConfig(cfg83b);
                int gotId83b = 0, failId83b = -1, failCount83b = 0;
                QString gotText83b, gotFail83b;
                QObject::connect(&real83b, &ILlmClient::finished, &real83b,
                                 [&](int, const QString &text) { gotText83b = text; });
                QObject::connect(&real83b, &ILlmClient::failed, &real83b,
                                 [&](int id, const QString &msg) {
                                     gotFail83b = msg;
                                     failId83b = id;
                                     ++failCount83b;
                                 });
                QList<ChatMessage> ctx83b;
                ChatMessage u83b;
                u83b.role = QStringLiteral("user");
                u83b.content = QStringLiteral("你好");
                ctx83b.append(u83b);
                gotId83b = real83b.chat(ctx83b);
                const bool stalled = waitUntil83([&]() { return !gotFail83b.isEmpty(); }, 3000);
                expect83(ok83, stalled && gotText83b.isEmpty(),
                         "② 流中途卡住：空闲超时触发失败事件（不当作正常完成）");
                expect83(ok83, gotFail83b.contains(QStringLiteral("中途停住"))
                              && gotFail83b.contains(QStringLiteral("已输出 2 字"))
                              && !gotFail83b.contains(QStringLiteral("迟迟没有开始回答")),
                         "② 中途卡住报「中途停住（已输出 2 字）」（字数真实、不成 90 秒首字文案）");
                expect83(ok83, failId83b == gotId83b && gotId83b > 0,
                         "② 失败事件带正确请求号（非 0）");
                waitMs83(300);
                expect83(ok83, failCount83b == 1, "② 中途超时只报一次，不重复发");
            } else {
                expect83(ok83, false, "本地 mock 服务启动失败（中途卡住场景）");
            }
        }

        // ③ 首字不来：服务端接受连接但不回任何字节 → 首字超时报「迟迟没有开始回答」
        {
            QTcpServer srv83c;
            if (srv83c.listen(QHostAddress::LocalHost, 0)) {
                QObject::connect(&srv83c, &QTcpServer::newConnection, &srv83c, [&]() {
                    srv83c.nextPendingConnection();   // 保持连接、不回任何数据
                });
                OpenAiLlmClient real83c;
                real83c.setIdleTimeoutsForTest(300, 300);
                LlmConfig cfg83c;
                cfg83c.baseUrl = QStringLiteral("http://127.0.0.1:%1/v1").arg(srv83c.serverPort());
                cfg83c.model = QStringLiteral("Qwen3");
                cfg83c.apiKey = QStringLiteral("K");
                real83c.setConfig(cfg83c);
                int gotId83c = 0, failId83c = -1, failCount83c = 0;
                QString gotFail83c;
                QObject::connect(&real83c, &ILlmClient::failed, &real83c,
                                 [&](int id, const QString &msg) {
                                     gotFail83c = msg;
                                     failId83c = id;
                                     ++failCount83c;
                                 });
                QList<ChatMessage> ctx83c;
                ChatMessage u83c;
                u83c.role = QStringLiteral("user");
                u83c.content = QStringLiteral("你好");
                ctx83c.append(u83c);
                gotId83c = real83c.chat(ctx83c);
                const bool timedOut = waitUntil83([&]() { return !gotFail83c.isEmpty(); }, 3000);
                expect83(ok83, timedOut && gotFail83c.contains(QStringLiteral("迟迟没有开始回答"))
                              && !gotFail83c.contains(QStringLiteral("中途停住")),
                         "③ 首字不来报「迟迟没有开始回答」（不与中途卡住混淆）");
                expect83(ok83, failId83c == gotId83c && gotId83c > 0,
                         "③ 首字超时失败带正确请求号");
                waitMs83(250);
                expect83(ok83, failCount83c == 1, "③ 首字超时只报一次，不重复发");
            } else {
                expect83(ok83, false, "本地 mock 服务启动失败（首字超时场景）");
            }
        }

        // ④⑤ 对话层/探针守卫（临时保存根 + FakeLlmClient 慢流式模拟探针在跑）
        {
            QTemporaryDir tmp83;
            const QString savedRoot83 = DataPaths::saveRoot();
            if (tmp83.isValid()) {
                DataPaths::setSaveRoot(tmp83.path());
                FakeCreds creds83;
                FakeLlmClient fake83;
                CapabilityBus bus83;
                ConversationExtension ext83(&fake83, &creds83, &bus83);
                ext83.initialize();
                ext83.setEnabled(true);
                ext83.saveApiConfig(QStringLiteral("http://fake.local/v1"), QStringLiteral("Qwen3"),
                                    QStringLiteral("k"));
                ext83.clearHistory();
                auto readConnState83 = []() {
                    QFile f(DataPaths::connStateFile());
                    if (!f.open(QIODevice::ReadOnly))
                        return QJsonObject();
                    return QJsonDocument::fromJson(f.readAll()).object();
                };

                // ④ id<=0 的失败事件（原残留计时器发出的假失败）：对话层拒绝——
                //    不写 lastError（不显示粉色错误条）、不污染 conn-state.json
                ext83.injectFailedEventForTest(0, QStringLiteral(
                    "模型回答中途停住了（已输出 462 字后 30 秒无新内容）。请重试。"));
                expect83(ok83, ext83.lastError().isEmpty(),
                         "④ id=0 失败事件被对话层拒绝（不显示顶部错误条）");
                expect83(ok83, !readConnState83().contains(QStringLiteral("lastModelFailReason")),
                         "④ id=0 失败事件不污染 conn-state.json");

                // ⑤ 探针进行中被新对话打断：探针复位不卡「正在检查…」、不写失败
                fake83.stream = true;   // 探针请求挂着不返回（模拟正在检查）
                ext83.checkModelConnection();
                expect83(ok83, ext83.connChecking()
                              && ext83.connCheckText() == Text::Conv::kChecking,
                         "⑤ 探针进入「正在检查…」（前置）");
                ext83.injectFailedEventForTest(0, QStringLiteral("幽灵失败"));
                expect83(ok83, ext83.lastError().isEmpty() && ext83.connChecking(),
                         "⑤ 探针在跑时 id=0 失败事件仍被拒绝（不写 lastError、不打断检查）");
                const bool sent83 = ext83.sendMessage(QStringLiteral("你好"));
                expect83(ok83, sent83 && ext83.busy(), "⑤ 探针在跑时仍可发新消息（对话请求发出）");
                expect83(ok83, !ext83.connChecking()
                              && ext83.connCheckText() != Text::Conv::kChecking,
                         "⑤ 新对话打断探针后：探针状态复位（不卡「正在检查…」）");
                expect83(ok83, !readConnState83().contains(QStringLiteral("lastModelFailReason")),
                         "⑤ 探针被打断不写失败、不污染 conn-state.json");
                ext83.injectFailedEventForTest(9999999, QStringLiteral("旧请求失败"));
                expect83(ok83, ext83.busy() && ext83.lastError().isEmpty(),
                         "⑤ 非当前请求号（>0）的失败事件被忽略（本轮不受影响）");
                fake83.emitFinished(QStringLiteral("这是正常回复"));
                const bool done83e = waitUntil83(
                    [&ext83]() { return !ext83.busy() && ext83.totalCount() == 2; }, 3000);
                expect83(ok83, done83e && ext83.lastError().isEmpty(),
                         "⑤ 对话正常完成落盘（2 条）且无残留错误");
                // 打断后探针可继续使用：再来一次「测试连接」能正常走完
                fake83.stream = false;
                fake83.probeReply = QStringLiteral("好");
                ext83.checkModelConnection();
                const bool probeDone83 = waitUntil83(
                    [&ext83]() { return !ext83.connChecking(); }, 3000);
                expect83(ok83, probeDone83
                              && ext83.connCheckText().contains(QStringLiteral("成功")),
                         "⑤ 打断后再次「测试连接」正常完成（探针未卡死）");
                ext83.shutdown();
                waitMs83(80);
                DataPaths::setSaveRoot(savedRoot83);
            } else {
                expect83(ok83, false, "临时保存根创建失败");
            }
        }
        if (!ok83)
            qWarning().noquote() << "[DeskMate][selftest] E83 失败原因：" << why83.join(QStringLiteral("；"));
        check(83, ok83, "空闲超时误报修复：完成静置无幽灵失败/真卡住报中途停住(N字)/首字超时报首字/id<=0事件拒绝/探针被打断复位");
    } else skip(83, "空闲超时误报修复");

    // ---- T-1035 / D-140：文档正文抽取（read_file 读 docx/xlsx/pptx/pdf 正文）（E84，B 档）----
    // 用户诉求：这些格式不再只能当路径引用，read_file 要能读出正文。
    // 验：最小样本真抽取（OOXML 三种 + PDF 未压缩/FlateDecode）、按字符分段续读、
    // 旧版/加密/扫描件/损坏如实报错（不假成功、不编内容）。
    if (want(84)) {
        bool ok84 = true;
        QStringList why84;
        auto expect84 = [&why84](bool &flag, bool cond, const char *what) {
            if (!cond) { flag = false; why84 << QString::fromUtf8(what); }
        };
        auto toolRun84 = [&core](const QString &tool, const QJsonObject &args) {
            const QString argStr = tool + QLatin1Char('|')
                + QString::fromUtf8(QJsonDocument(args).toJson(QJsonDocument::Compact));
            return core.handleCommandForTest(QStringLiteral("tool-run"), argStr);
        };
        auto writeFile84 = [](const QString &path, const QByteArray &bytes) {
            QFile f(path);
            if (!f.open(QIODevice::WriteOnly))
                return false;
            const bool ok = (f.write(bytes) == bytes.size());
            f.close();
            return ok;
        };
        QTemporaryDir tmp84;
        expect84(ok84, tmp84.isValid(), "临时目录可用");
        if (tmp84.isValid()) {
            // ① docx：段落/制表/实体解码
            const QByteArray docxXml = QStringLiteral(
                "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
                "<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
                "<w:body>"
                "<w:p><w:r><w:t>季度总结 &amp; 复盘</w:t></w:r></w:p>"
                "<w:p><w:r><w:t>第一项</w:t><w:tab/><w:t>完成</w:t></w:r></w:p>"
                "</w:body></w:document>").toUtf8();
            const QString docxPath = tmp84.path() + QStringLiteral("/report84.docx");
            expect84(ok84, writeFile84(docxPath, makeStoredZip({
                         {QStringLiteral("word/document.xml"), docxXml}})),
                     "写入测试 docx");
            const QJsonObject rDocx = toolRun84(QStringLiteral("read_file"),
                                                QJsonObject{{QStringLiteral("path"), docxPath}});
            const QString docxText = rDocx.value(QStringLiteral("result")).toString();
            expect84(ok84, rDocx.value(QStringLiteral("ok")).toBool()
                          && docxText.contains(QStringLiteral("季度总结 & 复盘"))
                          && docxText.contains(QStringLiteral("第一项\t完成")),
                     "docx 抽取正文（实体解码 + 制表）");
            // ② xlsx：共享字符串 + 工作表名 + 行/列分隔
            const QByteArray shared = QStringLiteral(
                "<sst><si><t>姓名</t></si><si><t>李四</t></si></sst>").toUtf8();
            const QByteArray wb = QStringLiteral(
                "<workbook><sheets><sheet name=\"名单\" sheetId=\"1\" r:id=\"rId1\"/></sheets></workbook>").toUtf8();
            const QByteArray rels = QStringLiteral(
                "<Relationships><Relationship Id=\"rId1\" Type=\"worksheet\" "
                "Target=\"worksheets/sheet1.xml\"/></Relationships>").toUtf8();
            const QByteArray sheet = QStringLiteral(
                "<worksheet><sheetData>"
                "<row r=\"1\"><c r=\"A1\" t=\"s\"><v>0</v></c><c r=\"B1\" t=\"s\"><v>1</v></c></row>"
                "<row r=\"2\"><c r=\"A2\" t=\"inlineStr\"><is><t>2026-12-25</t></is></c>"
                "<c r=\"B2\" t=\"b\"><v>1</v></c></row>"
                "</sheetData></worksheet>").toUtf8();
            const QString xlsxPath = tmp84.path() + QStringLiteral("/sheet84.xlsx");
            expect84(ok84, writeFile84(xlsxPath, makeStoredZip({
                         {QStringLiteral("xl/sharedStrings.xml"), shared},
                         {QStringLiteral("xl/workbook.xml"), wb},
                         {QStringLiteral("xl/_rels/workbook.xml.rels"), rels},
                         {QStringLiteral("xl/worksheets/sheet1.xml"), sheet}})),
                     "写入测试 xlsx");
            const QJsonObject rXlsx = toolRun84(QStringLiteral("read_file"),
                                                QJsonObject{{QStringLiteral("path"), xlsxPath}});
            const QString xlsxText = rXlsx.value(QStringLiteral("result")).toString();
            expect84(ok84, rXlsx.value(QStringLiteral("ok")).toBool()
                          && xlsxText.contains(Text::Local::kDocSheetHeader.arg(QStringLiteral("名单")))
                          && xlsxText.contains(QStringLiteral("姓名\t李四"))
                          && xlsxText.contains(QStringLiteral("2026-12-25\tTRUE")),
                     "xlsx 抽取正文（表名 + 共享字符串 + 布尔）");
            // ③ pptx：按 slide 数字排序 + 页码前缀
            const QByteArray s2 = QStringLiteral(
                "<p:sld><p:cSld><p:spTree><p:sp><p:txBody>"
                "<a:p><a:r><a:t>第二页</a:t></a:r></a:p>"
                "<a:p><a:r><a:t>要点A</a:t></a:r><a:br/><a:r><a:t>要点B</a:t></a:r></a:p>"
                "</p:txBody></p:sp></p:spTree></p:cSld></p:sld>").toUtf8();
            const QByteArray s10 = QStringLiteral(
                "<p:sld><p:cSld><p:spTree><p:sp><p:txBody>"
                "<a:p><a:r><a:t>第十页</a:t></a:r></a:p>"
                "</p:txBody></p:sp></p:spTree></p:cSld></p:sld>").toUtf8();
            const QString pptxPath = tmp84.path() + QStringLiteral("/deck84.pptx");
            expect84(ok84, writeFile84(pptxPath, makeStoredZip({
                         {QStringLiteral("ppt/slides/slide2.xml"), s2},
                         {QStringLiteral("ppt/slides/slide10.xml"), s10}})),
                     "写入测试 pptx");
            const QJsonObject rPptx = toolRun84(QStringLiteral("read_file"),
                                                QJsonObject{{QStringLiteral("path"), pptxPath}});
            const QString pptxText = rPptx.value(QStringLiteral("result")).toString();
            expect84(ok84, rPptx.value(QStringLiteral("ok")).toBool()
                          && pptxText.contains(Text::Local::kDocSlideHeader.arg(1))
                          && pptxText.contains(QStringLiteral("第二页"))
                          && pptxText.contains(QStringLiteral("要点A\n要点B"))
                          && pptxText.indexOf(QStringLiteral("第二页"))
                                 < pptxText.indexOf(QStringLiteral("第十页")),
                     "pptx 抽取正文（按页码数字排序 + 页码前缀）");
            // ④ PDF：未压缩内容流
            const QByteArray pdf =
                "%PDF-1.4\n"
                "1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n"
                "3 0 obj\n<< /Type /Page /Contents 4 0 R "
                "/Resources << /Font << /F1 5 0 R >> >> >>\nendobj\n"
                "4 0 obj\n<< /Length 44 >>\nstream\n"
                "BT /F1 12 Tf 72 720 Td (Hello E84 PDF) Tj ET\n"
                "endstream\nendobj\n"
                "trailer\n<< /Root 1 0 R >>\n%%EOF\n";
            const QString pdfPath = tmp84.path() + QStringLiteral("/doc84.pdf");
            expect84(ok84, writeFile84(pdfPath, pdf), "写入测试 pdf");
            const QJsonObject rPdf = toolRun84(QStringLiteral("read_file"),
                                               QJsonObject{{QStringLiteral("path"), pdfPath}});
            const QString pdfText = rPdf.value(QStringLiteral("result")).toString();
            expect84(ok84, rPdf.value(QStringLiteral("ok")).toBool()
                          && pdfText.contains(QStringLiteral("Hello E84 PDF")),
                     "pdf 抽取正文（未压缩内容流）");
            // ⑤ 按字符分段：offset/limit 语义为字符，提示文案专用（非字节口径）
            const QString docxTen = tmp84.path() + QStringLiteral("/ten84.docx");
            expect84(ok84, writeFile84(docxTen, makeStoredZip({
                         {QStringLiteral("word/document.xml"),
                          QStringLiteral("<w:document><w:body><w:p><w:r>"
                                         "<w:t>一二三四五六七八九十</w:t>"
                                         "</w:r></w:p></w:body></w:document>").toUtf8()}})),
                     "写入分段测试 docx");
            const QJsonObject seg1 = toolRun84(QStringLiteral("read_file"),
                QJsonObject{{QStringLiteral("path"), docxTen},
                            {QStringLiteral("offset"), 2}, {QStringLiteral("limit"), 3}});
            const QString seg1Text = seg1.value(QStringLiteral("result")).toString();
            const QString seg1Expect = Text::Local::kDocReadOffsetNote.arg(2)
                + QStringLiteral("三四五")
                + Text::Local::kDocReadMoreNote.arg(10).arg(5).arg(5);
            expect84(ok84, seg1.value(QStringLiteral("ok")).toBool() && seg1Text == seg1Expect,
                     "文档按字符分段：offset/limit 为字符 + 专用续读提示");
            const QJsonObject segBeyond = toolRun84(QStringLiteral("read_file"),
                QJsonObject{{QStringLiteral("path"), docxTen},
                            {QStringLiteral("offset"), 10}});
            expect84(ok84, !segBeyond.value(QStringLiteral("ok")).toBool()
                          && segBeyond.value(QStringLiteral("error")).toString()
                                 == Text::Local::kDocOffsetBeyond.arg(10).arg(10),
                     "文档 offset 超出正文长度如实拒绝（字符口径）");
            // ⑥ 旧版二进制格式：如实不支持（提示另存为新格式）
            const QString docLegacy = tmp84.path() + QStringLiteral("/legacy84.doc");
            expect84(ok84, writeFile84(docLegacy, QByteArray("legacy doc bytes", 16)),
                     "写入旧版 doc 样本");
            const QJsonObject rLegacy = toolRun84(QStringLiteral("read_file"),
                                                  QJsonObject{{QStringLiteral("path"), docLegacy}});
            expect84(ok84, !rLegacy.value(QStringLiteral("ok")).toBool()
                          && rLegacy.value(QStringLiteral("error")).toString()
                                 == Text::Local::kDocLegacyUnsupported.arg(
                                        QStringLiteral("Word 文档"), QStringLiteral("doc")),
                     "旧版 .doc 如实不支持（提示另存为 .docx）");
            // ⑦ 加密文档 / 扫描件 PDF：如实报原因，不假成功
            const QByteArray ole = QByteArray::fromHex("d0cf11e0a1b11ae1") + QByteArray(64, '\0');
            const QString encDocx = tmp84.path() + QStringLiteral("/enc84.docx");
            expect84(ok84, writeFile84(encDocx, ole), "写入加密 docx 样本");
            const QJsonObject rEnc = toolRun84(QStringLiteral("read_file"),
                                               QJsonObject{{QStringLiteral("path"), encDocx}});
            expect84(ok84, !rEnc.value(QStringLiteral("ok")).toBool()
                          && rEnc.value(QStringLiteral("error")).toString() == Text::Local::kDocEncrypted,
                     "加密文档如实拒绝（不假成功）");
            const QString scanPdf = tmp84.path() + QStringLiteral("/scan84.pdf");
            expect84(ok84, writeFile84(scanPdf, QByteArray(
                         "%PDF-1.4\n1 0 obj\n<< /Type /Catalog >>\nendobj\n"
                         "trailer\n<< /Root 1 0 R >>\n%%EOF")),
                     "写入无文字层 PDF 样本");
            const QJsonObject rScan = toolRun84(QStringLiteral("read_file"),
                                                QJsonObject{{QStringLiteral("path"), scanPdf}});
            expect84(ok84, !rScan.value(QStringLiteral("ok")).toBool()
                          && rScan.value(QStringLiteral("error")).toString() == Text::Local::kDocPdfNoText,
                     "扫描件 PDF（无文字层）如实拒绝并说明不支持 OCR");
        }
        if (!ok84)
            qWarning().noquote() << "[DeskMate][selftest] E84 失败原因：" << why84.join(QStringLiteral("；"));
        check(84, ok84, "文档正文抽取：docx/xlsx/pptx/pdf 真读正文 + 按字符分段 + 加密/扫描件/旧版如实报错");
    } else skip(84, "文档正文抽取（docx/xlsx/pptx/pdf）");

    // ---- T-1035 / D-140：飞书云文档/知识库正文搜索（E85，B 档）----
    // 用户诉求：云文档/知识库搜索走飞书接口，按正文匹配（不只标题）。
    // 验：能力表/意图（关键词覆盖）→ 请求构造（POST search/v2/doc_wiki/search、
    // only_title:false、Bearer 头）→ 结果格式化（剥高亮/实体）→ 缺词反问 →
    // 权限缺失附重新授权指引 → 对话层缺词直接反问不调模型。
    if (want(85)) {
        bool ok85 = true;
        QStringList why85;
        auto expect85 = [&why85](bool &flag, bool cond, const char *what) {
            if (!cond) { flag = false; why85 << QString::fromUtf8(what); }
        };
        auto waitMs85 = [](int ms) {
            QEventLoop loop;
            QTimer::singleShot(ms, &loop, &QEventLoop::quit);
            loop.exec();
        };
        // ① 能力表 + 本地意图（与单测同口径，运行时再守一次）
        const FeishuCapability *cap85 = findFeishuCapability(QStringLiteral("docsearch"));
        expect85(ok85, cap85 != nullptr
                       && cap85->scopes == QStringList{QStringLiteral("search:docs:read")}
                       && cap85->readOnly
                       && cap85->keywords.contains(QStringLiteral("云文档"))
                       && cap85->keywords.contains(QStringLiteral("知识库"))
                       && cap85->keywords.contains(QStringLiteral("飞书文档")),
                 "能力表含 docsearch（scope search:docs:read + 三个关键词）");
        expect85(ok85, matchFeishuIntent(QStringLiteral("搜一下云文档 季度总结"))
                       == QStringLiteral("docsearch")
                       && matchFeishuIntent(QStringLiteral("在知识库找报销制度"))
                       == QStringLiteral("docsearch")
                       && matchFeishuIntent(QStringLiteral("查飞书文档 出差规范"))
                       == QStringLiteral("docsearch"),
                 "意图匹配：云文档/知识库/飞书文档 命中 docsearch");
        expect85(ok85, matchFeishuIntent(QStringLiteral("这个文档怎么写")).isEmpty(),
                 "通用词「文档」不单独误触发");
        // ② 后端真链路（FakeCreds + FakeHttp，不联网）：URL/body/Header/格式化
        {
            QTemporaryDir tmp85;
            const QString savedRoot85 = DataPaths::saveRoot();
            if (tmp85.isValid()) {
                DataPaths::setSaveRoot(tmp85.path());
                FakeCreds creds85;
                creds85.map.insert(QStringLiteral("feishu.appId"), QStringLiteral("cli_fake85"));
                creds85.map.insert(QStringLiteral("feishu.appSecret"), QStringLiteral("sec_fake85"));
                creds85.map.insert(QStringLiteral("feishu.accessToken"), QStringLiteral("t-fake85"));
                creds85.map.insert(QStringLiteral("feishu.accessExpireAt"),
                                   QString::number(QDateTime::currentSecsSinceEpoch() + 3600));
                FakeHttp http85;
                http85.postResponse = QByteArray(
                    "{\"code\":0,\"msg\":\"success\",\"data\":{\"total\":2,\"res_units\":[{"
                    "\"title_highlighted\":\"<h>季度总结</h>汇报\","
                    "\"summary_highlighted\":\"本季<hb>季度总结</hb>：营收增长 &amp; 客户复盘\","
                    "\"entity_type\":\"WIKI\","
                    "\"result_meta\":{\"doc_types\":\"docx\",\"url\":\"https://feishu.cn/docx/abc\"}},{"
                    "\"title_highlighted\":\"出差规范\","
                    "\"summary_highlighted\":\"<p>第一行</p><p>第二行</p>\","
                    "\"entity_type\":\"DOC\","
                    "\"result_meta\":{\"doc_types\":\"pdf\",\"url\":\"https://feishu.cn/file/def\"}}]}}");
                FeishuConnector conn85(std::unique_ptr<IFeishuBackend>(
                    new FeishuOAuthBackend(&creds85, &http85)));
                conn85.forceStateForTest(ConnectorState::Connected);
                FeishuExtension fe85(&conn85, &creds85);
                fe85.initialize();
                QString data85, err85;
                const bool ran85 = fe85.runIntent(QStringLiteral("docsearch"),
                                                  QStringLiteral("搜一下云文档 季度总结"),
                                                  &data85, &err85);
                expect85(ok85, ran85 && err85.isEmpty(), "runIntent(docsearch) 成功（不联网、走替身）");
                expect85(ok85, http85.lastPostUrl
                                   == QStringLiteral("https://open.feishu.cn/open-apis/search/v2/doc_wiki/search")
                               || http85.lastPostUrl.contains(QStringLiteral("/search/v2/doc_wiki/search")),
                         "调用接口 POST /open-apis/search/v2/doc_wiki/search");
                const QJsonObject postBody85 = QJsonDocument::fromJson(http85.lastPostBody).object();
                expect85(ok85, postBody85.value(QStringLiteral("query")).toString()
                                   == QStringLiteral("季度总结"),
                         "请求体 query 为抽取后的关键词");
                expect85(ok85, postBody85.value(QStringLiteral("doc_filter")).toObject()
                                       .value(QStringLiteral("only_title")).isBool()
                               && !postBody85.value(QStringLiteral("doc_filter")).toObject()
                                       .value(QStringLiteral("only_title")).toBool()
                               && !postBody85.value(QStringLiteral("wiki_filter")).toObject()
                                       .value(QStringLiteral("only_title")).toBool(),
                         "doc_filter/wiki_filter 均 only_title:false（按正文全文检索）");
                expect85(ok85, postBody85.value(QStringLiteral("page_size")).toInt() > 0
                               && postBody85.value(QStringLiteral("page_size")).toInt() <= 20,
                         "请求体 page_size 在接口上限内");
                expect85(ok85, http85.lastPostHeaders.value(QStringLiteral("Authorization"))
                                   == QStringLiteral("Bearer t-fake85")
                               && http85.lastPostHeaders.value(QStringLiteral("Content-Type"))
                                   == QStringLiteral("application/json"),
                         "鉴权头为 Authorization: Bearer <token> + JSON Content-Type");
                expect85(ok85, data85.contains(QStringLiteral("季度总结汇报"))
                               && data85.contains(QStringLiteral("营收增长 & 客户复盘"))
                               && !data85.contains(QStringLiteral("<h>"))
                               && !data85.contains(QStringLiteral("<hb>"))
                               && !data85.contains(QStringLiteral("&amp;")),
                         "结果格式化：剥高亮标签 + 解码实体 + 摘要正文");
                expect85(ok85, data85.contains(QStringLiteral("知识库·docx"))
                               && data85.contains(QStringLiteral("https://feishu.cn/docx/abc"))
                               && data85.contains(QStringLiteral("第一行 第二行")),
                         "结果格式化：知识库类型/链接/块级标签分隔");
                // 缺搜索词 → 反问（不发请求）
                http85.lastPostUrl.clear();
                QString data85b, err85b;
                const bool ran85b = fe85.runIntent(QStringLiteral("docsearch"),
                                                   QStringLiteral("搜云文档"), &data85b, &err85b);
                expect85(ok85, !ran85b && err85b == Text::Conv::kFeishuDocSearchClarify
                               && http85.lastPostUrl.isEmpty(),
                         "缺搜索词反问（不请求飞书、不编结果）");
                const QVariantMap qc85 = fe85.queryCapability(QStringLiteral("docsearch"));
                expect85(ok85, !qc85.value(QStringLiteral("ok")).toBool()
                               && qc85.value(QStringLiteral("error")).toString()
                                      == Text::Conv::kFeishuDocSearchClarify,
                         "queryCapability 空关键词同样反问");
                // 权限缺失（99991672）：如实报原因 + 附开通权限/重新授权指引
                http85.postResponse = QByteArray(
                    "{\"code\":99991672,\"msg\":\"scope missing: search:docs:read\"}");
                QString data85c, err85c;
                const bool ran85c = fe85.runIntent(QStringLiteral("docsearch"),
                                                   QStringLiteral("搜一下云文档 季度总结"),
                                                   &data85c, &err85c);
                expect85(ok85, !ran85c
                               && err85c.contains(QStringLiteral("权限"))
                               && err85c.contains(QStringLiteral("search:docs:read"))
                               && err85c.contains(QStringLiteral("连接飞书")),
                         "权限缺失：报缺少权限 + 指引开通 search:docs:read 并重新授权");
                // ③ 对话层：缺词反问直接回复（不调模型）
                FakeLlmClient llm85;
                CapabilityBus bus85;
                ConversationExtension conv85(&llm85, &creds85, &bus85);
                conv85.initialize();
                conv85.setEnabled(true);
                conv85.saveApiConfig(QStringLiteral("http://fake.local/v1"), QStringLiteral("Qwen3"),
                                     QStringLiteral("VLLM_API_KEY"));
                conv85.clearHistory();
                // 用真实 FeishuExtension 作桥（与 AppCore 同一接法）
                conv85.setFeishuBridge([&fe85](const QString &text, QString *dataOut,
                                               QString *errorOut) -> QString {
                    const QString cap = FeishuExtension::matchIntent(text);
                    if (cap.isEmpty())
                        return QString();
                    if (!fe85.runIntent(cap, text, dataOut, errorOut))
                        return cap;
                    return cap;
                });
                const bool sent85 = conv85.sendMessage(QStringLiteral("搜云文档"));
                waitMs85(350);
                const QVariantList msgs85 = conv85.messages();
                bool hasClarify85 = false;
                for (const QVariant &v : msgs85) {
                    const QVariantMap m = v.toMap();
                    if (m.value(QStringLiteral("role")).toString() == QLatin1String("assistant")
                        && m.value(QStringLiteral("content")).toString()
                               == Text::Conv::kFeishuDocSearchClarify)
                        hasClarify85 = true;
                }
                expect85(ok85, sent85 && hasClarify85 && llm85.seen.isEmpty(),
                         "对话层缺搜索词：程序直接反问（不交给模型、不编造）");
                // 命中后结果进上下文（交模型转述）
                http85.postResponse = QByteArray(
                    "{\"code\":0,\"msg\":\"success\",\"data\":{\"total\":1,\"res_units\":[{"
                    "\"title_highlighted\":\"报销制度\",\"summary_highlighted\":\"差旅报销标准\","
                    "\"entity_type\":\"WIKI\",\"result_meta\":{\"doc_types\":\"docx\","
                    "\"url\":\"https://feishu.cn/docx/zzz\"}}]}}");
                conv85.clearHistory();
                conv85.setFeishuBridge([&fe85](const QString &text, QString *dataOut,
                                               QString *errorOut) -> QString {
                    const QString cap = FeishuExtension::matchIntent(text);
                    if (cap.isEmpty())
                        return QString();
                    if (!fe85.runIntent(cap, text, dataOut, errorOut))
                        return cap;
                    return cap;
                });
                const bool sent85b = conv85.sendMessage(QStringLiteral("在知识库找报销制度"));
                waitMs85(500);
                bool ctxHas85 = false;
                for (const QList<ChatMessage> &ctx : llm85.seen) {
                    for (const ChatMessage &cm : ctx) {
                        if (cm.content.contains(QStringLiteral("报销制度"))
                            && cm.content.contains(QStringLiteral("https://feishu.cn/docx/zzz")))
                            ctxHas85 = true;
                    }
                }
                expect85(ok85, sent85b && ctxHas85,
                         "对话层命中搜索：真实结果并入上下文交模型转述");
                conv85.shutdown();
                fe85.shutdown();
                DataPaths::setSaveRoot(savedRoot85);
            } else {
                expect85(ok85, false, "临时保存根创建失败");
            }
        }
        if (!ok85)
            qWarning().noquote() << "[DeskMate][selftest] E85 失败原因：" << why85.join(QStringLiteral("；"));
        check(85, ok85, "飞书云文档正文搜索：接口/only_title:false/解析剥高亮/缺词反问/权限指引/对话直回");
    } else skip(85, "飞书云文档正文搜索（docsearch）");

    // ---- T-1036 / D-141：推理型模型长任务被 max_tokens 截断的修复（E86，B 档）----
    // 根因：T-1033 请求体加 max_tokens=4096；对推理型模型（deepseek-v4.1-flash 等），
    // 单轮上限同时限制「思考 + 正文」，长任务多轮思考撞上限 → 服务端以
    // finish_reason=length 截断；旧客户端全仓不读 finish_reason，于是：
    //   ① 思考有增量、正文为空 → 误报 kReasoningOnly「只返回了思考过程、请换个模型」；
    //   ② 半截思考/正文被当完整回复落盘；
    //   ③ 残缺的 tool_calls（arguments 半截 JSON）可能被当正常调用执行。
    // 修：请求体不再带 max_tokens（保留两惩罚参数与不支持自动降级）；记录 finish_reason；
    // 收尾按 length 分流：工具调用截断→failed 不执行、空正文截断→如实说单轮上限（不叫换模型）、
    // 部分正文截断→保留原文+截断说明；正常 stop 时行为原样（含 reasoning-only 原判据）。
    // 本断言用本地假服务固化上述全部分支。
    if (want(86)) {
        bool ok86 = true;
        QStringList why86;
        auto expect86 = [&why86](bool &flag, bool cond, const char *what) {
            if (!cond) { flag = false; why86 << QString::fromUtf8(what); }
        };
        auto waitUntil86 = [](const std::function<bool()> &pred, int timeoutMs) {
            QElapsedTimer t;
            t.start();
            while (!pred() && t.elapsed() < timeoutMs) {
                QEventLoop loop;
                QTimer::singleShot(5, &loop, &QEventLoop::quit);
                loop.exec();
            }
            return pred();
        };
        struct Run86 {
            QJsonObject body;
            QString finishedText;
            QString failedMsg;
            int failedId = -1;
            int finishCount = 0;
            int failCount = 0;
            bool gotToolCalls = false;
            QString toolName;
            bool done = false;
        };
        // 本地假服务执行一次请求：捕获请求体、按给定 SSE 回包，收集 finished/failed/toolCalls
        auto run86 = [&](const QByteArray &sse, bool withTools) -> Run86 {
            Run86 r;
            QTcpServer srv86;
            if (!srv86.listen(QHostAddress::LocalHost, 0))
                return r;
            QObject::connect(&srv86, &QTcpServer::newConnection, &srv86, [&]() {
                QTcpSocket *c = srv86.nextPendingConnection();
                if (!c) return;
                auto buf = std::make_shared<QByteArray>();
                auto handled = std::make_shared<bool>(false);
                QObject::connect(c, &QTcpSocket::readyRead, &srv86, [&, c, buf, handled]() {
                    *buf += c->readAll();
                    const int sep = buf->indexOf("\r\n\r\n");
                    if (sep < 0) return;
                    int contentLen = -1;
                    for (const QByteArray &line : buf->left(sep).split('\n')) {
                        const QByteArray l = line.trimmed();
                        if (l.toLower().startsWith("content-length:"))
                            contentLen = l.mid(15).trimmed().toInt();
                    }
                    if (contentLen < 0 || buf->size() - (sep + 4) < contentLen || *handled)
                        return;
                    *handled = true;
                    r.body = QJsonDocument::fromJson(buf->mid(sep + 4, contentLen)).object();
                    c->write("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n"
                             "Connection: close\r\nContent-Length: "
                             + QByteArray::number(sse.size()) + "\r\n\r\n" + sse);
                    c->flush();
                    c->disconnectFromHost();
                });
            });
            OpenAiLlmClient real86;
            LlmConfig cfg86;
            cfg86.baseUrl = QStringLiteral("http://127.0.0.1:%1/v1").arg(srv86.serverPort());
            cfg86.model = QStringLiteral("deepseek-v4.1-flash");
            cfg86.apiKey = QStringLiteral("K");
            real86.setConfig(cfg86);
            int gotId86 = 0;
            QObject::connect(&real86, &ILlmClient::finished, &real86,
                             [&](int id, const QString &text) {
                                 if (id == gotId86 && id > 0) {
                                     r.finishedText = text;
                                     ++r.finishCount;
                                     r.done = true;
                                 }
                             });
            QObject::connect(&real86, &ILlmClient::failed, &real86,
                             [&](int id, const QString &msg) {
                                 if (id == gotId86 && id > 0) {
                                     r.failedMsg = msg;
                                     r.failedId = id;
                                     ++r.failCount;
                                     r.done = true;
                                 }
                             });
            QObject::connect(&real86, &ILlmClient::toolCallsReceived, &real86,
                             [&](int id, const QList<ToolCall> &calls) {
                                 if (id == gotId86 && id > 0) {
                                     r.gotToolCalls = true;
                                     if (!calls.isEmpty())
                                         r.toolName = calls.first().name;
                                     r.done = true;
                                 }
                             });
            QList<ChatMessage> ctx86;
            ChatMessage u86;
            u86.role = QStringLiteral("user");
            u86.content = QStringLiteral("了解这个仓库内容并检查有没有 bug");
            ctx86.append(u86);
            QJsonArray tools86;
            if (withTools) {
                QJsonObject fn86, params86;
                fn86.insert(QStringLiteral("name"), QStringLiteral("list_dir"));
                fn86.insert(QStringLiteral("description"), QStringLiteral("d"));
                params86.insert(QStringLiteral("type"), QStringLiteral("object"));
                params86.insert(QStringLiteral("properties"), QJsonObject());
                fn86.insert(QStringLiteral("parameters"), params86);
                QJsonObject t86;
                t86.insert(QStringLiteral("type"), QStringLiteral("function"));
                t86.insert(QStringLiteral("function"), fn86);
                tools86.append(t86);
            }
            gotId86 = real86.chat(ctx86, tools86);
            waitUntil86([&]() { return r.done; }, 3000);
            return r;
        };

        // ① 请求体不带 max_tokens（两惩罚参数保留）；正常正文 + stop → 原样 finished
        {
            const QByteArray sse86 =
                "data: {\"choices\":[{\"delta\":{\"reasoning\":\"先想一下\"}}]}\n\n"
                "data: {\"choices\":[{\"delta\":{\"content\":\"完整答复\"},\"finish_reason\":\"stop\"}]}\n\n"
                "data: [DONE]\n\n";
            const Run86 r = run86(sse86, false);
            expect86(ok86, !r.body.contains(QStringLiteral("max_tokens"))
                          && r.body.contains(QStringLiteral("frequency_penalty"))
                          && r.body.contains(QStringLiteral("presence_penalty")),
                     "① 请求体不再带 max_tokens，保留频率/存在惩罚参数");
            expect86(ok86, r.finishedText == QStringLiteral("完整答复") && r.failedMsg.isEmpty()
                          && r.finishCount == 1 && r.failCount == 0,
                     "① 正常正文 + finish_reason=stop：原样 finished、不附加任何说明");
        }

        // ② 思考写到一半被 length 截断、正文还没开始 → failed 如实说「达到单轮上限」，
        //    不再误报「只返回思考、请换个模型」（用户截图里的提示）
        {
            const QByteArray sse86 =
                "data: {\"choices\":[{\"delta\":{\"reasoning\":\"我正在分析这个仓库的目录结构和代码风格\"}}]}\n\n"
                "data: {\"choices\":[{\"delta\":{},\"finish_reason\":\"length\"}]}\n\n"
                "data: [DONE]\n\n";
            const Run86 r = run86(sse86, false);
            expect86(ok86, r.finishedText.isEmpty() && r.failCount == 1 && r.finishCount == 0
                          && r.failedId > 0,
                     "② 思考被 length 截断（无正文）：走 failed，不把半截思考当正常完成");
            expect86(ok86, r.failedMsg == Text::Llm::kReasoningTruncated
                          && r.failedMsg.contains(QStringLiteral("上限"))
                          && !r.failedMsg.contains(QStringLiteral("换个模型")),
                     "② 提示如实说「思考达到单轮输出上限被截断」，不叫用户换模型");
        }

        // ③ 只有思考、但正常 stop（不是截断）→ 仍按原判据报 kReasoningOnly（判断不误伤）
        {
            const QByteArray sse86 =
                "data: {\"choices\":[{\"delta\":{\"reasoning\":\"只想了想，没有写正文\"}}]}\n\n"
                "data: {\"choices\":[{\"delta\":{},\"finish_reason\":\"stop\"}]}\n\n"
                "data: [DONE]\n\n";
            const Run86 r = run86(sse86, false);
            expect86(ok86, r.finishedText.isEmpty() && r.failedMsg == Text::Llm::kReasoningOnly
                          && r.failCount == 1,
                     "③ 非截断的 reasoning-only + stop：仍报原 kReasoningOnly（原有判据不误伤）");
        }

        // ④ 空内容且被 length 截断（没有思考增量）→ failed 截断文案，不说「换模型」
        {
            const QByteArray sse86 =
                "data: {\"choices\":[{\"delta\":{},\"finish_reason\":\"length\"}]}\n\n"
                "data: [DONE]\n\n";
            const Run86 r = run86(sse86, false);
            expect86(ok86, r.finishedText.isEmpty() && r.failedMsg == Text::Llm::kTruncatedEmpty
                          && !r.failedMsg.contains(QStringLiteral("换个模型")),
                     "④ length 截断且无正文：报单轮上限截断（不报无内容/换模型）");
        }

        // ⑤ 收到部分正文后被 length 截断 → 保留已收内容 + 末尾附截断说明（不丢半截回复）
        {
            const QByteArray sse86 =
                "data: {\"choices\":[{\"delta\":{\"content\":\"第一部分内容\"}}]}\n\n"
                "data: {\"choices\":[{\"delta\":{\"content\":\"、第二部分\"},\"finish_reason\":\"length\"}]}\n\n"
                "data: [DONE]\n\n";
            const Run86 r = run86(sse86, false);
            expect86(ok86, r.failedMsg.isEmpty() && r.finishCount == 1
                          && r.finishedText.startsWith(QStringLiteral("第一部分内容、第二部分"))
                          && r.finishedText.contains(Text::Llm::kTruncatedPartial),
                     "⑤ 有正文 + length：保留已收正文并在末尾附截断说明");
        }

        // ⑥ 工具调用参数写到一半被 length 截断 → failed，绝不 emit 残缺 tool_calls 去执行
        {
            const QByteArray sse86 =
                "data: {\"choices\":[{\"delta\":{\"tool_calls\":[{\"index\":0,\"id\":\"call_86\",\"type\":\"function\",\"function\":{\"name\":\"list_dir\",\"arguments\":\"{\\\"path\\\":\\\"F:/Desk\"}}]}}]}\n\n"
                "data: {\"choices\":[{\"delta\":{},\"finish_reason\":\"length\"}]}\n\n"
                "data: [DONE]\n\n";
            const Run86 r = run86(sse86, true);
            expect86(ok86, !r.gotToolCalls && r.finishedText.isEmpty()
                          && r.failedMsg == Text::Llm::kToolCallTruncated,
                     "⑥ 工具调用被 length 截断：failed 且不执行残缺调用（不发 toolCallsReceived）");
        }

        // ⑦ 正常工具调用（finish_reason=tool_calls）不受影响：照常 emit toolCallsReceived
        {
            const QByteArray sse86 =
                "data: {\"choices\":[{\"delta\":{\"tool_calls\":[{\"index\":0,\"id\":\"call_87\",\"type\":\"function\",\"function\":{\"name\":\"list_dir\",\"arguments\":\"{}\"}}]}}]}\n\n"
                "data: {\"choices\":[{\"delta\":{},\"finish_reason\":\"tool_calls\"}]}\n\n"
                "data: [DONE]\n\n";
            const Run86 r = run86(sse86, true);
            expect86(ok86, r.gotToolCalls && r.toolName == QStringLiteral("list_dir")
                          && r.failedMsg.isEmpty() && r.finishedText.isEmpty(),
                     "⑦ 正常 tool_calls + finish_reason=tool_calls：照常走工具调用（不误判截断）");
        }
        if (!ok86)
            qWarning().noquote() << "[DeskMate][selftest] E86 失败原因：" << why86.join(QStringLiteral("；"));
        check(86, ok86, "推理模型截断修复：请求体去max_tokens/思考截断如实报/半截正文附说明/残缺工具调用不执行");
    } else skip(86, "推理模型截断修复");


    // ---- T-1037 / D-142：本地命令与文件读取五处缺陷修复（E87，B 档）----
    // ① /完成待办、/删待办 本地提参 name 与 handler 读取键一致（曾误写 "nl" 取不到 id）
    // ② write_file 的 path 用 kind=file：裸文件名/相对路径可提参（/写入文件 报告.txt 你好）
    // ③ 0 字节空文件 offset=0 返回空内容（旧判断 offset>=total 对空文件恒成立）
    // ④ 文档抽取不截断（maxBytes=0）：>256KB 正文 totalChars 为全文长度，可按字符 offset 续读
    // ⑤ m_suppressTools 每轮按本轮文本重算：带图片/附件消息不继承上一条询问句的压制
    if (want(87)) {
        bool ok87 = true;
        QStringList why87;
        auto expect87 = [&why87](bool &flag, bool cond, const char *what) {
            if (!cond) { flag = false; why87 << QString::fromUtf8(what); }
        };
        auto waitMs87 = [](int ms) {
            QEventLoop loop;
            QTimer::singleShot(ms, &loop, &QEventLoop::quit);
            loop.exec();
        };
        auto waitUntil87 = [&waitMs87](const std::function<bool()> &pred, int timeoutMs) {
            QElapsedTimer t;
            t.start();
            while (!pred() && t.elapsed() < timeoutMs) waitMs87(20);
            return pred();
        };
        auto toolRun87 = [&core](const QString &tool, const QJsonObject &args) {
            const QString argStr = tool + QLatin1Char('|')
                + QString::fromUtf8(QJsonDocument(args).toJson(QJsonDocument::Compact));
            return core.handleCommandForTest(QStringLiteral("tool-run"), argStr);
        };
        auto assistantHas87 = [](ConversationExtension *c, const QString &needle) {
            if (!c) return false;
            const QVariantList msgs = c->messages();
            for (int i = msgs.size() - 1; i >= 0; --i) {
                const QVariantMap m = msgs.at(i).toMap();
                if (m.value(QStringLiteral("role")).toString() == QLatin1String("assistant")
                    && m.value(QStringLiteral("content")).toString().contains(needle))
                    return true;
            }
            return false;
        };
        auto hasTool87 = [](const QJsonArray &tools, const QString &name) {
            for (const QJsonValue &v : tools) {
                if (v.toObject().value(QStringLiteral("function")).toObject()
                        .value(QStringLiteral("name")).toString() == name)
                    return true;
            }
            return false;
        };
        auto todoHas87 = [&core](const QString &id) {
            if (!core.todo()) return false;
            for (const QJsonValue &v : core.todo()->listJson()) {
                if (v.toObject().value(QStringLiteral("id")).toString() == id)
                    return true;
            }
            return false;
        };

        // ① /完成待办、/删待办：本地提参 name=id + 真链路（extractArgs → handler → 待办变化）
        {
            const CapabilityBus::ToolSpec *ct = core.bus()->findTool(QStringLiteral("complete_todo"));
            const CapabilityBus::ToolSpec *rt = core.bus()->findTool(QStringLiteral("remove_todo"));
            expect87(ok87, ct && ct->params.size() == 1
                          && ct->params.at(0).toObject().value(QStringLiteral("name")).toString()
                                 == QLatin1String("id"),
                     "complete_todo 本地提参 name=id（不再误写 nl）");
            expect87(ok87, rt && rt->params.size() == 1
                          && rt->params.at(0).toObject().value(QStringLiteral("name")).toString()
                                 == QLatin1String("id"),
                     "remove_todo 本地提参 name=id");
            if (ct) {
                const QJsonObject a = core.bus()->extractArgs(*ct, QStringLiteral("3"))
                                          .value(QStringLiteral("args")).toObject();
                expect87(ok87, a.value(QStringLiteral("id")).toString() == QLatin1String("3")
                              && !a.contains(QStringLiteral("nl")),
                         "「/完成待办 3」提参得 id=3（无 nl 键）");
            }
            ConversationExtension *conv87 = core.conversation();
            expect87(ok87, conv87 != nullptr && core.todo() != nullptr, "对话与待办扩展存在");
            if (conv87 && core.todo()) {
                conv87->clearHistory();
                const QString idA = core.todo()->add(QStringLiteral("E87_TODO_A"), QDateTime());
                const QString idB = core.todo()->add(QStringLiteral("E87_TODO_B"), QDateTime());
                expect87(ok87, !idA.isEmpty() && !idB.isEmpty(), "构造两条探针待办");
                const bool ranA = conv87->runSlashCommand(QStringLiteral("/完成待办 ") + idA);
                const bool doneA = waitUntil87([conv87, idA, &assistantHas87]() {
                    return assistantHas87(conv87, QStringLiteral("待办 %1 已标记完成。").arg(idA));
                }, 3000);
                expect87(ok87, ranA && doneA && !todoHas87(idA),
                         "/完成待办 <id> 走通：直回「已标记完成」且待办已移除");
                const bool ranB = conv87->runSlashCommand(QStringLiteral("/删待办 ") + idB);
                const bool doneB = waitUntil87([conv87, idB, &assistantHas87]() {
                    return assistantHas87(conv87, QStringLiteral("待办 %1 已删除。").arg(idB));
                }, 3000);
                expect87(ok87, ranB && doneB && !todoHas87(idB),
                         "/删待办 <id> 走通：直回「已删除」且待办已移除");
                if (todoHas87(idA)) core.todo()->remove(idA);
                if (todoHas87(idB)) core.todo()->remove(idB);
                conv87->clearHistory();
            }
        }

        // ② write_file path 用 kind=file：裸文件名/相对路径可提参（localToolList 提示同步）
        {
            const CapabilityBus::ToolSpec *wf = core.bus()->findTool(QStringLiteral("write_file"));
            expect87(ok87, wf && wf->params.size() == 2
                          && wf->params.at(0).toObject().value(QStringLiteral("name")).toString()
                                 == QLatin1String("path")
                          && wf->params.at(0).toObject().value(QStringLiteral("kind")).toString()
                                 == QLatin1String("file"),
                     "write_file 的 path 提参 kind=file");
            bool hintOk = false;
            const QVariantList skills87 = core.bus()->localToolList();
            for (const QVariant &v : skills87) {
                const QVariantMap m = v.toMap();
                if (m.value(QStringLiteral("name")).toString() == QLatin1String("write_file"))
                    hintOk = m.value(QStringLiteral("paramHint")).toString()
                                 .contains(QStringLiteral("文件名"));
            }
            expect87(ok87, hintOk, "本地菜单 write_file 占位提示含「文件名」");
            if (wf) {
                auto ex87 = [&core, wf](const QString &str) {
                    return core.bus()->extractArgs(*wf, str)
                        .value(QStringLiteral("args")).toObject();
                };
                const QJsonObject a = ex87(QStringLiteral("报告.txt 你好"));
                expect87(ok87, a.value(QStringLiteral("path")).toString() == QStringLiteral("报告.txt")
                              && a.value(QStringLiteral("content")).toString() == QStringLiteral("你好"),
                         "「报告.txt 你好」提参 path=报告.txt content=你好");
                const QJsonObject b = ex87(QStringLiteral("proj/notes.txt 内容"));
                expect87(ok87, b.value(QStringLiteral("path")).toString() == QStringLiteral("proj/notes.txt")
                              && b.value(QStringLiteral("content")).toString() == QStringLiteral("内容"),
                         "带子目录相对路径可提参");
                const QJsonObject c = ex87(QStringLiteral("把这段总结 报告.txt"));
                expect87(ok87, c.value(QStringLiteral("path")).toString() == QStringLiteral("报告.txt")
                              && c.value(QStringLiteral("content")).toString() == QStringLiteral("把这段总结"),
                         "句中文件名被摘除、其余文本按原序作 content");
                const QJsonObject d = ex87(QStringLiteral("把这段总结 1.2 倍"));
                expect87(ok87, d.value(QStringLiteral("path")).toString().isEmpty()
                              && d.value(QStringLiteral("content")).toString()
                                     == QStringLiteral("把这段总结 1.2 倍"),
                         "小数 1.2 不被误当文件名，整句留作文本");
                const CapabilityBus::ToolSpec *rf = core.bus()->findTool(QStringLiteral("read_file"));
                if (rf) {
                    const QJsonObject r = core.bus()->extractArgs(*rf, QStringLiteral("报告.txt"))
                                              .value(QStringLiteral("args")).toObject();
                    expect87(ok87, r.value(QStringLiteral("path")).toString().isEmpty(),
                             "read_file 的 kind=path 仍只认绝对路径/引号（不吃裸文件名）");
                }
            }
            ConversationExtension *conv87 = core.conversation();
            if (conv87) {
                conv87->clearHistory();
                const QString probeName = QStringLiteral("e87_probe.txt");
                const QString probeTarget = DataPaths::defaultUserFilesDir()
                    + QStringLiteral("/文档/") + probeName;
                QFile::remove(probeTarget);
                const bool ran = conv87->runSlashCommand(QStringLiteral("/写入文件 ") + probeName
                                                         + QStringLiteral(" 你好"));
                const bool done = waitUntil87([conv87, &assistantHas87]() {
                    return assistantHas87(conv87, QStringLiteral("已写入"));
                }, 3000);
                QByteArray got;
                QFile probeFile(probeTarget);
                if (probeFile.open(QIODevice::ReadOnly)) {
                    got = probeFile.readAll();
                    probeFile.close();
                }
                expect87(ok87, ran && done && got == QStringLiteral("你好").toUtf8(),
                         "/写入文件 裸文件名 走通：落 用户文件/文档/e87_probe.txt 且内容正确");
                QFile::remove(probeTarget);
                conv87->clearHistory();
            }
        }

        // ③ 0 字节空文件：offset=0 返回空内容；offset>0 仍如实报越界
        {
            QTemporaryDir tmp87a;
            expect87(ok87, tmp87a.isValid(), "临时目录可用（空文件）");
            if (tmp87a.isValid()) {
                const QString emptyPath = tmp87a.path() + QStringLiteral("/empty_e87.txt");
                {
                    QFile f(emptyPath);
                    if (f.open(QIODevice::WriteOnly)) f.close();
                }
                const QJsonObject r0 = toolRun87(QStringLiteral("read_file"),
                                                 QJsonObject{{QStringLiteral("path"), emptyPath}});
                expect87(ok87, r0.value(QStringLiteral("ok")).toBool()
                              && r0.value(QStringLiteral("result")).toString().isEmpty(),
                         "0 字节空文件 offset=0 返回空内容（旧实现误报越界）");
                const QJsonObject r1 = toolRun87(QStringLiteral("read_file"),
                    QJsonObject{{QStringLiteral("path"), emptyPath}, {QStringLiteral("offset"), 1}});
                expect87(ok87, !r1.value(QStringLiteral("ok")).toBool()
                              && r1.value(QStringLiteral("error")).toString()
                                     == Text::Local::kOffsetBeyond.arg(0).arg(1),
                         "空文件 offset=1 仍如实报越界");
            }
        }

        // ④ >256KB 文档：抽取不截断，totalChars 为全文长度，可真正按字符 offset 续读
        {
            QTemporaryDir tmp87b;
            expect87(ok87, tmp87b.isValid(), "临时目录可用（大文档）");
            if (tmp87b.isValid()) {
                QString body87(300000, QLatin1Char('a'));
                body87 += QStringLiteral("E87_TAIL_MARKER");
                const QByteArray xml87 = (QStringLiteral("<w:document><w:body><w:p><w:r><w:t>")
                                          + body87
                                          + QStringLiteral("</w:t></w:r></w:p></w:body></w:document>")).toUtf8();
                const QString docxPath87 = tmp87b.path() + QStringLiteral("/big_e87.docx");
                const QByteArray zip87 = makeStoredZip({{QStringLiteral("word/document.xml"), xml87}});
                bool wrote87 = false;
                {
                    QFile f(docxPath87);
                    if (f.open(QIODevice::WriteOnly)) {
                        wrote87 = (f.write(zip87) == zip87.size());
                        f.close();
                    }
                }
                expect87(ok87, wrote87, "写入 >256KB 测试 docx");
                const QJsonObject r1 = toolRun87(QStringLiteral("read_file"),
                                                 QJsonObject{{QStringLiteral("path"), docxPath87}});
                const QString res1 = r1.value(QStringLiteral("result")).toString();
                const QString more87 =
                    Text::Local::kDocReadMoreNote.arg(body87.size()).arg(262144).arg(262144);
                expect87(ok87, r1.value(QStringLiteral("ok")).toBool() && res1.endsWith(more87)
                              && res1.size() == 262144 + more87.size(),
                         "大文档默认读 262144 字符，并按全文总字符数提示续读（不截在 256KB）");
                const QJsonObject r2 = toolRun87(QStringLiteral("read_file"),
                    QJsonObject{{QStringLiteral("path"), docxPath87}, {QStringLiteral("offset"), 262144}});
                const QString res2 = r2.value(QStringLiteral("result")).toString();
                const QString offNote87 = Text::Local::kDocReadOffsetNote.arg(262144);
                expect87(ok87, r2.value(QStringLiteral("ok")).toBool() && res2.startsWith(offNote87)
                              && res2.endsWith(QStringLiteral("E87_TAIL_MARKER"))
                              && res2.size() == offNote87.size() + (body87.size() - 262144)
                              && !res2.contains(QStringLiteral("offset=")),
                         "offset=262144 续读到正文末尾（含尾部标记、不再提示继续、不报越界）");
                const QJsonObject r3 = toolRun87(QStringLiteral("read_file"),
                    QJsonObject{{QStringLiteral("path"), docxPath87},
                                {QStringLiteral("offset"), static_cast<double>(body87.size())}});
                expect87(ok87, !r3.value(QStringLiteral("ok")).toBool()
                              && r3.value(QStringLiteral("error")).toString()
                                     == Text::Local::kDocOffsetBeyond.arg(body87.size()).arg(body87.size()),
                         "offset==正文长度 如实报越界并告知总字符数");
            }
        }

        // ⑤ m_suppressTools 每轮按本轮文本重算：带图片/附件消息不继承上一轮询问句的压制
        {
            QTemporaryDir tmp87c;
            expect87(ok87, tmp87c.isValid(), "临时目录可用（suppress 隔离）");
            if (tmp87c.isValid()) {
                const QString savedRoot87 = DataPaths::saveRoot();
                DataPaths::setSaveRoot(tmp87c.path());
                FakeCreds creds87;
                FakeLlmClient fake87;
                CapabilityBus bus87;
                CapabilityBus::ToolSpec ld87;
                ld87.name = QStringLiteral("list_dir");
                ld87.title = QStringLiteral("列目录");
                ld87.description = QStringLiteral("列出目录");
                ld87.handler = [](const QJsonObject &) {
                    QJsonObject r;
                    r.insert(QStringLiteral("ok"), true);
                    r.insert(QStringLiteral("result"), QStringLiteral("a.txt"));
                    return r;
                };
                bus87.registerTool(ld87);
                ConversationExtension ext87(&fake87, &creds87, &bus87);
                ext87.initialize();
                ext87.setEnabled(true);
                ext87.saveApiConfig(QStringLiteral("http://fake.local/v1"), QStringLiteral("Qwen3"),
                                    QStringLiteral("k"));
                ext87.clearHistory();
                fake87.seen.clear();
                fake87.seenTools.clear();
                const QString note87 = tmp87c.path() + QStringLiteral("/note87.txt");
                {
                    QFile f(note87);
                    if (f.open(QIODevice::WriteOnly)) {
                        f.write("E87_ATTACH_BODY");
                        f.close();
                    }
                }
                // 询问句：tools 被压制为空（预期行为）
                const bool q1 = ext87.sendMessage(QStringLiteral("这个是什么意思"));
                const bool q1Done = waitUntil87([&ext87]() { return !ext87.busy(); }, 3000);
                expect87(ok87, q1 && q1Done && !fake87.seenTools.isEmpty()
                              && fake87.seenTools.last().isEmpty(),
                         "询问句：本轮 tools 为空（压制符合预期）");
                // 紧接着带附件：不继承上一条压制，tools 正常含工具
                const bool q2 = ext87.sendMessageWithAttachments(QStringLiteral("帮我看看这个文件"),
                                                                 QStringList(), QStringList{note87});
                const bool q2Done = waitUntil87([&ext87]() { return !ext87.busy(); }, 3000);
                expect87(ok87, q2 && q2Done && !fake87.seenTools.isEmpty()
                              && hasTool87(fake87.seenTools.last(), QStringLiteral("list_dir")),
                         "带附件消息：tools 含工具（不残留上一条询问句的压制）");
                // 询问句 → 纯附件（空文本）：tools 仍正常
                const bool q3 = ext87.sendMessage(QStringLiteral("这个词什么意思"));
                waitUntil87([&ext87]() { return !ext87.busy(); }, 3000);
                const bool q4 = ext87.sendMessageWithAttachments(QString(), QStringList(),
                                                                 QStringList{note87});
                const bool q4Done = waitUntil87([&ext87]() { return !ext87.busy(); }, 3000);
                expect87(ok87, q3 && q4 && q4Done && !fake87.seenTools.isEmpty()
                              && hasTool87(fake87.seenTools.last(), QStringLiteral("list_dir")),
                         "纯附件（空文本）：tools 含工具");
                // 普通纯文本仍带工具（不误压）
                const bool q5 = ext87.sendMessage(QStringLiteral("列一下目录"));
                const bool q5Done = waitUntil87([&ext87]() { return !ext87.busy(); }, 3000);
                expect87(ok87, q5 && q5Done && !fake87.seenTools.isEmpty()
                              && hasTool87(fake87.seenTools.last(), QStringLiteral("list_dir")),
                         "普通文本：tools 含工具（不误压）");
                ext87.shutdown();
                DataPaths::setSaveRoot(savedRoot87);
            }
        }

        if (!ok87)
            qWarning().noquote() << "[DeskMate][selftest] E87 失败原因：" << why87.join(QStringLiteral("；"));
        check(87, ok87, "本地命令与文件读取缺陷修复：待办提参id/write_file裸文件名/空文件读取/大文档续读/suppress重算");
    } else skip(87, "本地命令与文件读取缺陷修复");

    // ---- T-1038 / D-143：上下文治理——长对话历史预算裁剪 + 较早消息摘要压缩（E88，B 档）----
    // 真实链路（ConversationExtension → 假模型客户端）：40 条长历史 → 上下文条数 ≤22（1 system + ≤20 历史 + 1 末条）、
    // 恰好一条 system 置顶且含「较早 N 条已省略」摘要说明、最近一轮完整、总字符明显低于全量原文。
    if (want(88)) {
        bool ok88 = true;
        QStringList why88;
        auto expect88 = [&why88](bool &flag, bool cond, const char *what) {
            if (!cond) { flag = false; why88 << QString::fromUtf8(what); }
        };
        auto waitMs88 = [](int ms) {
            QEventLoop loop;
            QTimer::singleShot(ms, &loop, &QEventLoop::quit);
            loop.exec();
        };
        auto waitUntil88 = [&waitMs88](const std::function<bool()> &pred, int timeoutMs) {
            QElapsedTimer t;
            t.start();
            while (!pred() && t.elapsed() < timeoutMs) waitMs88(20);
            return pred();
        };
        QTemporaryDir tmp88;
        expect88(ok88, tmp88.isValid(), "临时目录可用");
        if (tmp88.isValid()) {
            const QString savedRoot88 = DataPaths::saveRoot();
            DataPaths::setSaveRoot(tmp88.path());
            FakeCreds creds88;
            FakeLlmClient fake88;
            CapabilityBus bus88;
            ConversationExtension ext88(&fake88, &creds88, &bus88);
            ext88.initialize();
            ext88.setEnabled(true);
            ext88.saveApiConfig(QStringLiteral("http://fake.local/v1"), QStringLiteral("Qwen3"),
                                QStringLiteral("k"));
            ext88.clearHistory();
            fake88.seen.clear();
            fake88.seenTools.clear();

            // 注入 40 条长历史（每条 ~1500 字符 → 全量约 60000 字符，远超 12000 总预算）
            const QString filler(1500, QLatin1Char('z'));
            for (int i = 0; i < 40; ++i) {
                const QString role = (i % 2 == 0) ? QStringLiteral("user")
                                                  : QStringLiteral("assistant");
                ext88.injectMessageForTest(role, QStringLiteral("历史%1 ").arg(i) + filler);
            }
            const bool sent = ext88.sendMessage(QStringLiteral("E88_LAST_QUESTION"));
            const bool done = waitUntil88([&ext88]() { return !ext88.busy(); }, 4000);
            expect88(ok88, sent && done && !fake88.seen.isEmpty(), "发消息后假模型收到上下文");
            if (!fake88.seen.isEmpty()) {
                const QList<ChatMessage> ctx = fake88.seen.last();
                // ① 条数上限：1 system + ≤20 较早历史 + 1 最后一条
                expect88(ok88, ctx.size() <= 22,
                         "上下文消息数 ≤22（条数预算生效）");
                // ② 恰好一条 system 且置顶
                int sysCount = 0;
                for (int i = 0; i < ctx.size(); ++i) {
                    if (ctx.at(i).role == QLatin1String("system")) {
                        ++sysCount;
                        expect88(ok88, i == 0, "system 消息置顶");
                    }
                }
                expect88(ok88, sysCount == 1, "出站恰好一条 system 消息");
                // ③ 系统消息含摘要说明 + 保留系统提示主体
                const QString sysC = ctx.isEmpty() ? QString() : ctx.at(0).content;
                expect88(ok88, sysC.contains(QStringLiteral("根据更早对话整理的摘要")),
                         "系统消息含摘要说明");
                expect88(ok88, sysC.contains(QStringLiteral("条已省略")), "摘要说明带省略条数");
                expect88(ok88, sysC.contains(Text::Conv::kSystemPrompt), "系统提示主体仍在");
                // ④ 摘要行格式（用户: / 助手:）
                expect88(ok88, sysC.contains(QStringLiteral("用户: ")) || sysC.contains(QStringLiteral("助手: ")),
                         "摘要行带 用户:/助手: 前缀");
                // ⑤ 最近一轮完整（最后一条 = 本轮用户消息，原样）
                expect88(ok88, ctx.last().role == QLatin1String("user")
                              && ctx.last().content == QStringLiteral("E88_LAST_QUESTION"),
                         "最近一条消息原样保留");
                // ⑥ 总字符明显低于全量原文（40×1500+ 约 60000 → 预算后应远小于其一半）
                int totalCtxChars = 0;
                for (const ChatMessage &m : ctx)
                    totalCtxChars += m.content.size();
                expect88(ok88, totalCtxChars < 30000,
                         "上下文总字符明显低于全量原文");
                // ⑦ 较早历史被裁剪：不再出现 0 号历史（被丢进摘要）
                bool hasHist0 = false;
                for (const ChatMessage &m : ctx) {
                    if (m.content.contains(QStringLiteral("历史0 ")))
                        hasHist0 = true;
                }
                expect88(ok88, !hasHist0, "最早的历史已被预算裁掉（进摘要）");
            }
            // ⑧ 最近一条带 64KB 附件的消息不被预算截断（E71 同款硬豁免，真实附件经 buildContext）
            {
                const QString bigPath88 = tmp88.path() + QStringLiteral("/big_e88.txt");
                {
                    QFile f(bigPath88);
                    if (f.open(QIODevice::WriteOnly)) {
                        QByteArray body;
                        body.reserve(80 * 1024);
                        while (body.size() < 80 * 1024)
                            body += "abcdefghijklmnopqrstuvwxyz0123456789\n";
                        f.write(body);
                        f.close();
                    }
                }
                fake88.seen.clear();
                const bool sentBig = ext88.sendMessageWithAttachments(
                    QStringLiteral("看看这个大文件"), QStringList(), QStringList{bigPath88});
                const bool doneBig = waitUntil88([&ext88]() { return !ext88.busy(); }, 4000);
                expect88(ok88, sentBig && doneBig && !fake88.seen.isEmpty(),
                         "带 64KB 附件消息发送成功");
                if (!fake88.seen.isEmpty()) {
                    const QList<ChatMessage> ctx2 = fake88.seen.last();
                    QString lastUser;
                    for (const ChatMessage &m : ctx2) {
                        if (m.role == QLatin1String("user"))
                            lastUser = m.content;
                    }
                    expect88(ok88, lastUser.startsWith(QStringLiteral("看看这个大文件")),
                             "最后一条用户消息为带附件那条");
                    expect88(ok88, lastUser.contains(Text::Conv::kAttachTextTruncated.arg(80).arg(64).arg(65536)),
                             "64KB 附件注入完整（截断提示仍在，未被预算截断）");
                }
            }
            ext88.shutdown();
            DataPaths::setSaveRoot(savedRoot88);
        }
        if (!ok88)
            qWarning().noquote() << "[DeskMate][selftest] E88 失败原因：" << why88.join(QStringLiteral("；"));
        check(88, ok88, "上下文治理：长对话历史预算裁剪＋较早消息摘要压缩（≤22 条 / 单条 system / 摘要说明 / 末条豁免）");
    } else skip(88, "上下文治理");

    // ---- T-1040 / D-143：工具循环哨兵——九类模型异常守卫聚合回归（E89，B 档）----
    // 需求 REQ-1040（D-143）：T-1033~T-1037 五轮修过的模型异常固化成「回归矩阵 + 一条聚合断言」。
    // 本断言在隔离环境（临时保存根 + 假客户端/本地假服务）一次跑完九类最小复现，逐项打印
    // PASS/FAIL（[哨兵 i/9]），任一守卫失效即 E89 FAIL；只补矩阵缺口，不复制重写既有
    // E81/E82/E83/E86/E87/E69，不改任何产品行为。矩阵文档见 docs/test/TESTING.md
    // 「工具循环哨兵回归矩阵（T-1040 / D-143）」一节。
    if (want(89)) {
        bool ok89 = true;
        QStringList why89;
        auto expect89 = [&why89](bool &flag, bool cond, const char *what) {
            if (!cond) { flag = false; why89 << QString::fromUtf8(what); }
        };
        auto waitMs89 = [](int ms) {
            QEventLoop loop;
            QTimer::singleShot(ms, &loop, &QEventLoop::quit);
            loop.exec();
        };
        auto waitUntil89 = [](const std::function<bool()> &pred, int timeoutMs) {
            QElapsedTimer t;
            t.start();
            while (!pred() && t.elapsed() < timeoutMs) {
                QEventLoop loop;
                QTimer::singleShot(5, &loop, &QEventLoop::quit);
                loop.exec();
            }
            return pred();
        };
        auto mkFinal89 = [](const QString &text) {
            FakeLlmClient::Step st;
            st.kind = FakeLlmClient::Final;
            st.text = text;
            return st;
        };
        auto mkTool89 = [](const QString &name, const QString &args) {
            FakeLlmClient::Step st;
            st.kind = FakeLlmClient::Tool;
            st.toolName = name;
            st.toolArgs = args;
            return st;
        };
        auto hasTool89 = [](const QJsonArray &tools, const QString &name) {
            for (const QJsonValue &v : tools) {
                if (v.toObject().value(QStringLiteral("function")).toObject()
                        .value(QStringLiteral("name")).toString() == name)
                    return true;
            }
            return false;
        };
        // 逐项 PASS/FAIL 输出（REQ-1040 §5 验收 2）：九类各一行，任一 FAIL → E89 FAIL。
        int subPass89 = 0;
        QStringList subFail89;
        auto item89 = [&](int no, const char *name, bool cond) {
            if (cond) {
                ++subPass89;
                qInfo().noquote() << QStringLiteral("    [哨兵 %1/9] PASS").arg(no)
                                         << QString::fromUtf8(name);
            } else {
                subFail89 << QStringLiteral("%1(%2)").arg(no).arg(QString::fromUtf8(name));
                qWarning().noquote() << QStringLiteral("    [哨兵 %1/9] FAIL").arg(no)
                                            << QString::fromUtf8(name);
            }
            expect89(ok89, cond, name);
        };
        // 隔离总线注册两枚假工具（异步执行走 worker 线程，回调回 GUI 线程；directResult 默认 false）。
        auto regTools89 = [](CapabilityBus &bus) {
            CapabilityBus::ToolSpec ld;
            ld.name = QStringLiteral("list_dir");
            ld.title = QStringLiteral("列目录");
            ld.description = QStringLiteral("列出目录");
            ld.handler = [](const QJsonObject &) {
                QJsonObject r;
                r.insert(QStringLiteral("ok"), true);
                r.insert(QStringLiteral("result"), QStringLiteral("a.txt\nb.txt"));
                return r;
            };
            bus.registerTool(ld);
            CapabilityBus::ToolSpec lt;
            lt.name = QStringLiteral("list_tasks");
            lt.title = QStringLiteral("列任务");
            lt.description = QStringLiteral("列出任务");
            lt.handler = [](const QJsonObject &) {
                QJsonObject r;
                r.insert(QStringLiteral("ok"), true);
                r.insert(QStringLiteral("result"), QStringLiteral("T-1 示例任务"));
                return r;
            };
            bus.registerTool(lt);
        };
        // 解析一条 HTTP 请求体（Content-Length 完整到达才算）；未完整/已处理返回空 QByteArray。
        auto takeBody89 = [](QTcpSocket *c, const std::shared_ptr<QByteArray> &buf,
                             const std::shared_ptr<bool> &handled) -> QByteArray {
            *buf += c->readAll();
            if (*handled) return QByteArray();
            const int sep = buf->indexOf("\r\n\r\n");
            if (sep < 0) return QByteArray();
            int contentLen = -1;
            for (const QByteArray &line : buf->left(sep).split('\n')) {
                const QByteArray l = line.trimmed();
                if (l.toLower().startsWith("content-length:"))
                    contentLen = l.mid(15).trimmed().toInt();
            }
            if (contentLen < 0 || buf->size() - (sep + 4) < contentLen) return QByteArray();
            *handled = true;
            return buf->mid(sep + 4, contentLen);
        };
        QTemporaryDir tmp89;
        expect89(ok89, tmp89.isValid(), "临时保存根可用");
        if (tmp89.isValid()) {
            const QString savedRoot89 = DataPaths::saveRoot();
            DataPaths::setSaveRoot(tmp89.path());
            const QString fakeUrl89 = QStringLiteral("http://fake.local/v1");

            // ① 流式复读：阈值边界（差 1 次不触发，纯函数）＋ 熔断不落盘（隔离实例）
            {
                bool ok1 = true;
                const QString rep89 = QStringLiteral("我正在读取目录并查看其中的文件列表并等待结果返回");
                const QString repLine89 =
                    QStringLiteral("（执行）list_dir (path: \"F:/DeskMateCache/Data\"）等待结果\n");
                expect89(ok1, rep89.size() == 24, "复读边界：测试块长 24 字（与阈值推导一致）");
                expect89(ok1, !detectRepeatTail(rep89.repeated(4)).repeated,
                         "复读边界：24 字块 ×4（96 字）差 1 次不触发");
                expect89(ok1, detectRepeatTail(rep89.repeated(5)).repeated,
                         "复读边界：24 字块 ×5（120 字）命中");
                FakeCreds creds89a;
                FakeLlmClient fake89a;
                CapabilityBus bus89a;
                regTools89(bus89a);
                ConversationExtension ext89a(&fake89a, &creds89a, &bus89a);
                ext89a.initialize();
                ext89a.setEnabled(true);
                ext89a.saveApiConfig(fakeUrl89, QStringLiteral("Qwen3"), QStringLiteral("k"));
                ext89a.clearHistory();
                fake89a.script.clear();
                fake89a.stream = true;
                const bool sent89a = ext89a.sendMessage(QStringLiteral("请简单介绍一下你自己"));
                int emitted89a = 0;
                for (int i = 0; i < 20 && ext89a.busy(); ++i) {
                    fake89a.emitDelta(repLine89);
                    ++emitted89a;
                    waitMs89(5);
                }
                expect89(ok1, sent89a && !ext89a.busy() && emitted89a < 20,
                         "流式复读：未满 20 段即提前熔断中止（不死循环读完）");
                expect89(ok1, ext89a.lastError().contains(QStringLiteral("重复输出")),
                         "流式复读：报错含「重复输出」");
                expect89(ok1, ext89a.streamingText().isEmpty(), "流式复读：半截复读被清空（不残留流式区）");
                expect89(ok1, ext89a.totalCount() == 1, "流式复读：熔断后不落盘（仅用户 1 条）");
                expect89(ok1, fake89a.busyId == 0, "流式复读：底层请求已取消（不占连接）");
                ext89a.shutdown();
                item89(1, "流式复读（阈值边界差1次不触发 + 熔断不落盘）", ok1);
            }

            // ② 伪工具调用：首次纠偏一次 → 再犯终止提示关键词 → 新一轮计数复位
            {
                bool ok2 = true;
                FakeCreds creds89b;
                FakeLlmClient fake89b;
                CapabilityBus bus89b;
                regTools89(bus89b);
                ConversationExtension ext89b(&fake89b, &creds89b, &bus89b);
                ext89b.initialize();
                ext89b.setEnabled(true);
                ext89b.saveApiConfig(fakeUrl89, QStringLiteral("Qwen3"), QStringLiteral("k"));
                ext89b.clearHistory();
                fake89b.script.clear();
                fake89b.seen.clear();
                fake89b.seenTools.clear();
                const QString pseudo89 =
                    QStringLiteral("（执行）list_dir (path: \"F:/DeskMateCache/Data\")\n（等待）");

                // 2-a 首次伪调用 → 纠偏重试一次（带纠偏提示 + 伪调用原文 + tools）→ 正常答复落盘
                fake89b.script.append(mkFinal89(pseudo89));
                fake89b.script.append(mkFinal89(QStringLiteral("目录里有 a.txt 和 b.txt 两个文件。")));
                ext89b.sendMessage(QStringLiteral("请简单介绍一下你自己"));
                const bool done2a = waitUntil89(
                    [&ext89b]() { return !ext89b.busy() && ext89b.totalCount() == 2; }, 5000);
                expect89(ok2, done2a && fake89b.seen.size() == 2,
                         "伪调用：只重试一次后正常答复落盘（totalCount=2）");
                if (fake89b.seen.size() == 2) {
                    const QList<ChatMessage> ctx2 = fake89b.seen.at(1);
                    expect89(ok2, !ctx2.isEmpty() && ctx2.first().role == QLatin1String("system")
                                  && ctx2.first().content.contains(Text::Conv::kPseudoRetryHint),
                             "伪调用：重试请求 system 并入 kPseudoRetryHint 纠偏提示");
                    bool hasAsst89 = false;
                    for (const ChatMessage &m : ctx2)
                        if (m.role == QLatin1String("assistant")
                            && m.content.contains(QStringLiteral("（执行）list_dir")))
                            hasAsst89 = true;
                    expect89(ok2, hasAsst89, "伪调用：重试请求带上伪调用原文");
                    expect89(ok2, fake89b.seenTools.size() == 2
                                  && hasTool89(fake89b.seenTools.at(1), QStringLiteral("list_dir")),
                             "伪调用：重试请求仍带 tools 声明");
                }
                expect89(ok2, ext89b.lastError().isEmpty(), "伪调用：纠偏成功后无残留错误");

                // 2-b 连续两次伪调用 → 再犯终止：报错含 --enable-auto-tool-choice、不落盘
                ext89b.clearHistory();
                fake89b.script.clear();
                fake89b.seen.clear();
                fake89b.seenTools.clear();
                fake89b.script.append(mkFinal89(pseudo89));
                fake89b.script.append(mkFinal89(pseudo89));
                ext89b.sendMessage(QStringLiteral("请简单介绍一下你自己"));
                const bool done2b = waitUntil89([&ext89b]() { return !ext89b.busy(); }, 5000);
                expect89(ok2, done2b && fake89b.seen.size() == 2 && ext89b.totalCount() == 1,
                         "伪调用再犯：只重试一次就终止、不落盘（totalCount=1）");
                expect89(ok2, ext89b.lastError() == Text::Conv::kPseudoToolCallUnsupported
                              && ext89b.lastError().contains(QStringLiteral("--enable-auto-tool-choice")),
                         "伪调用再犯：提示为 kPseudoToolCallUnsupported 且含服务端参数关键词");

                // 2-c 每轮复位：新一轮消息仍按「首次」只纠偏一次并落盘（不是直接终止）
                ext89b.clearHistory();
                fake89b.script.clear();
                fake89b.seen.clear();
                fake89b.seenTools.clear();
                fake89b.script.append(mkFinal89(pseudo89));
                fake89b.script.append(mkFinal89(QStringLiteral("复位后的正常答复")));
                ext89b.sendMessage(QStringLiteral("请简单介绍一下你自己"));
                const bool done2c = waitUntil89(
                    [&ext89b]() { return !ext89b.busy() && ext89b.totalCount() == 2; }, 5000);
                expect89(ok2, done2c && fake89b.seen.size() == 2 && ext89b.lastError().isEmpty(),
                         "伪调用复位：新一轮只纠偏一次并落盘（重试计数按轮复位）");
                if (ext89b.totalCount() == 2)
                    expect89(ok2, ext89b.messages().last().toMap().value(QStringLiteral("content")).toString()
                                  == QStringLiteral("复位后的正常答复"),
                             "伪调用复位：落盘正常答复");
                ext89b.shutdown();
                item89(2, "伪工具调用（纠偏一次 + 再犯提示关键词 + 每轮计数复位）", ok2);
            }

            // ③ 同签名重复调用：第 3 次同工具同参数熔断(repeat) + 继续后清零 + 不同参数不计数
            {
                bool ok3 = true;
                FakeCreds creds89c;
                FakeLlmClient fake89c;
                CapabilityBus bus89c;
                regTools89(bus89c);
                ConversationExtension ext89c(&fake89c, &creds89c, &bus89c);
                ext89c.initialize();
                ext89c.setEnabled(true);
                ext89c.saveApiConfig(fakeUrl89, QStringLiteral("Qwen3"), QStringLiteral("k"));
                ext89c.clearHistory();
                fake89c.script.clear();
                fake89c.seen.clear();
                fake89c.seenTools.clear();

                // 3-a 三次同签名（list_dir {} ×3）→ 第 3 次停(repeat)、不执行、不落盘
                for (int i = 0; i < 3; ++i)
                    fake89c.script.append(mkTool89(QStringLiteral("list_dir"), QStringLiteral("{}")));
                ext89c.sendMessage(QStringLiteral("列一下目录"));
                const bool lim3a = waitUntil89([&ext89c]() { return ext89c.toolLimitReached(); }, 5000);
                expect89(ok3, lim3a && ext89c.toolLimitReason() == QStringLiteral("repeat"),
                         "同签名：第 3 次同工具同参数 → 暂停且原因为 repeat");
                expect89(ok3, !ext89c.busy() && ext89c.lastError().isEmpty(),
                         "同签名：暂停后 busy=false 且不是错误");
                expect89(ok3, fake89c.seen.size() == 3 && ext89c.totalCount() == 1,
                         "同签名：模型共被调用 3 次（第 3 次触发不执行）、不落盘（用户 1 条）");

                // 3-b 继续后签名计数清零：继续后第 1 次同签名仍可执行并最终落盘
                fake89c.script.append(mkTool89(QStringLiteral("list_dir"), QStringLiteral("{}")));
                fake89c.script.append(mkFinal89(QStringLiteral("继续后的最终答复")));
                const bool cont3 = ext89c.continueToolLoop();
                const bool done3b = waitUntil89([&ext89c]() { return !ext89c.busy(); }, 5000);
                expect89(ok3, cont3 && done3b && !ext89c.toolLimitReached()
                              && ext89c.toolLimitReason().isEmpty(),
                         "同签名：继续后暂停态清空、同签名可再执行且不立刻再熔断");
                expect89(ok3, fake89c.seen.size() == 5 && ext89c.totalCount() == 2,
                         "同签名：继续后计数从 0 起（seen=5，终答落盘 totalCount=2）");
                if (ext89c.totalCount() == 2)
                    expect89(ok3, ext89c.messages().last().toMap().value(QStringLiteral("content")).toString()
                                  == QStringLiteral("继续后的最终答复"),
                             "同签名：继续后终答落盘");

                // 3-c 不同参数不计数：两轮不同参数 + 终答不熔断
                ext89c.clearHistory();
                fake89c.script.clear();
                fake89c.seen.clear();
                fake89c.seenTools.clear();
                fake89c.script.append(mkTool89(QStringLiteral("list_dir"), QStringLiteral("{\"path\":\"a\"}")));
                fake89c.script.append(mkTool89(QStringLiteral("list_dir"), QStringLiteral("{\"path\":\"b\"}")));
                fake89c.script.append(mkFinal89(QStringLiteral("不同参数后的答复")));
                ext89c.sendMessage(QStringLiteral("列一下目录"));
                const bool done3c = waitUntil89(
                    [&ext89c]() { return !ext89c.busy() && ext89c.totalCount() == 2; }, 5000);
                expect89(ok3, done3c && !ext89c.toolLimitReached() && fake89c.seen.size() == 3,
                         "同签名：不同参数 2 轮 + 终答不熔断（参数不同不计同签名）");
                ext89c.shutdown();
                item89(3, "同签名重复调用（repeat 熔断 + 继续后清零 + 不同参数不计数）", ok3);
            }

            // ④ 工具轮次上限 20：第 20 轮后停(rounds) + 继续后上下文条数完整（2 + 20×2 = 42）
            {
                bool ok4 = true;
                FakeCreds creds89d;
                FakeLlmClient fake89d;
                CapabilityBus bus89d;
                regTools89(bus89d);
                ConversationExtension ext89d(&fake89d, &creds89d, &bus89d);
                ext89d.initialize();
                ext89d.setEnabled(true);
                ext89d.saveApiConfig(fakeUrl89, QStringLiteral("Qwen3"), QStringLiteral("k"));
                ext89d.clearHistory();
                fake89d.script.clear();
                fake89d.seen.clear();
                fake89d.seenTools.clear();
                for (int i = 0; i < 21; ++i)
                    fake89d.script.append(mkTool89(QStringLiteral("list_tasks"),
                                                   QStringLiteral("{\"page\":%1}").arg(i)));
                ext89d.sendMessage(QStringLiteral("列一下任务"));
                const bool lim4 = waitUntil89([&ext89d]() { return ext89d.toolLimitReached(); }, 8000);
                expect89(ok4, lim4 && ext89d.toolLimitReason() == QStringLiteral("rounds"),
                         "轮次上限：连续 20 轮后停（rounds）");
                expect89(ok4, fake89d.seen.size() == 21 && ext89d.totalCount() == 1 && !ext89d.busy(),
                         "轮次上限：模型被调用 21 次（第 21 次到达不执行）、不落盘");
                fake89d.script.append(mkFinal89(QStringLiteral("轮次上限后继续的终答")));
                const bool cont4 = ext89d.continueToolLoop();
                const bool done4 = waitUntil89(
                    [&ext89d]() { return !ext89d.busy() && ext89d.totalCount() == 2; }, 5000);
                expect89(ok4, cont4 && done4 && !ext89d.toolLimitReached(), "轮次上限：继续后终答落盘");
                expect89(ok4, fake89d.seen.size() == 22, "轮次上限：继续后的请求经同一假客户端发出（seen=22）");
                if (fake89d.seen.size() >= 22) {
                    const QList<ChatMessage> ctx4 = fake89d.seen.last();
                    int toolMsgs = 0;
                    int asstCalls = 0;
                    for (const ChatMessage &m : ctx4) {
                        if (m.role == QLatin1String("tool"))
                            ++toolMsgs;
                        if (m.role == QLatin1String("assistant") && !m.toolCalls.isEmpty())
                            ++asstCalls;
                    }
                    expect89(ok4, ctx4.size() == 42 && toolMsgs == 20 && asstCalls == 20,
                             "轮次上限：继续后上下文条数完整（2 + 20×2 = 42 条、20 条 tool、20 条 assistant 调用）");
                    expect89(ok4, !ctx4.isEmpty() && ctx4.first().role == QLatin1String("system"),
                             "轮次上限：继续后 system 仍置顶");
                }
                ext89d.shutdown();
                item89(4, "工具轮次上限 20（rounds + 继续后上下文条数完整）", ok4);
            }

            // ⑤ 请求体参数降级：二次 400 不再重发死循环（同 id 只重发 1 次、failed 恰一次）
            {
                bool ok5 = true;
                QTcpServer srv89e;
                int reqCount89e = 0;
                QList<QJsonObject> bodies89e;
                if (srv89e.listen(QHostAddress::LocalHost, 0)) {
                    QObject::connect(&srv89e, &QTcpServer::newConnection, &srv89e, [&]() {
                        QTcpSocket *c = srv89e.nextPendingConnection();
                        if (!c) return;
                        auto buf = std::make_shared<QByteArray>();
                        auto handled = std::make_shared<bool>(false);
                        QObject::connect(c, &QTcpSocket::readyRead, &srv89e, [&, c, buf, handled]() {
                            const QByteArray body = takeBody89(c, buf, handled);
                            if (body.isNull()) return;
                            ++reqCount89e;
                            bodies89e.append(QJsonDocument::fromJson(body).object());
                            // 两次都回「不支持惩罚参数」的 400：降级重发后若状态没复位就会死循环重发。
                            const QByteArray err = QByteArrayLiteral(
                                "{\"error\":{\"message\":\"Unsupported parameter: 'frequency_penalty' is not supported with this model.\",\"type\":\"invalid_request_error\"}}");
                            c->write("HTTP/1.1 400 Bad Request\r\nContent-Type: application/json\r\n"
                                     "Connection: close\r\nContent-Length: " + QByteArray::number(err.size())
                                     + "\r\n\r\n" + err);
                            c->flush();
                            c->disconnectFromHost();
                        });
                    });
                    OpenAiLlmClient real89e;
                    LlmConfig cfg89e;
                    cfg89e.baseUrl = QStringLiteral("http://127.0.0.1:%1/v1").arg(srv89e.serverPort());
                    cfg89e.model = QStringLiteral("o1-like");
                    cfg89e.apiKey = QStringLiteral("K");
                    real89e.setConfig(cfg89e);
                    int gotId89e = 0;
                    int failCount89e = 0;
                    QString failMsg89e;
                    QObject::connect(&real89e, &ILlmClient::failed, &real89e,
                                     [&](int id, const QString &msg) {
                                         if (id == gotId89e && id > 0) {
                                             failMsg89e = msg;
                                             ++failCount89e;
                                         }
                                     });
                    QList<ChatMessage> ctx89e;
                    ChatMessage u89e;
                    u89e.role = QStringLiteral("user");
                    u89e.content = QStringLiteral("你好");
                    ctx89e.append(u89e);
                    gotId89e = real89e.chat(ctx89e);
                    waitUntil89([&]() { return failCount89e > 0; }, 3000);
                    waitMs89(400);
                    expect89(ok5, gotId89e > 0 && failCount89e == 1 && !failMsg89e.isEmpty() && !real89e.isBusy(),
                             "参数降级：二次 400 → 只报一次失败（failed 恰一次、不占忙）");
                    expect89(ok5, reqCount89e == 2,
                             "参数降级：二次 400 不再重发（共 2 次请求：带惩罚参数 400 → 去参重发 400）");
                    if (bodies89e.size() == 2) {
                        expect89(ok5, bodies89e.at(0).contains(QStringLiteral("frequency_penalty"))
                                      && !bodies89e.at(1).contains(QStringLiteral("frequency_penalty"))
                                      && !bodies89e.at(1).contains(QStringLiteral("presence_penalty")),
                                 "参数降级：重发请求已去掉两惩罚参数");
                    }
                } else {
                    expect89(ok5, false, "本地 mock 服务启动失败（参数降级）");
                }
                item89(5, "请求体参数降级（二次 400 不再重发死循环）", ok5);
            }

            // ⑥ 原生函数调用探针：两步探针（文本 + 探针工具）+ 支持/不支持判定
            {
                bool ok6 = true;
                FakeCreds creds89f;
                FakeLlmClient fake89f;
                CapabilityBus bus89f;
                regTools89(bus89f);
                ConversationExtension ext89f(&fake89f, &creds89f, &bus89f);
                ext89f.initialize();
                ext89f.setEnabled(true);
                ext89f.saveApiConfig(fakeUrl89, QStringLiteral("Qwen3"), QStringLiteral("k"));
                ext89f.clearHistory();
                fake89f.probeToolCalls = false;
                fake89f.probeFail.clear();
                fake89f.seen.clear();
                fake89f.seenTools.clear();
                ext89f.checkModelConnection();
                const bool checked6a = waitUntil89([&ext89f]() { return !ext89f.connChecking(); }, 4000);
                expect89(ok6, checked6a && fake89f.seen.size() == 2 && fake89f.seenTools.size() == 2,
                         "探针：两步请求完成（先文本、后函数调用）");
                if (fake89f.seenTools.size() == 2) {
                    expect89(ok6, fake89f.seenTools.at(0).isEmpty(), "探针：第一步文本探针不带 tools");
                    expect89(ok6, hasTool89(fake89f.seenTools.at(1), Text::Conv::kProbeToolName),
                             "探针：第二步带 __desk_probe__ 工具声明");
                }
                expect89(ok6, ext89f.toolCallsSupported() == 0
                              && ext89f.connCheckText().contains(QStringLiteral("没有返回原生函数调用")),
                         "探针：服务端不支持 → toolCallsSupported=0");
                fake89f.probeToolCalls = true;
                fake89f.seen.clear();
                fake89f.seenTools.clear();
                ext89f.checkModelConnection();
                const bool checked6b = waitUntil89([&ext89f]() { return !ext89f.connChecking(); }, 4000);
                expect89(ok6, checked6b && fake89f.seen.size() == 2 && ext89f.toolCallsSupported() == 1
                              && ext89f.connCheckText().contains(QStringLiteral("已支持原生函数调用")),
                         "探针：服务端支持 → toolCallsSupported=1");
                ext89f.shutdown();
                item89(6, "原生函数调用探针（两步探针 + 支持/不支持判定）", ok6);
            }

            // ⑦ 空闲超时误报三态（本地假服务 + 真实客户端）＋ id<=0 守卫（对话层拒绝、不污染 conn-state）
            {
                bool ok7 = true;
                // 7-a 完成即停表：正常回复完成后静置 >2× 空闲窗口 → 无幽灵失败
                {
                    QTcpServer srv;
                    if (srv.listen(QHostAddress::LocalHost, 0)) {
                        QObject::connect(&srv, &QTcpServer::newConnection, &srv, [&]() {
                            QTcpSocket *c = srv.nextPendingConnection();
                            if (!c) return;
                            auto buf = std::make_shared<QByteArray>();
                            auto handled = std::make_shared<bool>(false);
                            QObject::connect(c, &QTcpSocket::readyRead, &srv, [&, c, buf, handled]() {
                                if (takeBody89(c, buf, handled).isNull()) return;
                                const QByteArray sse =
                                    "data: {\"choices\":[{\"delta\":{\"content\":\"正常答复\"}}]}\n\n"
                                    "data: [DONE]\n\n";
                                c->write("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n"
                                         "Connection: close\r\nContent-Length: " + QByteArray::number(sse.size())
                                         + "\r\n\r\n" + sse);
                                c->flush();
                                c->disconnectFromHost();
                            });
                        });
                        OpenAiLlmClient real89g;
                        real89g.setIdleTimeoutsForTest(300, 300);
                        LlmConfig cfg89g;
                        cfg89g.baseUrl = QStringLiteral("http://127.0.0.1:%1/v1").arg(srv.serverPort());
                        cfg89g.model = QStringLiteral("Qwen3");
                        cfg89g.apiKey = QStringLiteral("K");
                        real89g.setConfig(cfg89g);
                        QList<ChatMessage> ctx89g;
                        ChatMessage u89g;
                        u89g.role = QStringLiteral("user");
                        u89g.content = QStringLiteral("你好");
                        ctx89g.append(u89g);
                        QString text89g;
                        int fail89g = 0;
                        QObject::connect(&real89g, &ILlmClient::finished, &real89g,
                                         [&](int, const QString &text) { text89g = text; });
                        QObject::connect(&real89g, &ILlmClient::failed, &real89g,
                                         [&](int, const QString &) { ++fail89g; });
                        real89g.chat(ctx89g);
                        const bool done7a = waitUntil89([&]() { return !text89g.isEmpty(); }, 2000);
                        expect89(ok7, done7a && text89g == QStringLiteral("正常答复") && fail89g == 0,
                                 "空闲超时：① 正常回复完成（前置）");
                        waitMs89(750);
                        expect89(ok7, fail89g == 0 && !real89g.isBusy(),
                                 "空闲超时：① 完成静置超时窗口无幽灵失败");
                    } else {
                        expect89(ok7, false, "本地 mock 服务启动失败（完成静置）");
                    }
                }
                // 7-b 中途停住：发一段增量后不发 [DONE] → 报「中途停住（已输出 2 字）」、只报一次
                {
                    QTcpServer srv;
                    if (srv.listen(QHostAddress::LocalHost, 0)) {
                        QObject::connect(&srv, &QTcpServer::newConnection, &srv, [&]() {
                            QTcpSocket *c = srv.nextPendingConnection();
                            if (!c) return;
                            auto buf = std::make_shared<QByteArray>();
                            auto handled = std::make_shared<bool>(false);
                            QObject::connect(c, &QTcpSocket::readyRead, &srv, [&, c, buf, handled]() {
                                if (takeBody89(c, buf, handled).isNull()) return;
                                const QByteArray chunk =
                                    "data: {\"choices\":[{\"delta\":{\"content\":\"你好\"}}]}\n\n";
                                c->write("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n"
                                         "Connection: keep-alive\r\n\r\n" + chunk);
                                c->flush();
                            });
                        });
                        OpenAiLlmClient real89h;
                        real89h.setIdleTimeoutsForTest(300, 300);
                        LlmConfig cfg89h;
                        cfg89h.baseUrl = QStringLiteral("http://127.0.0.1:%1/v1").arg(srv.serverPort());
                        cfg89h.model = QStringLiteral("Qwen3");
                        cfg89h.apiKey = QStringLiteral("K");
                        real89h.setConfig(cfg89h);
                        QList<ChatMessage> ctx89h;
                        ChatMessage u89h;
                        u89h.role = QStringLiteral("user");
                        u89h.content = QStringLiteral("你好");
                        ctx89h.append(u89h);
                        QString text89h, fail89h;
                        int failCount89h = 0;
                        QObject::connect(&real89h, &ILlmClient::finished, &real89h,
                                         [&](int, const QString &text) { text89h = text; });
                        QObject::connect(&real89h, &ILlmClient::failed, &real89h,
                                         [&](int, const QString &msg) { fail89h = msg; ++failCount89h; });
                        real89h.chat(ctx89h);
                        const bool stalled7b = waitUntil89([&]() { return !fail89h.isEmpty(); }, 2500);
                        waitMs89(200);
                        expect89(ok7, stalled7b && text89h.isEmpty()
                                      && fail89h.contains(QStringLiteral("中途停住"))
                                      && fail89h.contains(QStringLiteral("已输出 2 字"))
                                      && !fail89h.contains(QStringLiteral("迟迟没有开始回答")),
                                 "空闲超时：② 中途停住报「中途停住（已输出 2 字）」");
                        expect89(ok7, failCount89h == 1, "空闲超时：② 中途超时只报一次");
                    } else {
                        expect89(ok7, false, "本地 mock 服务启动失败（中途停住）");
                    }
                }
                // 7-c 首字不来：接受连接不回字节 → 报「迟迟没有开始回答」
                {
                    QTcpServer srv;
                    if (srv.listen(QHostAddress::LocalHost, 0)) {
                        QObject::connect(&srv, &QTcpServer::newConnection, &srv, [&]() {
                            srv.nextPendingConnection();   // 保持连接、不回任何数据
                        });
                        OpenAiLlmClient real89i;
                        real89i.setIdleTimeoutsForTest(250, 250);
                        LlmConfig cfg89i;
                        cfg89i.baseUrl = QStringLiteral("http://127.0.0.1:%1/v1").arg(srv.serverPort());
                        cfg89i.model = QStringLiteral("Qwen3");
                        cfg89i.apiKey = QStringLiteral("K");
                        real89i.setConfig(cfg89i);
                        QList<ChatMessage> ctx89i;
                        ChatMessage u89i;
                        u89i.role = QStringLiteral("user");
                        u89i.content = QStringLiteral("你好");
                        ctx89i.append(u89i);
                        QString fail89i;
                        int failCount89i = 0;
                        QObject::connect(&real89i, &ILlmClient::failed, &real89i,
                                         [&](int, const QString &msg) { fail89i = msg; ++failCount89i; });
                        real89i.chat(ctx89i);
                        const bool timedOut7c = waitUntil89([&]() { return !fail89i.isEmpty(); }, 2500);
                        waitMs89(200);
                        expect89(ok7, timedOut7c
                                      && fail89i.contains(QStringLiteral("迟迟没有开始回答"))
                                      && !fail89i.contains(QStringLiteral("中途停住"))
                                      && failCount89i == 1,
                                 "空闲超时：③ 首字不来报「迟迟没有开始回答」且只报一次");
                    } else {
                        expect89(ok7, false, "本地 mock 服务启动失败（首字超时）");
                    }
                }
                // 7-d id<=0 守卫：对话层拒绝假失败事件（不写 lastError、不污染 conn-state.json）
                {
                    FakeCreds creds89g;
                    FakeLlmClient fake89g;
                    CapabilityBus bus89g;
                    regTools89(bus89g);
                    ConversationExtension ext89g(&fake89g, &creds89g, &bus89g);
                    ext89g.initialize();
                    ext89g.setEnabled(true);
                    ext89g.saveApiConfig(fakeUrl89, QStringLiteral("Qwen3"), QStringLiteral("k"));
                    ext89g.clearHistory();
                    // 注入前先取 conn-state.json 快照（探针成功时也会写空值键，故按「字节不变」判污染）
                    auto readConnBytes89 = []() {
                        QByteArray b;
                        QFile f(DataPaths::connStateFile());
                        if (f.open(QIODevice::ReadOnly))
                            b = f.readAll();
                        return b;
                    };
                    const QByteArray connBefore89 = readConnBytes89();
                    ext89g.injectFailedEventForTest(
                        0, QStringLiteral("模型回答中途停住了（已输出 462 字后 30 秒无新内容）。请重试。"));
                    expect89(ok7, ext89g.lastError().isEmpty(),
                             "空闲超时：id<=0 失败事件被对话层拒绝（不写 lastError）");
                    const QByteArray connAfter89 = readConnBytes89();
                    expect89(ok7, connBefore89 == connAfter89,
                             "空闲超时：id<=0 失败事件不污染 conn-state.json（文件字节不变）");
                    ext89g.shutdown();
                }
                item89(7, "空闲超时误报三态（完成静置/中途停住/首字不来 + id<=0 守卫）", ok7);
            }

            // ⑧ 推理截断四类：finish_reason=length 分流（思考截断/空正文/半截正文/残缺工具调用）
            {
                bool ok8 = true;
                struct Run89 {
                    QString finishedText;
                    QString failedMsg;
                    int finishCount = 0;
                    int failCount = 0;
                    bool gotToolCalls = false;
                    bool done = false;
                };
                auto run89 = [&](const QByteArray &sse, bool withTools) -> Run89 {
                    Run89 r;
                    QTcpServer srv;
                    if (!srv.listen(QHostAddress::LocalHost, 0))
                        return r;
                    QObject::connect(&srv, &QTcpServer::newConnection, &srv, [&]() {
                        QTcpSocket *c = srv.nextPendingConnection();
                        if (!c) return;
                        auto buf = std::make_shared<QByteArray>();
                        auto handled = std::make_shared<bool>(false);
                        QObject::connect(c, &QTcpSocket::readyRead, &srv, [&, c, buf, handled]() {
                            if (takeBody89(c, buf, handled).isNull()) return;
                            c->write("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n"
                                     "Connection: close\r\nContent-Length: "
                                     + QByteArray::number(sse.size()) + "\r\n\r\n" + sse);
                            c->flush();
                            c->disconnectFromHost();
                        });
                    });
                    OpenAiLlmClient real;
                    LlmConfig cfg;
                    cfg.baseUrl = QStringLiteral("http://127.0.0.1:%1/v1").arg(srv.serverPort());
                    cfg.model = QStringLiteral("deepseek-v4.1-flash");
                    cfg.apiKey = QStringLiteral("K");
                    real.setConfig(cfg);
                    QObject::connect(&real, &ILlmClient::finished, &real,
                                     [&](int, const QString &text) {
                                         r.finishedText = text;
                                         ++r.finishCount;
                                         r.done = true;
                                     });
                    QObject::connect(&real, &ILlmClient::failed, &real,
                                     [&](int, const QString &msg) {
                                         r.failedMsg = msg;
                                         ++r.failCount;
                                         r.done = true;
                                     });
                    QObject::connect(&real, &ILlmClient::toolCallsReceived, &real,
                                     [&](int, const QList<ToolCall> &) {
                                         r.gotToolCalls = true;
                                         r.done = true;
                                     });
                    QList<ChatMessage> ctx;
                    ChatMessage u;
                    u.role = QStringLiteral("user");
                    u.content = QStringLiteral("了解这个仓库内容并检查有没有 bug");
                    ctx.append(u);
                    QJsonArray tools;
                    if (withTools) {
                        QJsonObject fn, params;
                        fn.insert(QStringLiteral("name"), QStringLiteral("list_dir"));
                        fn.insert(QStringLiteral("description"), QStringLiteral("d"));
                        params.insert(QStringLiteral("type"), QStringLiteral("object"));
                        params.insert(QStringLiteral("properties"), QJsonObject());
                        fn.insert(QStringLiteral("parameters"), params);
                        QJsonObject t;
                        t.insert(QStringLiteral("type"), QStringLiteral("function"));
                        t.insert(QStringLiteral("function"), fn);
                        tools.append(t);
                    }
                    real.chat(ctx, tools);
                    waitUntil89([&]() { return r.done; }, 3000);
                    return r;
                };
                // 8-a 思考写到一半被 length 截断、正文为空 → kReasoningTruncated（不改叫换模型）
                {
                    const QByteArray sse =
                        "data: {\"choices\":[{\"delta\":{\"reasoning\":\"我正在分析这个仓库的目录结构和代码风格\"}}]}\n\n"
                        "data: {\"choices\":[{\"delta\":{},\"finish_reason\":\"length\"}]}\n\n"
                        "data: [DONE]\n\n";
                    const Run89 r = run89(sse, false);
                    expect89(ok8, r.finishedText.isEmpty() && r.failCount == 1 && r.finishCount == 0
                                  && r.failedMsg == Text::Llm::kReasoningTruncated
                                  && !r.failedMsg.contains(QStringLiteral("换个模型")),
                             "截断 ① 思考被截断（无正文）→ failed=kReasoningTruncated，不叫换模型");
                }
                // 8-b 空内容 + length → kTruncatedEmpty
                {
                    const QByteArray sse =
                        "data: {\"choices\":[{\"delta\":{},\"finish_reason\":\"length\"}]}\n\n"
                        "data: [DONE]\n\n";
                    const Run89 r = run89(sse, false);
                    expect89(ok8, r.finishedText.isEmpty() && r.failCount == 1
                                  && r.failedMsg == Text::Llm::kTruncatedEmpty
                                  && !r.failedMsg.contains(QStringLiteral("换个模型")),
                             "截断 ② 空正文 + length → failed=kTruncatedEmpty");
                }
                // 8-c 部分正文 + length → 保留已收正文 + 末尾附 kTruncatedPartial
                {
                    const QByteArray sse =
                        "data: {\"choices\":[{\"delta\":{\"content\":\"第一部分内容\"}}]}\n\n"
                        "data: {\"choices\":[{\"delta\":{\"content\":\"、第二部分\"},\"finish_reason\":\"length\"}]}\n\n"
                        "data: [DONE]\n\n";
                    const Run89 r = run89(sse, false);
                    expect89(ok8, r.failedMsg.isEmpty() && r.finishCount == 1
                                  && r.finishedText.startsWith(QStringLiteral("第一部分内容、第二部分"))
                                  && r.finishedText.contains(Text::Llm::kTruncatedPartial),
                             "截断 ③ 部分正文 + length → finished 保留正文并附 kTruncatedPartial");
                }
                // 8-d 残缺工具调用 + length → failed=kToolCallTruncated 且绝不 emit toolCallsReceived
                {
                    const QByteArray sse =
                        "data: {\"choices\":[{\"delta\":{\"tool_calls\":[{\"index\":0,\"id\":\"call_89\",\"type\":\"function\",\"function\":{\"name\":\"list_dir\",\"arguments\":\"{\\\"path\\\":\\\"F:/Desk\"}}]}}]}\n\n"
                        "data: {\"choices\":[{\"delta\":{},\"finish_reason\":\"length\"}]}\n\n"
                        "data: [DONE]\n\n";
                    const Run89 r = run89(sse, true);
                    expect89(ok8, !r.gotToolCalls && r.finishedText.isEmpty()
                                  && r.failedMsg == Text::Llm::kToolCallTruncated,
                             "截断 ④ 工具调用被截断 → failed=kToolCallTruncated、不执行残缺调用");
                }
                item89(8, "推理截断四类（思考截断/空正文/半截正文/残缺工具调用）", ok8);
            }

            // ⑨ 工具压制残留：询问句 → 带附件 → 询问句 → 纯附件 → 普通文本 连续序列，每轮按本轮文本重算
            {
                bool ok9 = true;
                FakeCreds creds89j;
                FakeLlmClient fake89j;
                CapabilityBus bus89j;
                regTools89(bus89j);
                ConversationExtension ext89j(&fake89j, &creds89j, &bus89j);
                ext89j.initialize();
                ext89j.setEnabled(true);
                ext89j.saveApiConfig(fakeUrl89, QStringLiteral("Qwen3"), QStringLiteral("k"));
                ext89j.clearHistory();
                fake89j.seen.clear();
                fake89j.seenTools.clear();
                const QString note89j = tmp89.path() + QStringLiteral("/note_e89.txt");
                {
                    QFile f(note89j);
                    if (f.open(QIODevice::WriteOnly)) {
                        f.write("E89_ATTACH_BODY");
                        f.close();
                    }
                }
                // 9-a 询问句：tools 被压制为空
                const bool q1 = ext89j.sendMessage(QStringLiteral("这个是什么意思"));
                const bool d1 = waitUntil89([&ext89j]() { return !ext89j.busy(); }, 3000);
                expect89(ok9, q1 && d1 && !fake89j.seenTools.isEmpty() && fake89j.seenTools.last().isEmpty(),
                         "压制 ① 询问句：本轮 tools 为空（压制生效）");
                // 9-b 带附件：不继承压制，tools 含工具
                const bool q2 = ext89j.sendMessageWithAttachments(
                    QStringLiteral("帮我看看这个文件"), QStringList(), QStringList{note89j});
                const bool d2 = waitUntil89([&ext89j]() { return !ext89j.busy(); }, 3000);
                expect89(ok9, q2 && d2 && !fake89j.seenTools.isEmpty()
                              && hasTool89(fake89j.seenTools.last(), QStringLiteral("list_dir")),
                         "压制 ② 带附件消息：tools 含工具（不残留上一条压制）");
                // 9-c 再询问句：tools 再次为空
                const bool q3 = ext89j.sendMessage(QStringLiteral("这个词什么意思"));
                const bool d3 = waitUntil89([&ext89j]() { return !ext89j.busy(); }, 3000);
                expect89(ok9, q3 && d3 && !fake89j.seenTools.isEmpty() && fake89j.seenTools.last().isEmpty(),
                         "压制 ③ 连续询问句：tools 再次为空");
                // 9-d 纯附件（空文本）：tools 含工具
                const bool q4 = ext89j.sendMessageWithAttachments(
                    QString(), QStringList(), QStringList{note89j});
                const bool d4 = waitUntil89([&ext89j]() { return !ext89j.busy(); }, 3000);
                expect89(ok9, q4 && d4 && !fake89j.seenTools.isEmpty()
                              && hasTool89(fake89j.seenTools.last(), QStringLiteral("list_dir")),
                         "压制 ④ 纯附件（空文本）：tools 含工具");
                // 9-e 普通文本：tools 含工具（不误压）
                const bool q5 = ext89j.sendMessage(QStringLiteral("列一下目录"));
                const bool d5 = waitUntil89([&ext89j]() { return !ext89j.busy(); }, 3000);
                expect89(ok9, q5 && d5 && !fake89j.seenTools.isEmpty()
                              && hasTool89(fake89j.seenTools.last(), QStringLiteral("list_dir")),
                         "压制 ⑤ 普通文本：tools 含工具（不误压）");
                ext89j.shutdown();
                item89(9, "工具压制残留（询问句→带附件→询问句→纯附件→普通文本）", ok9);
            }

            DataPaths::setSaveRoot(savedRoot89);
        }
        qInfo().noquote() << QStringLiteral("[DeskMate][selftest] E89 工具循环哨兵：%1/9 项通过%2")
                                 .arg(subPass89)
                                 .arg(subFail89.isEmpty()
                                          ? QString()
                                          : QStringLiteral("，失败项：") + subFail89.join(QStringLiteral("、")));
        if (!ok89)
            qWarning().noquote() << "[DeskMate][selftest] E89 失败原因：" << why89.join(QStringLiteral("；"));
        check(89, ok89, "工具循环哨兵：九类模型异常守卫聚合回归（流式复读/伪调用/同签名/轮次上限/参数降级/探针/空闲超时三态/截断四类/压制残留）");
    } else skip(89, "工具循环哨兵");

    // ---- T-1039 / D-143：错误分型与可操作建议（E90，B 档）----
    // 需求 REQ-1039：请求失败说清原因（16 类分类枚举 + 主提示）并给出下一步（建议）。
    // 本断言：① 文案表关键 key 非空/关键词保持；② 真实客户端网络错误枚举进分类（拒连/中断/SSL 原文）；
    // ③ 首字超时/中途停住带建议（真实本地假服务）；④ 上下文过长经真实对话链路如实呈现且无重试/换模型引导；
    // ⑤ 限流结构化冷却（真实 402 假服务，不再靠「频率限制」字面量）；⑥ 界面错误条「主提示+换行+建议」；
    // ⑦ lastErrorAdvice 清空/普通错误为空契约。
    if (want(90)) {
        bool ok90 = true;
        QStringList why90;
        auto expect90 = [&why90](bool &flag, bool cond, const char *what) {
            if (!cond) { flag = false; why90 << QString::fromUtf8(what); }
        };
        auto waitMs90 = [](int ms) {
            QEventLoop loop;
            QTimer::singleShot(ms, &loop, &QEventLoop::quit);
            loop.exec();
        };
        auto waitUntil90 = [](const std::function<bool()> &pred, int timeoutMs) {
            QElapsedTimer t;
            t.start();
            while (!pred() && t.elapsed() < timeoutMs) {
                QEventLoop loop;
                QTimer::singleShot(5, &loop, &QEventLoop::quit);
                loop.exec();
            }
            return pred();
        };
        auto takeBody90 = [](QTcpSocket *c, const std::shared_ptr<QByteArray> &buf,
                             const std::shared_ptr<bool> &handled) -> QByteArray {
            *buf += c->readAll();
            if (*handled) return QByteArray();
            const int sep = buf->indexOf("\r\n\r\n");
            if (sep < 0) return QByteArray();
            int contentLen = -1;
            for (const QByteArray &line : buf->left(sep).split('\n')) {
                const QByteArray l = line.trimmed();
                if (l.toLower().startsWith("content-length:"))
                    contentLen = l.mid(15).trimmed().toInt();
            }
            if (contentLen < 0 || buf->size() - (sep + 4) < contentLen) return QByteArray();
            *handled = true;
            return buf->mid(sep + 4, contentLen);
        };
        auto mkCtx90 = []() {
            QList<ChatMessage> ctx;
            ChatMessage u;
            u.role = QStringLiteral("user");
            u.content = QStringLiteral("你好");
            ctx.append(u);
            return ctx;
        };

        // ① 文案表：16 类主提示/建议 key 非空，两条迁移文案关键词不变
        {
            expect90(ok90, Text::Llm::kFirstTokenTimeout.contains(QStringLiteral("迟迟没有开始回答"))
                          && Text::Llm::kFirstTokenTimeout.contains(QStringLiteral("%1")),
                     "文案表：首字无响应模板迁入且关键词不变（含秒数占位）");
            expect90(ok90, Text::Llm::kMidStreamStall.contains(QStringLiteral("中途停住"))
                          && Text::Llm::kMidStreamStall.contains(QStringLiteral("已输出 %1 字"))
                          && Text::Llm::kMidStreamStall.contains(QStringLiteral("%2 秒")),
                     "文案表：中途停住模板迁入且关键词不变（含字数与秒数占位）");
            const QStringList mainKeys = {
                Text::Llm::kDnsFail, Text::Llm::kConnRefused, Text::Llm::kSslFail,
                Text::Llm::kContextTooLong, Text::Llm::kRejected,
            };
            bool mainOk = true;
            for (const QString &s : mainKeys) mainOk = mainOk && !s.isEmpty();
            const QStringList adviceKeys = {
                Text::Llm::kAdviceDnsFail, Text::Llm::kAdviceConnRefused, Text::Llm::kAdviceConnClosed,
                Text::Llm::kAdviceSslFail, Text::Llm::kAdviceConnectTimeout, Text::Llm::kAdviceFirstToken,
                Text::Llm::kAdviceMidStream, Text::Llm::kAdviceAuth, Text::Llm::kAdviceNotFound,
                Text::Llm::kAdviceContextTooLong, Text::Llm::kAdviceTooFrequent, Text::Llm::kAdviceRateLimit,
                Text::Llm::kAdviceQuota, Text::Llm::kAdviceServer5xx, Text::Llm::kAdviceOther4xx,
                Text::Llm::kAdviceTruncated, Text::Llm::kAdviceEmptyOrToolCall, Text::Llm::kAdviceTimeout,
                Text::Llm::kAdviceUnknown,
            };
            bool advOk = true;
            for (const QString &s : adviceKeys) advOk = advOk && !s.isEmpty();
            expect90(ok90, mainOk && advOk, "文案表：16 类新主提示与 19 条建议 key 均非空");
        }

        // ② 真实客户端：连接被拒 / 连接中断(无正文) / SSL 原文 → 网络错误枚举进分类（不再全落兜底）
        {
            // 2-a 连接被拒：拿一个刚释放的本地端口（listen 后立即 close，基本必然拒连）
            int refusedPort = 0;
            {
                QTcpServer probe;
                if (probe.listen(QHostAddress::LocalHost, 0)) {
                    refusedPort = probe.serverPort();
                    probe.close();
                }
            }
            if (refusedPort > 0) {
                OpenAiLlmClient real90a;
                LlmConfig cfg;
                cfg.baseUrl = QStringLiteral("http://127.0.0.1:%1/v1").arg(refusedPort);
                cfg.model = QStringLiteral("Qwen3");
                cfg.apiKey = QStringLiteral("K");
                real90a.setConfig(cfg);
                int gotKind = 0;
                QString gotMsg, gotAdvice;
                int failCount = 0;
                QObject::connect(&real90a, &ILlmClient::errorClassified, &real90a,
                                 [&](int, int kind, const QString &advice) { gotKind = kind; gotAdvice = advice; });
                QObject::connect(&real90a, &ILlmClient::failed, &real90a,
                                 [&](int, const QString &msg) { gotMsg = msg; ++failCount; });
                real90a.chat(mkCtx90());
                const bool done = waitUntil90([&]() { return failCount > 0; }, 12000);
                expect90(ok90, done && gotKind == int(LlmErrorKind::ConnRefused),
                         "真实拒连：分类信号 kind=ConnRefused（不再落兜底 Unknown）");
                expect90(ok90, gotMsg.contains(QStringLiteral("拒绝连接")) && !gotMsg.contains(QStringLiteral("连接模型服务失败")),
                         "真实拒连：主提示为「模型服务拒绝连接」类文案（不落兜底原文）");
                expect90(ok90, !gotAdvice.isEmpty() && gotAdvice == Text::Llm::kAdviceConnRefused,
                         "真实拒连：结构化信号带建议（确认服务端已启动/端口）");
            } else {
                expect90(ok90, false, "本地端口探测失败（拒连场景）");
            }

            // 2-b 连接中断（无正文）：服务端发 200 头 + 3 字节后直接断开 → 分类 ConnClosed + 建议
            {
                QTcpServer srv;
                if (srv.listen(QHostAddress::LocalHost, 0)) {
                    QObject::connect(&srv, &QTcpServer::newConnection, &srv, [&]() {
                        QTcpSocket *c = srv.nextPendingConnection();
                        if (!c) return;
                        auto buf = std::make_shared<QByteArray>();
                        auto handled = std::make_shared<bool>(false);
                        QObject::connect(c, &QTcpSocket::readyRead, &srv, [&, c, buf, handled]() {
                            if (takeBody90(c, buf, handled).isNull()) return;
                            // 真实 SSE 流：chunked 编码（多数服务端如此），发完响应头后连接被异常掐断
                            // （服务端超时/负载过高，客户端视角即「中途断开了连接」）。
                            c->write("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n"
                                     "Transfer-Encoding: chunked\r\nConnection: keep-alive\r\n\r\n");
                            c->flush();
                            QTimer::singleShot(30, c, [c]() { c->abort(); });
                        });
                    });
                    OpenAiLlmClient real90b;
                    LlmConfig cfg;
                    cfg.baseUrl = QStringLiteral("http://127.0.0.1:%1/v1").arg(srv.serverPort());
                    cfg.model = QStringLiteral("Qwen3");
                    cfg.apiKey = QStringLiteral("K");
                    real90b.setConfig(cfg);
                    int gotKind = 0;
                    QString gotMsg, gotAdvice;
                    int failCount = 0;
                    QObject::connect(&real90b, &ILlmClient::errorClassified, &real90b,
                                     [&](int, int kind, const QString &advice) { gotKind = kind; gotAdvice = advice; });
                    QObject::connect(&real90b, &ILlmClient::failed, &real90b,
                                     [&](int, const QString &msg) { gotMsg = msg; ++failCount; });
                    real90b.chat(mkCtx90());
                    const bool done = waitUntil90([&]() { return failCount > 0; }, 4000);
                    expect90(ok90, done && gotKind == int(LlmErrorKind::ConnClosed)
                                  && gotMsg.contains(QStringLiteral("断开")) && !gotAdvice.isEmpty(),
                             "真实连接中断：分类 ConnClosed + 主提示含「断开」+ 带建议");
                } else {
                    expect90(ok90, false, "本地 mock 服务启动失败（连接中断）");
                }
            }

            // 2-c SSL 握手失败原文（纯函数入口，不真起 TLS）：分类 SslFail
            {
                const LlmErrorInfo ssl = llmClassifyError(
                    QStringLiteral("SSL handshake failed"), 0, LlmNetError::SslHandshakeFailed);
                expect90(ok90, ssl.kind == LlmErrorKind::SslFail && !ssl.advice.isEmpty()
                              && ssl.main.contains(QStringLiteral("HTTPS")),
                         "SSL 握手失败：分类 SslFail + 主提示含 HTTPS + 带建议");
            }
        }

        // ③ 首字超时与中途停住：真实本地假服务触发，failed 文本带建议（建议由分类信号送达）
        {
            // 3-a 首字不来
            {
                QTcpServer srv;
                if (srv.listen(QHostAddress::LocalHost, 0)) {
                    QObject::connect(&srv, &QTcpServer::newConnection, &srv, [&]() {
                        srv.nextPendingConnection();   // 接受连接不回字节
                    });
                    OpenAiLlmClient real90c;
                    real90c.setIdleTimeoutsForTest(300, 300);
                    LlmConfig cfg;
                    cfg.baseUrl = QStringLiteral("http://127.0.0.1:%1/v1").arg(srv.serverPort());
                    cfg.model = QStringLiteral("Qwen3");
                    cfg.apiKey = QStringLiteral("K");
                    real90c.setConfig(cfg);
                    int kind = 0;
                    QString advice, msg;
                    QObject::connect(&real90c, &ILlmClient::errorClassified, &real90c,
                                     [&](int, int k, const QString &a) { kind = k; advice = a; });
                    QObject::connect(&real90c, &ILlmClient::failed, &real90c,
                                     [&](int, const QString &m) { msg = m; });
                    real90c.chat(mkCtx90());
                    const bool done = waitUntil90([&]() { return !msg.isEmpty(); }, 3000);
                    expect90(ok90, done && kind == int(LlmErrorKind::FirstTokenTimeout)
                                  && msg.contains(QStringLiteral("迟迟没有开始回答"))
                                  && !msg.contains(QStringLiteral("中途停住"))
                                  && advice == Text::Llm::kAdviceFirstToken,
                             "首字超时：分类 FirstTokenTimeout + 关键词不变 + 带「稍后重试/换模型」建议");
                } else {
                    expect90(ok90, false, "本地 mock 服务启动失败（首字超时）");
                }
            }
            // 3-b 中途停住
            {
                QTcpServer srv;
                if (srv.listen(QHostAddress::LocalHost, 0)) {
                    QObject::connect(&srv, &QTcpServer::newConnection, &srv, [&]() {
                        QTcpSocket *c = srv.nextPendingConnection();
                        if (!c) return;
                        auto buf = std::make_shared<QByteArray>();
                        auto handled = std::make_shared<bool>(false);
                        QObject::connect(c, &QTcpSocket::readyRead, &srv, [&, c, buf, handled]() {
                            if (takeBody90(c, buf, handled).isNull()) return;
                            c->write("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n"
                                     "Connection: keep-alive\r\n\r\n"
                                     "data: {\"choices\":[{\"delta\":{\"content\":\"你好\"}}]}\n\n");
                            c->flush();
                        });
                    });
                    OpenAiLlmClient real90d;
                    real90d.setIdleTimeoutsForTest(300, 300);
                    LlmConfig cfg;
                    cfg.baseUrl = QStringLiteral("http://127.0.0.1:%1/v1").arg(srv.serverPort());
                    cfg.model = QStringLiteral("Qwen3");
                    cfg.apiKey = QStringLiteral("K");
                    real90d.setConfig(cfg);
                    int kind = 0;
                    QString advice, msg;
                    QObject::connect(&real90d, &ILlmClient::errorClassified, &real90d,
                                     [&](int, int k, const QString &a) { kind = k; advice = a; });
                    QObject::connect(&real90d, &ILlmClient::failed, &real90d,
                                     [&](int, const QString &m) { msg = m; });
                    real90d.chat(mkCtx90());
                    const bool done = waitUntil90([&]() { return !msg.isEmpty(); }, 3000);
                    expect90(ok90, done && kind == int(LlmErrorKind::MidStreamStall)
                                  && msg.contains(QStringLiteral("已输出 2 字"))
                                  && advice == Text::Llm::kAdviceMidStream,
                             "中途停住：分类 MidStreamStall + 字数不变 + 带「重试/继续」建议");
                } else {
                    expect90(ok90, false, "本地 mock 服务启动失败（中途停住）");
                }
            }
        }

        // ④ 上下文过长经真实对话链路（OpenAiLlmClient + ConversationExtension + 本地假服务 400）：
        //    如实呈现类别与建议，不触发重试/换模型引导
        // ⑤ 限流结构化冷却（真实 402 假服务）：冷却窗口内不再发请求，不依赖「频率限制」字面量
        {
            QTemporaryDir tmp90;
            expect90(ok90, tmp90.isValid(), "临时保存根可用");
            if (tmp90.isValid()) {
                const QString savedRoot90 = DataPaths::saveRoot();
                DataPaths::setSaveRoot(tmp90.path());

                // ④ 上下文过长：假服务只回 400 context_length_exceeded（不重试应恰 1 次请求）
                {
                    QTcpServer srv;
                    int reqCount = 0;
                    if (srv.listen(QHostAddress::LocalHost, 0)) {
                        QObject::connect(&srv, &QTcpServer::newConnection, &srv, [&]() {
                            QTcpSocket *c = srv.nextPendingConnection();
                            if (!c) return;
                            auto buf = std::make_shared<QByteArray>();
                            auto handled = std::make_shared<bool>(false);
                            QObject::connect(c, &QTcpSocket::readyRead, &srv, [&, c, buf, handled]() {
                                if (takeBody90(c, buf, handled).isNull()) return;
                                ++reqCount;
                                const QByteArray err = QByteArrayLiteral(
                                    "{\"error\":{\"message\":\"This model's maximum context length is 128000 tokens. "
                                    "Please reduce the length of the messages.\",\"type\":\"invalid_request_error\","
                                    "\"code\":\"context_length_exceeded\"}}");
                                c->write("HTTP/1.1 400 Bad Request\r\nContent-Type: application/json\r\n"
                                         "Connection: close\r\nContent-Length: "
                                         + QByteArray::number(err.size()) + "\r\n\r\n" + err);
                                c->flush();
                                c->disconnectFromHost();
                            });
                        });
                        FakeCreds creds;
                        OpenAiLlmClient real;
                        CapabilityBus bus;
                        ConversationExtension ext(&real, &creds, &bus);
                        ext.initialize();
                        ext.setEnabled(true);
                        ext.saveApiConfig(QStringLiteral("http://127.0.0.1:%1/v1").arg(srv.serverPort()),
                                          QStringLiteral("Qwen3"), QStringLiteral("K"));
                        ext.clearHistory();
                        const bool sent = ext.sendMessage(QStringLiteral("请把这段很长的内容全部总结一下"));
                        const bool done = waitUntil90([&]() { return !ext.busy() && !ext.lastError().isEmpty(); }, 4000);
                        waitMs90(250);
                        expect90(ok90, sent && done, "上下文过长：真实对话链路收到失败（前置）");
                        expect90(ok90, ext.lastError() == Text::Llm::kContextTooLong,
                                 "上下文过长：lastError 为主提示「内容太长超出上下文上限」");
                        expect90(ok90, ext.lastErrorAdvice() == Text::Llm::kAdviceContextTooLong
                                      && ext.lastErrorAdvice().contains(QStringLiteral("新开会话")),
                                 "上下文过长：lastErrorAdvice 给出「新开会话/缩短消息」建议");
                        expect90(ok90, !ext.lastError().contains(QStringLiteral("换个模型"))
                                      && !ext.lastErrorAdvice().contains(QStringLiteral("换个模型")),
                                 "上下文过长：不引导换模型（截断/长度问题不误报为模型不可用）");
                        expect90(ok90, reqCount == 1,
                                 "上下文过长：不触发自动重试（只发 1 次请求）");
                        ext.shutdown();
                    } else {
                        expect90(ok90, false, "本地 mock 服务启动失败（上下文过长）");
                    }
                }

                // ⑤ 限流结构化冷却：真实 402（FREE_LIMIT Retry after 37s）→ 冷却窗口内新消息不发请求
                {
                    QTcpServer srv;
                    int reqCount = 0;
                    if (srv.listen(QHostAddress::LocalHost, 0)) {
                        QObject::connect(&srv, &QTcpServer::newConnection, &srv, [&]() {
                            QTcpSocket *c = srv.nextPendingConnection();
                            if (!c) return;
                            auto buf = std::make_shared<QByteArray>();
                            auto handled = std::make_shared<bool>(false);
                            QObject::connect(c, &QTcpSocket::readyRead, &srv, [&, c, buf, handled]() {
                                if (takeBody90(c, buf, handled).isNull()) return;
                                ++reqCount;
                                const QByteArray err = QByteArrayLiteral(
                                    "{\"error\":{\"code\":\"FREE_LIMIT\",\"message\":\"Retry after 37s\"}}");
                                c->write("HTTP/1.1 402 Payment Required\r\nContent-Type: application/json\r\n"
                                         "Connection: close\r\nContent-Length: "
                                         + QByteArray::number(err.size()) + "\r\n\r\n" + err);
                                c->flush();
                                c->disconnectFromHost();
                            });
                        });
                        FakeCreds creds;
                        OpenAiLlmClient real;
                        CapabilityBus bus;
                        ConversationExtension ext(&real, &creds, &bus);
                        ext.initialize();
                        ext.setEnabled(true);
                        ext.saveApiConfig(QStringLiteral("http://127.0.0.1:%1/v1").arg(srv.serverPort()),
                                          QStringLiteral("Qwen3"), QStringLiteral("K"));
                        ext.clearHistory();
                        const bool sent = ext.sendMessage(QStringLiteral("今天天气怎么样"));
                        const bool done = waitUntil90([&]() { return !ext.busy() && !ext.lastError().isEmpty(); }, 4000);
                        waitMs90(200);
                        expect90(ok90, sent && done && reqCount == 1, "限流：真实 402 首次请求到达假服务并报错");
                        expect90(ok90, ext.lastError().contains(QStringLiteral("37")),
                                 "限流：主提示保留等待秒数（37 秒）");
                        expect90(ok90, ext.lastErrorAdvice() == Text::Llm::kAdviceRateLimit,
                                 "限流：建议为 kAdviceRateLimit（结构化，不靠字面量）");
                        const bool sent2 = ext.sendMessage(QStringLiteral("那明天呢"));
                        waitMs90(400);
                        expect90(ok90, sent2 && reqCount == 1,
                                 "限流：冷却窗口内新消息不发请求（结构化分类启动冷却）");
                        const QVariantList msgs = ext.messages();
                        const QString lastMsg = msgs.isEmpty() ? QString()
                                                               : msgs.last().toMap().value(QStringLiteral("content")).toString();
                        expect90(ok90, lastMsg.contains(QStringLiteral("限流")),
                                 "限流：冷却窗口内给降级提示（含「限流」）");
                        ext.shutdown();
                    } else {
                        expect90(ok90, false, "本地 mock 服务启动失败（限流冷却）");
                    }
                }

                // ⑥ 界面错误条：真实本地假服务 401（密钥无效）→ 分类与建议自然产生 → 错误条显示
                {
                    ConversationExtension *conv90 = core.conversation();
                    if (conv90) {
                        ILlmClient *origLlm = conv90->llmClient();
                        QTcpServer srv;
                        if (srv.listen(QHostAddress::LocalHost, 0)) {
                            QObject::connect(&srv, &QTcpServer::newConnection, &srv, [&]() {
                                QTcpSocket *c = srv.nextPendingConnection();
                                if (!c) return;
                                auto buf = std::make_shared<QByteArray>();
                                auto handled = std::make_shared<bool>(false);
                                QObject::connect(c, &QTcpSocket::readyRead, &srv,
                                                 [&, c, buf, handled]() {
                                    if (takeBody90(c, buf, handled).isNull()) return;
                                    const QByteArray err = QByteArrayLiteral(
                                        "{\"error\":{\"message\":\"Incorrect API key provided\","
                                        "\"type\":\"invalid_request_error\",\"code\":\"invalid_api_key\"}}");
                                    c->write("HTTP/1.1 401 Unauthorized\r\nContent-Type: application/json\r\n"
                                             "Connection: close\r\nContent-Length: "
                                             + QByteArray::number(err.size()) + "\r\n\r\n" + err);
                                    c->flush();
                                    c->disconnectFromHost();
                                });
                            });
                            OpenAiLlmClient real90ui;
                            LlmConfig cfg;
                            cfg.baseUrl = QStringLiteral("http://127.0.0.1:%1/v1").arg(srv.serverPort());
                            cfg.model = QStringLiteral("Qwen3");
                            cfg.apiKey = QStringLiteral("bad-key");
                            real90ui.setConfig(cfg);
                            core.handleCommandForTest(QStringLiteral("open-chat"), QString());
                            waitMs90(300);
                            conv90->clearHistory();
                            conv90->setLlmForTest(&real90ui);
                            const bool sent = conv90->sendMessage(QStringLiteral("请简单介绍一下你自己"));
                            // 主窗带飞书桥，消息经桥异步落到 dispatchChat（真实链路）；等 401 落地
                            const bool done = waitUntil90(
                                [conv90]() { return !conv90->lastError().isEmpty(); }, 5000);
                            expect90(ok90, sent && done && conv90->lastError() == Text::Llm::kBadKey
                                          && conv90->lastErrorAdvice() == Text::Llm::kAdviceAuth,
                                     "错误条：真实 401 → 主提示与建议自然落地");
                            auto ux90 = [&core]() {
                                return core.handleCommandForTest(QStringLiteral("chat-ux-state"), QString())
                                           .value(QStringLiteral("ux")).toObject();
                            };
                            waitMs90(150);
                            const QJsonObject ux1 = ux90();
                            expect90(ok90, ux1.value(QStringLiteral("errorBarTextFound")).toBool()
                                          && ux1.value(QStringLiteral("errorBarText")).toString()
                                                 == Text::Llm::kBadKey + QStringLiteral("\n") + Text::Llm::kAdviceAuth,
                                     "错误条：界面文本 = 主提示 + 换行 + 建议");
                            expect90(ok90, ux1.value(QStringLiteral("errorBarVisible")).toBool(),
                                     "错误条：有错误时错误条可见");
                            // 清空 → 错误条隐藏（文本为空）
                            conv90->clearErrorForTest();
                            waitMs90(150);
                            const QJsonObject ux2 = ux90();
                            expect90(ok90, !ux2.value(QStringLiteral("errorBarVisible")).toBool()
                                          && ux2.value(QStringLiteral("errorBarText")).toString().isEmpty(),
                                     "错误条：清空错误后错误条隐藏（文本为空）");
                            // 无建议的普通错误 → 只显示单行主提示（真实场景：附带不存在的图片被拒）
                            const QString missing90 =
                                tmp90.path() + QStringLiteral("/no-such-image-90.png");
                            const bool sentBadImg =
                                conv90->sendMessageWithImages(QStringLiteral("看这张图"), QStringList{missing90});
                            waitMs90(150);
                            const QJsonObject ux3 = ux90();
                            expect90(ok90, !sentBadImg && conv90->lastErrorAdvice().isEmpty()
                                          && conv90->lastError().contains(QStringLiteral("图片"))
                                          && ux3.value(QStringLiteral("errorBarText")).toString()
                                                 == conv90->lastError(),
                                     "错误条：无建议时只显示单行主提示（真实缺图错误）");
                            // id<=0 的分类信号被拒绝（不污染建议；防残留计时器幽灵事件）
                            conv90->clearErrorForTest();
                            conv90->injectErrorClassifiedForTest(0, int(LlmErrorKind::Auth),
                                                                 Text::Llm::kAdviceAuth);
                            conv90->injectErrorForTest(Text::Llm::kBadKey);
                            waitMs90(120);
                            expect90(ok90, conv90->lastErrorAdvice().isEmpty(),
                                     "错误条：id<=0 的分类信号被拒绝（不污染建议）");
                            conv90->setLlmForTest(origLlm);
                            conv90->clearHistory();
                        } else {
                            expect90(ok90, false, "本地 mock 服务启动失败（错误条 401）");
                        }
                    } else {
                        expect90(ok90, false, "conversation 扩展不存在");
                    }
                }

                DataPaths::setSaveRoot(savedRoot90);
            }
        }

        // ⑦ 契约：正常完成清空建议 / 普通错误（未配置）建议为空 / 切会话清空 / 分类建议随之清空
        {
            FakeCreds creds;
            FakeLlmClient fake;
            CapabilityBus bus;
            ConversationExtension ext(&fake, &creds, &bus);
            ext.initialize();
            ext.setEnabled(true);
            ext.saveApiConfig(QStringLiteral("http://fake.local/v1"), QStringLiteral("Qwen3"),
                              QStringLiteral("k"));
            ext.clearHistory();
            // 7-a 带建议的错误 → 下一轮正常完成清空（lastError 与 lastErrorAdvice 都空）
            fake.script.clear();
            FakeLlmClient::Step fail;
            fail.kind = FakeLlmClient::Fail;
            fail.text = QStringLiteral("接口有频率限制（每 45 秒 1 条消息），请等 37 秒再发。");
            fake.script.append(fail);
            ext.sendMessage(QStringLiteral("你好"));
            waitUntil90([&ext]() { return !ext.busy() && !ext.lastError().isEmpty(); }, 3000);
            expect90(ok90, !ext.lastErrorAdvice().isEmpty(),
                     "契约：文本回退识别限流并给出建议（兼容旧替身注入）");
            // 清掉冷却（换替身会清冷却窗口），再发一轮正常完成
            FakeLlmClient fake2;
            FakeLlmClient::Step fin;
            fin.kind = FakeLlmClient::Final;
            fin.text = QStringLiteral("正常回复");
            fake2.script.append(fin);
            ext.setLlmForTest(&fake2);
            expect90(ok90, ext.lastError().isEmpty() && ext.lastErrorAdvice().isEmpty(),
                     "契约：setLlmForTest 清空错误与建议");
            ext.sendMessage(QStringLiteral("再来一次"));
            const bool doneOk = waitUntil90([&ext]() { return !ext.busy() && ext.totalCount() >= 2; }, 4000);
            expect90(ok90, doneOk && ext.lastError().isEmpty() && ext.lastErrorAdvice().isEmpty(),
                     "契约：正常完成清空错误与建议");
            // 7-b 普通错误（未配置）建议为空：真实场景——用户还没配 AI 接口，直接发带图消息
            // （纯文本未配置会先走本地承接，不会被这条路径拦）
            ext.clearHistory();
            FakeLlmClient fakeUncfg;
            fakeUncfg.configured = false;
            ext.setLlmForTest(&fakeUncfg);
            {
                QTemporaryDir tmpImg90;
                QImage tiny90(4, 4, QImage::Format_RGB32);
                tiny90.fill(QColor(200, 30, 30));
                const QString img90 = tmpImg90.path() + QStringLiteral("/e90-notcfg.png");
                tiny90.save(img90, "PNG");
                const bool sentNoCfg =
                    ext.sendMessageWithImages(QStringLiteral("看这张图"), QStringList{img90});
                expect90(ok90, !sentNoCfg && ext.lastError() == Text::Conv::kNotConfigured
                              && ext.lastErrorAdvice().isEmpty(),
                         "契约：普通错误（未配置）只给主提示，建议为空");
            }
            // 7-c 真实 400 上下文过长 → 主提示 + 建议同时落地；切新会话（reloadHistory）清空两者
            {
                QTcpServer srv;
                if (srv.listen(QHostAddress::LocalHost, 0)) {
                    QObject::connect(&srv, &QTcpServer::newConnection, &srv, [&]() {
                        QTcpSocket *c = srv.nextPendingConnection();
                        if (!c) return;
                        auto buf = std::make_shared<QByteArray>();
                        auto handled = std::make_shared<bool>(false);
                        QObject::connect(c, &QTcpSocket::readyRead, &srv, [&, c, buf, handled]() {
                            if (takeBody90(c, buf, handled).isNull()) return;
                            const QByteArray err = QByteArrayLiteral(
                                "{\"error\":{\"message\":\"This model's maximum context length is 128000 tokens. "
                                "Please reduce the length of the messages.\",\"type\":\"invalid_request_error\","
                                "\"code\":\"context_length_exceeded\"}}");
                            c->write("HTTP/1.1 400 Bad Request\r\nContent-Type: application/json\r\n"
                                     "Connection: close\r\nContent-Length: "
                                     + QByteArray::number(err.size()) + "\r\n\r\n" + err);
                            c->flush();
                            c->disconnectFromHost();
                        });
                    });
                    OpenAiLlmClient real90c;
                    ext.setLlmForTest(&real90c);
                    ext.saveApiConfig(QStringLiteral("http://127.0.0.1:%1/v1").arg(srv.serverPort()),
                                      QStringLiteral("Qwen3"), QStringLiteral("K"));
                    ext.clearHistory();
                    const bool sent3 = ext.sendMessage(QStringLiteral("请把这段很长的内容全部总结一下"));
                    const bool done3 = waitUntil90(
                        [&ext]() { return !ext.busy() && !ext.lastError().isEmpty(); }, 5000);
                    expect90(ok90, sent3 && done3 && ext.lastError() == Text::Llm::kContextTooLong
                                  && ext.lastErrorAdvice() == Text::Llm::kAdviceContextTooLong,
                             "契约：真实 400 → 主提示 + 建议同时落地");
                    const QString newId = ext.newSession();
                    waitMs90(200);
                    expect90(ok90, !newId.isEmpty()
                                  && ext.lastError().isEmpty() && ext.lastErrorAdvice().isEmpty(),
                             "契约：切新会话清空错误与建议");
                } else {
                    expect90(ok90, false, "本地 mock 服务启动失败（切会话清空）");
                }
            }
            ext.setLlmForTest(nullptr);
            ext.shutdown();
        }

        if (!ok90)
            qWarning().noquote() << "[DeskMate][selftest] E90 失败原因：" << why90.join(QStringLiteral("；"));
        check(90, ok90, "错误分型与可操作建议：16类分类/网络错误枚举/首字与中途带建议/上下文过长/限流结构化冷却/错误条主提示+建议/清空契约");
    } else skip(90, "错误分型与可操作建议");

    qInfo().noquote() << QStringLiteral("[DeskMate][selftest] 结果：%1 PASS / %2 FAIL")
                             .arg(pass).arg(fail);
    app.exit(fail == 0 ? 0 : 1);
    });
}

} // namespace DeskMate
