#ifndef CONVERSATIONEXTENSION_H
#define CONVERSATIONEXTENSION_H

#include <QObject>
#include <QJsonObject>
#include <QJsonArray>
#include <QDateTime>

#include "interfaces/IFeature.h"
#include "integration/ILlmClient.h"

namespace SpiritPet {

class CapabilityBus;
class ICredentialStore;

// AI 对话扩展（D-19 / T-205 + T-206）。
//
// 定位：办公助手"可对话"的第一步——点击宠物弹出侧边对话卡片，直接和大模型聊天。
// 与 WorkBuddy 无关：模型接口地址/密钥/模型名全部由用户在设置里配置，可随时更换。
//
// 架构：
//   - 本类是 IFeature 扩展，经 ExtensionManager 注册，内核不引用本类（可整目录删除）
//   - LLM 客户端经 ILlmClient 抽象注入（integration/ 实现在组合根创建），扩展只依赖接口
//   - 对话卡片是独立 QML 窗口（ChatPanel.qml），经 context property "conversation" 绑定本对象
//   - 情绪联动：回复完成时按内容极性触发 happy/confused 叠加态（经 std::function 注入，
//     避免扩展直接依赖 PetEngine）
//
// 数据：历史持久化到 ~/.workbuddy/pet-conversation.json（最近 50 条，QSaveFile 原子写）
//       密钥不在此处——apiKey 只存 Windows 凭据管理器，经 ICredentialStore 读写
class ConversationExtension : public QObject, public IFeature
{
    Q_OBJECT
    // 供 QML 绑定的状态
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString streamingText READ streamingText NOTIFY streamingChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY errorChanged)
    Q_PROPERTY(bool configured READ configured NOTIFY configChanged)
    Q_PROPERTY(QVariantList messages READ messages NOTIFY messagesChanged)   // 每项 {role, content}
    Q_PROPERTY(QString apiBaseUrl READ apiBaseUrl NOTIFY configChanged)
    Q_PROPERTY(QString apiModel READ apiModel NOTIFY configChanged)
    Q_PROPERTY(bool apiKeySet READ apiKeySet NOTIFY configChanged)
    Q_PROPERTY(bool fallbackUsed READ fallbackUsed NOTIFY configChanged)   // 本次会话是否已切到备用通道
    Q_PROPERTY(QString fallbackModel READ fallbackModel NOTIFY configChanged)
    Q_PROPERTY(QString fallbackBaseUrl READ fallbackBaseUrl NOTIFY configChanged)
    Q_PROPERTY(bool usingDefault READ usingDefault NOTIFY configChanged)   // 当前是否走内置默认（免费）通道
    Q_PROPERTY(QString defaultModel READ defaultModel CONSTANT)            // 内置默认通道的模型名（设置页展示用）
    Q_PROPERTY(bool customEnabled READ customEnabled NOTIFY configChanged)  // 用户是否已在设置里开启自定义接口
    Q_PROPERTY(bool customReady READ customReady NOTIFY configChanged)     // 自定义配置是否完整（地址+模型+密钥）
    Q_PROPERTY(QString importError READ importError NOTIFY importResult)   // 最近一次导入失败的中文原因（成功时为空）
    Q_PROPERTY(bool customDirty READ customDirty NOTIFY configChanged)     // 导入后尚未写入的配置（"保存"按钮据此显示）
    Q_PROPERTY(bool fallbackEnabled READ fallbackEnabled NOTIFY configChanged)  // 备用通道开关（T-212，默认关闭）
    Q_PROPERTY(bool fallbackReady READ fallbackReady NOTIFY configChanged)      // 备用配置是否完整（地址+模型+密钥）
    Q_PROPERTY(bool fallbackAvailable READ fallbackAvailable NOTIFY configChanged)  // 备用通道是否可用（T-223：须先启用自定义接口）

public:
    // 内置默认通道（T-209）：免密钥的公共 AI 服务，开箱即用。
    // 默认始终走它；只有用户在设置里主动打开"使用自定义接口"开关、且自定义配置完整时才改用自定义接口。
    // 注意：公共端点无服务保障、对话内容会发往第三方——设置页必须如实告知，由用户决定是否改用自己的接口。
    static QString defaultBaseUrl() { return QStringLiteral("https://text.pollinations.ai/openai"); }
    static QString defaultModel() { return QStringLiteral("openai"); }
    // 自定义接口开关的持久化键（存放在对话扩展私有状态文件里）
    static QString customEnabledKey() { return QStringLiteral("customEnabled"); }
    // 备用通道开关的持久化键（T-212）
    static QString fallbackEnabledKey() { return QStringLiteral("fallbackEnabled"); }
    // 情绪触发回调（组合根用 PetEngine::simulateClickInteraction / triggerConfused 等填充）
    using MoodTrigger = std::function<void(const QString &mood)>;

    // 飞书查询桥（REQ-232）：组合根注入，把"查飞书数据"这件事委托出去。
    // 参数：用户原话 → 成功则写 dataOut（原始数据 JSON 文本）；失败写 errorOut。
    // 返回命中的能力 id；空字符串表示这句话不是在问飞书（正常走普通聊天）。
    // 用 std::function 而不是直接持有 FeishuExtension：两个扩展之间不硬绑定，
    // 删掉飞书扩展时对话功能照常工作（只是不再识别飞书意图）。
    using FeishuBridge = std::function<QString(const QString &userText,
                                               QString *dataOut,
                                               QString *errorOut)>;

    ConversationExtension(ILlmClient *llm, ICredentialStore *creds, QObject *parent = nullptr);
    ~ConversationExtension() override;

    // ---- IFeature ----
    FeatureManifest manifest() const override;
    void initialize() override;
    void setEnabled(bool enabled) override;
    bool isEnabled() const override { return m_enabled; }
    void shutdown() override;   // 持有 llm/creds 指针，必须解除（铁律 12）

    // 注入情绪触发器（组合根调用；PetEngine 不可直接被扩展依赖）
    void setMoodTrigger(MoodTrigger trigger);

    // 注入飞书查询桥（组合根调用；REQ-232）
    void setFeishuBridge(FeishuBridge bridge) { m_feishuBridge = std::move(bridge); }

    // ---- QML 可调用 ----
    // 发送一条用户消息并请求回复；返回 false 表示未配置/正在忙/内容为空
    Q_INVOKABLE bool sendMessage(const QString &text);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void clearHistory();

    // 配置保存（设置面板调用）：apiKey 非空时才写入凭据管理器（空 = 保持原值）
    Q_INVOKABLE void saveApiConfig(const QString &baseUrl, const QString &model, const QString &apiKey);
    // 自定义接口开关（T-210）：默认关闭 = 始终走内置免费通道；打开后若自定义配置完整则改走自定义接口
    Q_INVOKABLE void setCustomEnabled(bool enabled);
    // 从配置文件导入自定义接口（T-211）：文件格式 {"baseUrl":"...","model":"...","apiKey":"..."}。
    // 只读取不启用——导入后仍需用户保存并打开开关才生效。返回 false = 文件读不了或内容不完整。
    Q_INVOKABLE bool importCustomConfig(const QString &path);
    // 备用通道（主 key 额度用尽时自动切换；key 直接计费）：参数为空 = 保持原值
    Q_INVOKABLE void saveFallbackConfig(const QString &baseUrl, const QString &model, const QString &apiKey);
    // 备用通道开关（T-212）：默认关闭 = 额度用尽时直接如实报错，不再自动切换；
    // 打开且备用配置完整时才允许自动切换（避免在用户不知情时产生计费调用）
    Q_INVOKABLE void setFallbackEnabled(bool enabled);
    bool fallbackEnabled() const { return m_fallbackEnabled; }
    bool fallbackReady() const;
    // 备用通道是否**可用**（T-223）：只有用户启用了自定义接口、且自定义配置完整时才可用。
    //
    // 理由：备用通道的语义是"自定义接口额度用尽时切到备用计费接口"。走内置免费通道时
    // 根本不存在"额度用尽"这回事（免费通道失败就是失败，切到付费接口属于替用户花钱）。
    // 所以免费通道下这个开关必须是**禁用状态**，而不是"默认打开、让用户自己去关"。
    bool fallbackAvailable() const;
    // 是否允许使用备用通道 = 可用（启用自定义接口且配置完整）&& 开关打开 && 备用配置完整。
    // applyFallbackConfig() 的唯一准入条件，也供断言直接验证真实判定路径。
    bool canUseFallback() const;
    // 清除已保存的密钥
    Q_INVOKABLE void clearApiKey();

    // ---- QML 可读 ----
    bool busy() const { return m_busy; }
    QString streamingText() const { return m_streamingText; }
    QString lastError() const { return m_lastError; }
    bool configured() const;
    QJsonArray messagesJson() const;    // 原始 JSON 数组（命令通道/持久化用）
    QVariantList messages() const;      // QML ListView 可直接使用的数组（每项 QVariantMap）
    QString apiBaseUrl() const;
    QString apiModel() const;
    bool apiKeySet() const;
    bool fallbackUsed() const { return m_fallbackActive; }
    QString fallbackModel() const { return m_backupModelCache; }
    QString fallbackBaseUrl() const { return m_backupBaseUrlCache; }
    bool usingDefault() const { return m_usingDefault; }
    bool customEnabled() const { return m_customEnabled; }
    bool customReady() const { return !m_baseUrlCache.isEmpty() && !m_modelCache.isEmpty() && m_apiKeySet; }
    QString importError() const { return m_importError; }
    bool customDirty() const { return m_customDirty; }

    // 持久化文件路径（供 selftest 断言）
    static QString storagePath();

    // 诊断：openPanel() 被调用的累计次数（确认 QML→C++ 调用链是否通畅）
    int panelRequestCount() const { return m_panelRequestCount; }

    // 测试钩子：直接向历史注入一条消息（不经网络），供 selftest 验证气泡渲染。
    // 返回注入前的历史长度，供调用方恢复（selftest 不得破坏用户真实对话记录）。
    Q_INVOKABLE int injectMessageForTest(const QString &role, const QString &content);
    // 测试钩子：把历史截断到指定长度（配合 injectMessageForTest 恢复现场）
    Q_INVOKABLE void truncateHistoryForTest(int length);

signals:
    void busyChanged();
    void streamingChanged();
    void errorChanged();
    void configChanged();
    void importResult();       // 导入自定义配置结束（成功或失败；失败原因见 importError）
    void messagesChanged();
    // 请求用户打开对话卡片（点击宠物时；由 main.cpp 创建/显示 ChatPanel 窗口）
    void panelRequested();

public slots:
    // 点击宠物时由组合根调用：打开面板 + 聚焦输入框
    void openPanel();

private slots:
    void onDelta(int requestId, const QString &text);
    void onFinished(int requestId, const QString &fullText);
    void onFailed(int requestId, const QString &message);

private:
    void load();
    void save();
    void applyConfigToClient();
    void setCustomEnabledRaw(bool enabled);   // 只改状态并持久化，不触碰界面相关标志
    void refreshApiKeyFlag();                 // 从凭据管理器刷新 m_apiKeySet
    bool applyFallbackConfig();          // 切到备用通道；返回 false = 无可用备用配置
    void appendMessage(const QString &role, const QString &content);
    QString detectMood(const QString &reply) const;
    bool isQuotaError(const QString &msg) const;   // 判断是否"额度用尽"（触发 fallback 的条件）

    ILlmClient *m_llm = nullptr;
    ICredentialStore *m_creds = nullptr;
    MoodTrigger m_moodTrigger;
    FeishuBridge m_feishuBridge;   // 飞书查询桥（未注入时飞书意图识别不生效）

    QJsonArray m_history;         // [{role, content}]，只保留最近 kMaxMessages 条
    QString m_baseUrlCache;       // 本扩展私有的接口配置（随对话历史一起持久化）
    QString m_modelCache;
    QString m_backupModelCache;   // 备用通道模型名
    QString m_backupBaseUrlCache; // 备用通道接口地址（计费接口与 plan 接口路径不同）
    QString m_streamingText;      // 正在生成的回复（逐字增长）
    QString m_lastError;
    int m_activeRequest = 0;      // 进行中的请求 id；0 表示无
    int m_panelRequestCount = 0;  // openPanel() 累计调用次数（诊断用）
    bool m_busy = false;
    bool m_enabled = false;
    bool m_initialized = false;
    bool m_apiKeySet = false;
    bool m_fallbackActive = false;   // 当前请求是否走备用通道
    bool m_fallbackTried = false;    // 本轮对话是否已尝试过 fallback（避免循环重试）
    bool m_usingDefault = false;     // 当前是否走内置默认（免费）通道
    bool m_customEnabled = false;    // 用户是否主动开启了自定义接口（默认 false = 走免费通道）
    bool m_customDirty = false;      // 导入了配置但还没点"保存"
    bool m_fallbackEnabled = false;  // 备用通道开关（T-212，默认 false = 额度用尽只报错不切换）
    QString m_importError;           // 最近一次导入失败的原因（中文，直接显示给用户）
    QString m_pendingApiKey;         // 导入所得、尚未保存的密钥（只在内存里，点"保存"才进凭据管理器）
    QList<ChatMessage> m_lastContext;   // 最近一次发送的上下文（fallback 重发用）

    static constexpr int kMaxMessages = 50;
    static QString apiKeyCredKey() { return QStringLiteral("llm.apiKey"); }
    static QString backupKeyCredKey() { return QStringLiteral("llm.apiKey.backup"); }
};

} // namespace SpiritPet

#endif // CONVERSATIONEXTENSION_H
