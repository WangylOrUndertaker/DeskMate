#ifndef APPCORE_H
#define APPCORE_H

#include <QObject>
#include <QWindow>
#include <functional>
#include <optional>

#include "interfaces/IFeature.h"
#include "interfaces/ITextIntent.h"

class QLocalSocket;

namespace DeskMate {

class SettingsStore;
class CapabilityBus;
class ExtensionManager;
class AppShell;
class SingleInstanceGuard;
class TodoExtension;
class ConversationExtension;
class FeishuConnector;
class FeishuExtension;
class FeatureManual;
class IScheduler;
class ILlmClient;
class ICredentialStore;
class IHttpClient;   // D-101：网页直读插件的联网基建（组合根注入）
class WebReadExtension;
class CommandChannel;

// 应用组合根（需求单 11 章架构）。
//
// 职责：按依赖顺序创建各层对象并连线，是唯一知道“有哪些扩展”的地方。
// 新增扩展：实现 IFeature 接口后，在 setupExtensions() 中注册一行即可，
// 内核（AppShell/窗口/QML）无需任何改动——即“注册即接入”。
class AppCore : public QObject
{
    Q_OBJECT
    friend class CommandChannel;   // T-937：命令通道直接访问扩展指针
public:
    explicit AppCore(QObject *parent = nullptr);
    ~AppCore() override;

    // 初始化全部组件；返回 false 表示初始化失败（如已有实例在运行）
    bool initialize();

    // 登记主窗（app 层在 QML 根对象建好后调用）。
    //
    // ⚠ 这不是可选的：onActivationRequested（第二次启动时把窗口唤回前台）
    // 靠 m_window 工作，不登记就整条链路静默失效——用户重复双击 exe
    // 只会"没反应"，日志里却没有任何错。
    // 它与 AppShell::attachWindow 是**两件事**：那个设窗口标志（管长什么样），
    // 这个只记下"主窗是谁"（管唤到前台）。main.cpp 两处都要调。
    void attachWindow(QWindow *window);

    // 注入凭据读取器（组合根 main.cpp 调用）。内核只持有 std::function，
    // 不 include integration/，遵守"内核不依赖集成层"规则（ARCHITECTURE R1）。
    // 命令通道 `cred-probe <key>` 用它验证跨进程凭据持久化（E2E 用例 I4）。
    void setCredentialProbe(std::function<std::optional<QString>(const QString &)> probe);

    // 注入调度器（组合根 main.cpp 调用）。内核只持有抽象接口指针，
    // 不 include integration/ 的实现，遵守"内核不依赖集成层"规则（ARCHITECTURE R8）。
    // 待办提醒等需要定时能力的扩展经 AppCore 取得同一实例。
    void setScheduler(IScheduler *scheduler);

    QWindow *window() const { return m_window; }
    // 主窗外壳（T-288 起是唯一宿主）。命令通道的 status / open-* / 提醒
    // 全部经它回答。保留 setShell 而不是把外壳的创建搬到组合根里，
    // 是因为外壳需要 QQmlApplicationEngine 建好之后才能 attachWindow——
    // 顺序由 app 层掌握，组合根只持有指针（架构 R1：内核不认识 QML）。
    void setShell(AppShell *shell) { m_shell = shell; }
    AppShell *shell() const { return m_shell; }
    // T-288：外壳需要订阅总线上的到点提醒（原 PetEngine 订阅同一对信号）。
    // 总线归组合根所有，外壳只作订阅方，所以这里只暴露只读指针。
    CapabilityBus *bus() const { return m_bus; }
    SettingsStore *settings() const { return m_settings; }
    TodoExtension *todo() const { return m_todo; }
    ConversationExtension *conversation() const { return m_conversation; }
    WebReadExtension *webRead() const { return m_webRead; }   // D-101
    FeishuExtension *feishu() const { return m_feishu; }
    FeatureManual *manual() const { return m_manual; }
    // 飞书连接器由组合根（app 层）创建并注入：内核不认识 OAuth/后端这些集成细节，
    // 只把它当 IConnector 使用（R1 内核不依赖集成层）。
    // 所有权转交给 AppCore（setParent），组合根不要再 delete。
    void setFeishuConnector(FeishuConnector *connector) { m_injectedConnector = connector; }
    ILlmClient *llmClient() const { return m_llm; }
    // D-109：凭据存储只读访问器（能力上下文提供者查搜索 Key 有无；自测注入假 Key）。
    ICredentialStore *credentialStore() const { return m_credentialStore; }

    // 注入 LLM 客户端与凭据存储（组合根 main.cpp 调用）。扩展只依赖抽象接口，
    // 内核经裸指针持有扩展供命令通道/组合根访问（与 todo 同模式）。
    void setLlmClient(ILlmClient *llm);
    void setCredentialStore(ICredentialStore *store);
    // D-101：联网基建注入（Bootstrap 的 HttpClient，worker 线程无嵌套事件循环）。
    void setHttpClient(IHttpClient *http) { m_http = http; }

signals:
    // 命令通道收到 quit：由 main.cpp 保存设置并结束事件循环
    void quitRequested();

    // T-288：这里原有的 openFeaturesRequested(category) 已删除。
    // 它原本连到 app/main.cpp 里那个独立的 FeatureManual 窗口，用来
    // "打开并切到指定分类"。那个窗口随宠物一起没了，FeaturesPage.qml
    // 是主窗内的一页、不接受分类参数 → 信号的发送方与接收方都不存在了。
    // 留着一个永远没人接的信号，会让人以为"分类参数还能用"。

public slots:
    // 处理本地命令通道的一行命令（转发给 CommandChannel，T-937）。
    void handleCommand(const QString &line, QLocalSocket *client);

public:
    // 供进程内断言使用：执行一条命令并直接拿到它的 JSON 回复。
    //
    // 为什么不复用 handleCommand：它需要 QLocalSocket* 用来写回，进程内断言
    // 没有客户端。而**不能**为了测试给产品代码加一条虚假的"本地 socket 回环"。
    // 这个入口与 handleCommand 共用同一套命令分发（内部走同一个 if 链），
    // 所以它验的是真实链路，不是复制品。
    QJsonObject handleCommandForTest(const QString &cmd, const QString &arg);

    // T-1011：selftest 启动信任（写命令免握手）；生产默认 false。
    void setCommandChannelTrusted(bool trusted);

private slots:
    void onActivationRequested();

private:
    void setupExtensions();

    // 命令回复的唯一下游（详见 .cpp 的说明）。
    // client 为空且处于测试捕获态时，写入 m_testReplySink。
    void replyTo(const QJsonObject &obj, QLocalSocket *client);

    // handleCommandForTest 期间把回复捕获到这里（见 .cpp 那段注释：
    // 用未连接的 QLocalSocket 当替身会丢数据，导致假 FAIL）
    QByteArray m_testReplySink;
    bool m_testCaptureReply = false;

    SettingsStore *m_settings = nullptr;
    CapabilityBus *m_bus = nullptr;
    ExtensionManager *m_extensions = nullptr;
    // T-1014：文本意图解析器经接口注入（当前实现 integration/TodoIntentParser）。
    ITextIntent *m_textIntent = nullptr;
    // 主窗外壳：命令通道的唯一宿主（T-288）。宠物引擎与模型已随 T-288 删除，
    // 这里不再有"另一个可选宿主"——存在与否只说明 app 层有没有接上外壳。
    AppShell *m_shell = nullptr;
    QWindow *m_window = nullptr;
    SingleInstanceGuard *m_guard = nullptr;
    CommandChannel *m_channel = nullptr;   // T-937：命令通道（友元）
    IScheduler *m_scheduler = nullptr;
    TodoExtension *m_todo = nullptr;

    // D-92：待办跨轮反问状态机（m_todoAwaiting/m_todoPendingTitle）已删除。
    // 对话里待办改走 function calling（create_todo 工具，模型提槽、缺了自然追问）；
    // 本地关键词解析保留给待办页输入框与 /提醒（parseTodoIntent 不动）。
    ConversationExtension *m_conversation = nullptr;
    // 飞书（REQ-232）：连接器由组合根创建并注入，扩展只持有引用。
    // 连接器单独保存，是因为命令通道要直接查连接器状态（哪些能力真能调）。
    FeishuConnector *m_feishuConnector = nullptr;
    FeishuExtension *m_feishu = nullptr;
    FeishuConnector *m_injectedConnector = nullptr;   // 组合根注入，所有权随后转交
    // 功能手册（T-277）：只是能力表的持有者，无外部依赖，随组合根一起创建。
    // 用裸指针而非 unique_ptr，与其余扩展保持同一风格（父对象是本对象）。
    FeatureManual *m_manual = nullptr;
    ILlmClient *m_llm = nullptr;
    ICredentialStore *m_credentialStore = nullptr;
    IHttpClient *m_http = nullptr;   // D-101：组合根注入，不持有所有权
    WebReadExtension *m_webRead = nullptr;   // D-101：设置页令牌管理经它
    std::function<std::optional<QString>(const QString &)> m_credentialProbe;

    bool m_initialized = false;
};

} // namespace DeskMate

#endif // APPCORE_H
