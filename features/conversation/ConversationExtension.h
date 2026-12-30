#ifndef CONVERSATIONEXTENSION_H
#define CONVERSATIONEXTENSION_H

#include <QObject>
#include <QJsonObject>
#include <QJsonArray>
#include <QVariantMap>
#include <QDateTime>
#include <QHash>
#include <QTimer>

#include "interfaces/IFeature.h"
#include "features/conversation/ConversationMessageModel.h"
#include "features/conversation/SessionStore.h"
#include "features/conversation/AttachmentIntake.h"
#include "features/conversation/ToolLoopController.h"
#include "features/conversation/MessageFacade.h"
#include "features/conversation/ChatScrollController.h"
#include "features/conversation/LocalSkillRouter.h"
#include "features/conversation/ConnProbe.h"
#include "integration/ILlmClient.h"
#include "integration/ConversationFormat.h"   // T-1022（D-132）：streamingThinking/streamingAnswer 内联 getter 用 splitThinkOut
#include "integration/MarkdownRender.h"
#include "core/CapabilityBus.h"
#include "core/IntentResolver.h"

namespace DeskMate {

class ICredentialStore;

// AI 对话扩展（D-19 / T-205 + T-206；T-1014 拆四单元+滚动控制器）。
//
// 本类是 IFeature 扩展 + QML 门面：对外接口（Q_PROPERTY/Q_INVOKABLE/信号）保持不变，
// 内部把多会话持久化、附件分类、工具循环、消息行/渲染、滚动时序分别委托给
// SessionStore / AttachmentIntake / ToolLoopController / MessageFacade / ChatScrollController。
// 各单元可独立测试、独立修改；本门面只做装配与状态协调（外部行为不变）。
class ConversationExtension : public QObject, public IFeature
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString streamingText READ streamingText NOTIFY streamingChanged)
    // T-1022（D-132）：流式内容按思考标签拆开——thinking 进独立「思考中」面板，answer 照常流式显示。
    Q_PROPERTY(QString streamingThinking READ streamingThinking NOTIFY streamingChanged)
    Q_PROPERTY(QString streamingAnswer READ streamingAnswer NOTIFY streamingChanged)
    // T-1024（D-134）：流式步骤时间线（已完成步骤：think/tool 有序，各带 {kind,text/name,ms,...}）。
    Q_PROPERTY(QVariantList streamingSteps READ streamingSteps NOTIFY streamingChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY errorChanged)
    // T-1039（D-143）：错误可操作建议（一行）；lastError 纯文本契约不变，界面错误条合并展示。
    Q_PROPERTY(QString lastErrorAdvice READ lastErrorAdvice NOTIFY errorChanged)
    Q_PROPERTY(bool configured READ configured NOTIFY configChanged)
    Q_PROPERTY(QVariantList messages READ messages NOTIFY messagesChanged)
    Q_PROPERTY(QVariantList visibleMessages READ visibleMessages NOTIFY visibleMessagesChanged)
    Q_PROPERTY(QObject* messageModel READ messageModel CONSTANT)
    Q_PROPERTY(int loadedStart READ loadedStart NOTIFY pageChanged)
    Q_PROPERTY(int loadedCount READ loadedCount NOTIFY pageChanged)
    Q_PROPERTY(int totalCount READ totalCount NOTIFY pageChanged)
    Q_PROPERTY(bool hasMoreOlder READ hasMoreOlder NOTIFY pageChanged)
    Q_PROPERTY(bool toolLimitReached READ toolLimitReached NOTIFY toolLimitChanged)
    // T-1033（D-138）：暂停原因（"rounds"=轮数上限 / "repeat"=同一工具同参数反复调用）——界面据此选文案。
    Q_PROPERTY(QString toolLimitReason READ toolLimitReason NOTIFY toolLimitChanged)
    Q_PROPERTY(int maxToolRounds READ maxToolRounds CONSTANT)
    Q_PROPERTY(QString apiBaseUrl READ apiBaseUrl NOTIFY configChanged)
    Q_PROPERTY(QString apiModel READ apiModel NOTIFY configChanged)
    Q_PROPERTY(bool apiKeySet READ apiKeySet NOTIFY configChanged)
    Q_PROPERTY(bool customReady READ customReady NOTIFY configChanged)
    Q_PROPERTY(QString lastModelOkAt READ lastModelOkAt NOTIFY connCheckChanged)
    Q_PROPERTY(QString lastModelFailReason READ lastModelFailReason NOTIFY connCheckChanged)
    Q_PROPERTY(QString connCheckText READ connCheckText NOTIFY connCheckChanged)
    Q_PROPERTY(bool connChecking READ connChecking NOTIFY connCheckChanged)
    Q_PROPERTY(QVariantList sessionList READ sessionList NOTIFY sessionsChanged)
    Q_PROPERTY(QString activeSessionId READ activeSessionId NOTIFY activeSessionChanged)
    Q_PROPERTY(QString activeSessionTitle READ activeSessionTitle NOTIFY activeSessionChanged)
    // T-1014：滚动时序下沉 C++ 控制器后，QML 读这些状态驱动视图（行为不变）。
    Q_PROPERTY(int highlightIndex READ highlightIndex NOTIFY highlightChanged)
    Q_PROPERTY(bool initialBottomDone READ initialBottomDone NOTIFY initialBottomDoneChanged)
    Q_PROPERTY(bool loadingOlder READ loadingOlder NOTIFY loadingOlderChanged)

public:
    using FeishuBridge = std::function<QString(const QString &userText,
                                               QString *dataOut,
                                               QString *errorOut)>;

    ConversationExtension(ILlmClient *llm, ICredentialStore *creds,
                          CapabilityBus *bus, QObject *parent = nullptr);
    ~ConversationExtension() override;

    FeatureManifest manifest() const override;
    void initialize() override;
    void setEnabled(bool enabled) override;
    bool isEnabled() const override { return m_enabled; }
    void shutdown() override;

    void setFeishuBridge(FeishuBridge bridge) { m_feishuBridge = std::move(bridge); }
    using CapabilityContextProvider = std::function<QString()>;
    void setCapabilityContextProvider(CapabilityContextProvider p) { m_capCtx = std::move(p); }
    QString capabilityContext() const { return m_capCtx ? m_capCtx() : QString(); }

    Q_INVOKABLE QVariantList localSkills() const;
    Q_INVOKABLE bool runSlashCommand(const QString &text);
    bool tryLocalNaturalLanguage(const QString &text);
    QString buildCandidateReply(const IntentResolver::IntentResult &r) const;
    QStringList availableCommands() const;
    void saveLearned();

    Q_INVOKABLE bool sendMessage(const QString &text);
    Q_INVOKABLE bool sendMessageWithImages(const QString &text, const QStringList &imagePaths);
    static constexpr int kMaxImageCount = AttachmentIntake::kMaxImageCount;
    static constexpr int kMaxAttachFiles = AttachmentIntake::kMaxAttachFiles;
    static constexpr qint64 kMaxAttachTextBytes = AttachmentIntake::kMaxAttachTextBytes;
    Q_INVOKABLE bool sendMessageWithAttachments(const QString &text, const QStringList &imagePaths,
                                                const QStringList &filePaths);
    Q_INVOKABLE QVariantList classifyPaths(const QStringList &paths) const;
    Q_INVOKABLE int maxImages() const { return kMaxImageCount; }
    Q_INVOKABLE int maxAttachFiles() const { return kMaxAttachFiles; }
    Q_INVOKABLE bool supportsImages() const;
    Q_INVOKABLE QString saveClipboardImage();
    Q_INVOKABLE bool clipboardHasImage() const;
    Q_INVOKABLE void copyTextToClipboard(const QString &text);
    Q_INVOKABLE bool copyMessageToClipboard(int index);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void clearHistory();
    Q_INVOKABLE int loadOlder(int count = 25);
    Q_INVOKABLE bool continueToolLoop();
    Q_INVOKABLE void stopToolLoop();
    Q_INVOKABLE QVariantMap searchMessages(const QString &keyword, const QString &fromDate,
                                           const QString &toDate) const;
    Q_INVOKABLE int revealMessage(int index);

    Q_INVOKABLE QString newSession();
    Q_INVOKABLE bool switchSession(const QString &id);
    Q_INVOKABLE bool renameSession(const QString &id, const QString &title);
    Q_INVOKABLE bool deleteSession(const QString &id);
    Q_INVOKABLE QVariantList searchSessions(const QString &keyword) const;
    Q_INVOKABLE QVariantMap sessionState() const;

    Q_INVOKABLE void saveApiConfig(const QString &baseUrl, const QString &model, const QString &apiKey);
    Q_INVOKABLE void clearApiKey();

    bool busy() const { return m_busy; }
    QString streamingText() const { return m_streamingText; }
    // T-1022（D-132）：流式中间态的思考/正文拆分（未闭合时 answer 为空属正常）。
    QString streamingThinking() const { return splitThinkOut(m_streamingText).thinking; }
    QString streamingAnswer() const { return splitThinkOut(m_streamingText).answer; }
    // T-1024（D-134）：已完成步骤的只读视图（进行中的思考仍是 streamingThinking 面板）。
    QVariantList streamingSteps() const { return m_toolLoop->pendingSteps().toVariantList(); }
    QString lastError() const { return m_lastError; }
    QString lastErrorAdvice() const { return m_lastErrorAdvice; }
    bool configured() const;
    QJsonArray messagesJson() const;
    QVariantList messages() const;
    QVariantList visibleMessages() const;
    QObject *messageModel() const;
    int loadedStart() const;
    int loadedCount() const;
    int totalCount() const;
    bool hasMoreOlder() const;
    bool toolLimitReached() const;
    QString toolLimitReason() const { return m_toolLoop->toolLimitReason(); }   // T-1033（D-138）
    int maxToolRounds() const { return ToolLoopController::kMaxToolRounds; }
    QString apiBaseUrl() const;
    QString apiModel() const;
    bool apiKeySet() const;
    bool customReady() const { return !m_baseUrlCache.isEmpty() && !m_modelCache.isEmpty() && m_apiKeySet; }
    QVariantList sessionList() const;
    QString activeSessionId() const;
    QString activeSessionTitle() const;

    Q_INVOKABLE void checkModelConnection();
    Q_INVOKABLE void checkModelConnectionWithConfig(const QString &baseUrl, const QString &model,
                                                    const QString &apiKey);
    Q_INVOKABLE void resetDraftConnCheck();
    void restoreModelConnectionOnStartup();
    QString lastModelOkAt() const;
    QString lastModelFailReason() const;
    QString connCheckText() const;
    bool connChecking() const;
    // T-1033（D-138）：原生函数调用（tool_calls）能力探针结果：-1 未知 / 0 不支持 / 1 支持（见 ConnProbe）。
    int toolCallsSupported() const
    { return m_probe ? m_probe->toolCallsSupported() : -1; }

    static QString storagePath();
    int panelRequestCount() const { return m_panelRequestCount; }

    Q_INVOKABLE int injectMessageForTest(const QString &role, const QString &content);
    Q_INVOKABLE void truncateHistoryForTest(int length);
    Q_INVOKABLE void injectErrorForTest(const QString &msg);
    // T-1039（D-143）：测试用——清空错误（含建议），验证清空契约。
    Q_INVOKABLE void clearErrorForTest() { clearError(); }
    Q_INVOKABLE void simulateFinishedForTest(const QString &fullText);
    // T-1022（D-132）：模拟「流式进行中」——把 streamingText 置为 text 并置 busy（不落盘）。
    Q_INVOKABLE void simulateStreamingForTest(const QString &text);

    // T-1022（D-132）：门面瘦身（S10 ≤1000 行）——纯转发一行定义改内联在头文件。
    Q_INVOKABLE QString renderMessageBody(const QString &raw) const
    { return m_facade->renderMessageBody(raw); }
    Q_INVOKABLE QString renderMessageHtml(const QString &content, const QString &format,
                                          const QVariantMap &theme) const
    { return m_facade->renderMessageHtml(content, format, theme); }
    Q_INVOKABLE QString renderStreamingHtml(const QString &text, const QVariantMap &theme) const
    { return m_facade->renderStreamingHtml(text, theme); }
    Q_INVOKABLE bool openExternalLink(const QString &url);
    Q_INVOKABLE int injectMessageWithFormatForTest(const QString &role, const QString &content,
                                                   const QString &format);
    Q_INVOKABLE int injectMessageWithTimeForTest(const QString &role, const QString &content,
                                                 const QString &isoTime);
    // T-1024（D-134）：门面瘦身（S10）——一行转发内联在头文件。
    Q_INVOKABLE void simulateReasoningForTest(const QString &text)
    { m_toolLoop->appendReasoning(text); }
    Q_INVOKABLE void simulateToolStepForTest(const QString &name, const QString &args,
                                             const QString &result, bool ok, int ms = 0);
    // T-1024（D-134）：模拟一段已封口的思考步骤（带用时 ms；真实链路由 onToolCalls/onFinished 封口）。
    Q_INVOKABLE void simulateThinkStepForTest(const QString &text, int ms)
    { m_toolLoop->appendThinkStep(text, ms, true); }
    Q_INVOKABLE void injectToolLimitForTest(bool reached);
    void setLlmForTest(ILlmClient *llm);
    ILlmClient *llmClient() const { return m_llm; }
    // T-1034（D-139）：测试用——直接给对话层注入一条 id<=0 的失败事件，验证守卫拒绝
    // （不写 lastError、不污染 conn-state.json、不影响探针状态）。
    void injectFailedEventForTest(int requestId, const QString &message)
    { onFailed(requestId, message); }
    // T-1039（D-143）：测试用——模拟结构化分类信号（真实客户端在 failed 之前发出）。
    void injectErrorClassifiedForTest(int requestId, int kind, const QString &advice)
    { onErrorClassified(requestId, kind, advice); }

    // ---- T-1014：滚动时序控制器对外（QML 绑定/调用，行为不变）----
    // T-1022（D-132）：一行转发定义内联在头文件（S10 门面 ≤1000 行）。
    int highlightIndex() const { return m_scroll->highlightIndex(); }
    bool initialBottomDone() const { return m_scroll->initialBottomDone(); }
    bool loadingOlder() const { return m_scroll->loadingOlder(); }
    Q_INVOKABLE void enterChat() { m_scroll->enterChat(); }
    Q_INVOKABLE void resetChatForSession() { m_scroll->resetForSession(); }
    Q_INVOKABLE void jumpToBottom() { m_scroll->jumpToBottom(); }
    Q_INVOKABLE void revealFromSearch(int msgIndex);
    Q_INVOKABLE void requestLoadOlder() { m_scroll->requestLoadOlder(); }
    Q_INVOKABLE void onScrollContentHeightChanged() { m_scroll->onContentHeightChanged(); }
    Q_INVOKABLE void onScrollNearTop() { m_scroll->onNearTop(); }
    // QML 传一个 JS 桥对象（含 scrollToBottom/scrollToIndex/beginPrependAnchor/
    // endPrependAnchor/loadOlder/hasMoreOlder/contentY/nearTopThreshold 方法），
    // 控制器经 QMetaObject::invokeMethod 调用；时序逻辑在 C++。
    Q_INVOKABLE void wireScroll(QObject *bridge);
    ChatScrollController *scrollController() const { return m_scroll; }

signals:
    void busyChanged();
    void streamingChanged();
    void errorChanged();
    void configChanged();
    void messagesChanged();
    void visibleMessagesChanged();
    void pageChanged();
    void toolLimitChanged();
    void sessionsChanged();
    void activeSessionChanged();
    void connCheckChanged();
    void panelRequested();
    void highlightChanged(int index);
    void initialBottomDoneChanged(bool done);
    void loadingOlderChanged(bool loading);

public slots:
    void openPanel();

private slots:
    void onDelta(int requestId, const QString &text);
    void onFinished(int requestId, const QString &fullText);
    void onFailed(int requestId, const QString &message);
    // T-1039（D-143）：结构化错误分类信号（真实客户端在 failed 之前同步发出）。
    void onErrorClassified(int requestId, int kind, const QString &advice);
    void onToolCalls(int requestId, const QList<ToolCall> &calls);

private:
    void startToolBatch(int requestId, const QList<ToolCall> &calls);
    void onReasoning(int requestId, const QString &text);
    bool dispatchChat(const QList<ChatMessage> &context);
    void startFeishuBridgeAsync(const QString &trimmed, const QList<ChatMessage> &context);

    void load();
    void save();
    void applyConfigToClient();
    void refreshApiKeyFlag();
    void appendMessage(const QString &role, const QString &content, const QString &format = QString());
    void appendMessage(const QString &role, const QString &content, const QStringList &imagePaths,
                       const QString &format = QString());
    void appendMessageFull(const QString &role, const QString &content, const QStringList &imagePaths,
                           const QString &format, const QString &isoTime,
                           const QString &reasoning, const QJsonArray &tools,
                           const QJsonArray &files = QJsonArray(),
                           const QJsonArray &steps = QJsonArray());
    void clearTurnMeta() { m_toolLoop->clearTurnMeta(); }   // T-1024：内联（S10）
    // T-1033（D-138）：对话防死循环——定义在 ConversationLoopGuard.cpp（S10 门面瘦身）。
    void resetLoopGuard();
    // T-1034（D-139）：新对话前复位可能正在跑的连接探针（定义在 ConversationLoopGuard.cpp）。
    void abortActiveProbe();
    QStringList currentToolNames() const;
    void resetToolLoop();
    QJsonArray buildToolsJson() const;
    void connectLlm();
    QList<ChatMessage> buildContext() const;
    void wireUnits();
    void setBusy(bool b);
    void setError(const QString &e, const QString &advice = QString());
    void clearError();
    // T-1039（D-143）：错误分类落地（建议/限流冷却），定义在 ConversationLoopGuard.cpp（S10 门面瘦身）。
    void applyFailure(int requestId, const QString &message);
    void reloadHistory(const QJsonArray &messages);

    ILlmClient *m_llm = nullptr;
    ICredentialStore *m_creds = nullptr;
    CapabilityBus *m_bus = nullptr;
    LocalSkillRouter *m_skills = nullptr;
    // T-1037（D-142）：每轮发请求前按本轮文本重算（含带图片/附件消息），不跨消息残留。
    bool m_suppressTools = false;
    FeishuBridge m_feishuBridge;
    CapabilityContextProvider m_capCtx;
    // T-1015（D）：限流冷却窗口（402 Retry after 解析）——窗口内新消息降级提示，不发请求。
    QDateTime m_rateLimitUntil;
    QString m_lastUserText;

    SessionStore *m_sessions = nullptr;
    AttachmentIntake *m_attach = nullptr;
    ToolLoopController *m_toolLoop = nullptr;
    MessageFacade *m_facade = nullptr;
    ChatScrollController *m_scroll = nullptr;

    QJsonArray m_history;
    QString m_baseUrlCache;
    QString m_modelCache;
    QString m_streamingText;
    QStringList m_pendingReplyImages;
    QString m_lastError;
    // T-1039（D-143）：结构化错误分类（由 errorClassified 记录，onFailed 消费一次即清）。
    QString m_lastErrorAdvice;
    int m_clsRequest = 0;
    int m_clsKind = 0;
    QString m_clsAdvice;
    int m_activeRequest = 0;
    int m_panelRequestCount = 0;
    bool m_busy = false;
    bool m_enabled = false;
    bool m_initialized = false;
    bool m_apiKeySet = false;
    QList<ChatMessage> m_lastContext;
    QTimer *m_streamTimer = nullptr;
    // T-1033（D-138）：防死循环护栏状态——本轮是否已为「伪工具调用」重试过（只重试一次）；
    // 下次做流式复读检测的文本长度门槛（节流，避免每段增量都全量扫描）。
    bool m_pseudoRetry = false;
    int m_nextRepeatCheckAt = 0;

    ConnProbe *m_probe = nullptr;
    static QString apiKeyCredKey() { return QStringLiteral("llm.apiKey"); }
};

} // namespace DeskMate

#endif // CONVERSATIONEXTENSION_H