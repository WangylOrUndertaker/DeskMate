#ifndef APPCORE_H
#define APPCORE_H

#include <QObject>
#include <QWindow>
#include <functional>
#include <optional>

#include "interfaces/IFeature.h"

class QLocalSocket;

namespace DeskMate {

class SettingsStore;
class CapabilityBus;
class ExtensionManager;
class PetEngine;
class PetModel;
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

// 应用组合根（需求单 11 章架构）。
//
// 职责：按依赖顺序创建各层对象并连线，是唯一知道“有哪些扩展”的地方。
// 新增扩展：实现 IFeature 接口后，在 setupExtensions() 中注册一行即可，
// 内核（PetEngine/窗口/QML）无需任何改动——即“注册即接入”。
class AppCore : public QObject
{
    Q_OBJECT
public:
    explicit AppCore(QObject *parent = nullptr);
    ~AppCore() override;

    // 初始化全部组件；返回 false 表示初始化失败（如已有实例在运行）
    bool initialize();

    // QML 根窗口创建后调用：接入置顶/任务栏隐藏等系统能力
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
    PetEngine *engine() const { return m_engine; }
    // T-288：主窗外壳。存在时它才是命令通道的宿主（status / open-* / 提醒），
    // PetEngine 只在旧宠物路径下被用到。两者互斥：
    //   · 外壳路径（现在的默认）：m_shell 非空、m_engine 为空
    //   · 宠物路径（已删除）：只剩 m_engine
    // 用"哪个非空"而不是加一个 bool，是为了让调用点无法写错——
    // 有 shell 就必须走 shell，不靠一个可能与实际状态不一致的开关。
    void setShell(AppShell *shell) { m_shell = shell; }
    AppShell *shell() const { return m_shell; }
    PetModel *model() const { return m_model; }
    // T-288：外壳需要订阅总线上的到点提醒（原 PetEngine 订阅同一对信号）。
    // 总线归组合根所有，外壳只作订阅方，所以这里只暴露只读指针。
    CapabilityBus *bus() const { return m_bus; }
    SettingsStore *settings() const { return m_settings; }
    TodoExtension *todo() const { return m_todo; }
    ConversationExtension *conversation() const { return m_conversation; }
    FeishuExtension *feishu() const { return m_feishu; }
    FeatureManual *manual() const { return m_manual; }
    // 飞书连接器由组合根（app 层）创建并注入：内核不认识 OAuth/后端这些集成细节，
    // 只把它当 IConnector 使用（R1 内核不依赖集成层）。
    // 所有权转交给 AppCore（setParent），组合根不要再 delete。
    void setFeishuConnector(FeishuConnector *connector) { m_injectedConnector = connector; }
    ILlmClient *llmClient() const { return m_llm; }

    // 注入 LLM 客户端与凭据存储（组合根 main.cpp 调用）。扩展只依赖抽象接口，
    // 内核经裸指针持有扩展供命令通道/组合根访问（与 todo 同模式）。
    void setLlmClient(ILlmClient *llm);
    void setCredentialStore(ICredentialStore *store);

signals:
    // 命令通道收到 quit：由 main.cpp 保存设置并结束事件循环
    void quitRequested();

    // 打开功能手册页（T-277）。与 openSettingsRequested 同模式：
    // 内核只发意图，窗口创建由 app 层负责（内核不认识 QML，架构 R1）。
    //
    // category 为空 = 打开时停在默认分类（时间提醒）。
    // 非空 = 打开并切到该分类，供截图与自测核对"某一类长什么样"。
    // 为什么参数放在信号里而不是让调用方先开窗再设属性：
    // 窗口是**懒创建**的，第一次打开时属性还不存在，先开再设需要两次往返且依赖时序。
    void openFeaturesRequested(const QString &category = QString());

public slots:
    // 处理本地命令通道的一行命令；需要响应时向 client 写一行 JSON。
    // 详见 SingleInstanceGuard 命令协议。
    void handleCommand(const QString &line, QLocalSocket *client);

public:
    // 供进程内断言使用：执行一条命令并直接拿到它的 JSON 回复。
    //
    // 为什么不复用 handleCommand：它需要 QLocalSocket* 用来写回，进程内断言
    // 没有客户端。而**不能**为了测试给产品代码加一条虚假的"本地 socket 回环"。
    // 这个入口与 handleCommand 共用同一套命令分发（内部走同一个 if 链），
    // 所以它验的是真实链路，不是复制品。
    QJsonObject handleCommandForTest(const QString &cmd, const QString &arg);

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
    PetEngine *m_engine = nullptr;
    // T-288：主窗外壳。与 m_engine 互斥（见上方 setShell 的说明）。
    // 声明紧邻 m_engine，是为了让读到这里的人一眼看出二者是"二选一"的关系。
    AppShell *m_shell = nullptr;
    QWindow *m_window = nullptr;
    PetModel *m_model = nullptr;
    SingleInstanceGuard *m_guard = nullptr;
    IScheduler *m_scheduler = nullptr;
    TodoExtension *m_todo = nullptr;

    // ---- 待办桥的跨轮状态（T-276）----
    // 反问之后要记住"在等哪个槽"，所以状态必须挂在组合根上而不是 lambda 里
    // （lambda 每轮调用结束就丢了）。用 shared_ptr 是因为命令通道
    // （todo-say 的"取消"）也要能清空它。
    //
    // 为什么用 QString 而不是 enum class 成员：这两个类型要在 .cpp 里
    // 被 lambda 与命令分发共用，暴露 enum 到 header 会让"待办解析"这件事
    // 从 features/todo 泄漏到 core。这里只存字符串，含义由 TodoIntent 定义。
    std::shared_ptr<QString> m_todoAwaiting;
    std::shared_ptr<QString> m_todoPendingTitle;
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
    std::function<std::optional<QString>(const QString &)> m_credentialProbe;

    bool m_initialized = false;
};

} // namespace DeskMate

#endif // APPCORE_H
