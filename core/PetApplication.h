#ifndef PETAPPLICATION_H
#define PETAPPLICATION_H

#include <QObject>
#include <QWindow>
#include <functional>
#include <optional>

#include "interfaces/IFeature.h"

class QLocalSocket;

namespace SpiritPet {

class SettingsStore;
class CapabilityBus;
class ExtensionManager;
class PetEngine;
class PetModel;
class SingleInstanceGuard;
class TodoExtension;
class ConversationExtension;
class FeishuConnector;
class FeishuExtension;
class IScheduler;
class ILlmClient;
class ICredentialStore;

// 应用组合根（需求单 11 章架构）。
//
// 职责：按依赖顺序创建各层对象并连线，是唯一知道“有哪些扩展”的地方。
// 新增扩展：实现 IFeature 接口后，在 setupExtensions() 中注册一行即可，
// 内核（PetEngine/窗口/QML）无需任何改动——即“注册即接入”。
class PetApplication : public QObject
{
    Q_OBJECT
public:
    explicit PetApplication(QObject *parent = nullptr);
    ~PetApplication() override;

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
    // 待办提醒等需要定时能力的扩展经 PetApplication 取得同一实例。
    void setScheduler(IScheduler *scheduler);

    QWindow *window() const { return m_window; }
    PetEngine *engine() const { return m_engine; }
    PetModel *model() const { return m_model; }
    SettingsStore *settings() const { return m_settings; }
    TodoExtension *todo() const { return m_todo; }
    ConversationExtension *conversation() const { return m_conversation; }
    FeishuExtension *feishu() const { return m_feishu; }
    // 飞书连接器由组合根（app 层）创建并注入：内核不认识 OAuth/后端这些集成细节，
    // 只把它当 IConnector 使用（R1 内核不依赖集成层）。
    // 所有权转交给 PetApplication（setParent），组合根不要再 delete。
    void setFeishuConnector(FeishuConnector *connector) { m_injectedConnector = connector; }
    ILlmClient *llmClient() const { return m_llm; }

    // 注入 LLM 客户端与凭据存储（组合根 main.cpp 调用）。扩展只依赖抽象接口，
    // 内核经裸指针持有扩展供命令通道/组合根访问（与 todo 同模式）。
    void setLlmClient(ILlmClient *llm);
    void setCredentialStore(ICredentialStore *store);

signals:
    // 命令通道收到 quit：由 main.cpp 保存设置并结束事件循环
    void quitRequested();

public slots:
    // 处理本地命令通道的一行命令；需要响应时向 client 写一行 JSON。
    // 详见 SingleInstanceGuard 命令协议。
    void handleCommand(const QString &line, QLocalSocket *client);

private slots:
    void onActivationRequested();

private:
    void setupExtensions();

    SettingsStore *m_settings = nullptr;
    CapabilityBus *m_bus = nullptr;
    ExtensionManager *m_extensions = nullptr;
    PetEngine *m_engine = nullptr;
    QWindow *m_window = nullptr;
    PetModel *m_model = nullptr;
    SingleInstanceGuard *m_guard = nullptr;
    IScheduler *m_scheduler = nullptr;
    TodoExtension *m_todo = nullptr;
    ConversationExtension *m_conversation = nullptr;
    // 飞书（REQ-232）：连接器由组合根创建并注入，扩展只持有引用。
    // 连接器单独保存，是因为命令通道要直接查连接器状态（哪些能力真能调）。
    FeishuConnector *m_feishuConnector = nullptr;
    FeishuExtension *m_feishu = nullptr;
    FeishuConnector *m_injectedConnector = nullptr;   // 组合根注入，所有权随后转交
    ILlmClient *m_llm = nullptr;
    ICredentialStore *m_credentialStore = nullptr;
    std::function<std::optional<QString>(const QString &)> m_credentialProbe;

    bool m_initialized = false;
};

} // namespace SpiritPet

#endif // PETAPPLICATION_H
