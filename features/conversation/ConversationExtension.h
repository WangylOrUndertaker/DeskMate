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
    Q_PROPERTY(QJsonArray messages READ messages NOTIFY messagesChanged)   // 每项 {role, content}
    Q_PROPERTY(QString apiBaseUrl READ apiBaseUrl NOTIFY configChanged)
    Q_PROPERTY(QString apiModel READ apiModel NOTIFY configChanged)
    Q_PROPERTY(bool apiKeySet READ apiKeySet NOTIFY configChanged)

public:
    // 情绪触发回调（组合根用 PetEngine::simulateClickInteraction / triggerConfused 等填充）
    using MoodTrigger = std::function<void(const QString &mood)>;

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

    // ---- QML 可调用 ----
    // 发送一条用户消息并请求回复；返回 false 表示未配置/正在忙/内容为空
    Q_INVOKABLE bool sendMessage(const QString &text);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void clearHistory();

    // 配置保存（设置面板调用）：apiKey 非空时才写入凭据管理器（空 = 保持原值）
    Q_INVOKABLE void saveApiConfig(const QString &baseUrl, const QString &model, const QString &apiKey);
    // 清除已保存的密钥
    Q_INVOKABLE void clearApiKey();

    // ---- QML 可读 ----
    bool busy() const { return m_busy; }
    QString streamingText() const { return m_streamingText; }
    QString lastError() const { return m_lastError; }
    bool configured() const;
    QJsonArray messages() const;
    QString apiBaseUrl() const;
    QString apiModel() const;
    bool apiKeySet() const;

    // 持久化文件路径（供 selftest 断言）
    static QString storagePath();

    // 诊断：openPanel() 被调用的累计次数（确认 QML→C++ 调用链是否通畅）
    int panelRequestCount() const { return m_panelRequestCount; }

signals:
    void busyChanged();
    void streamingChanged();
    void errorChanged();
    void configChanged();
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
    void appendMessage(const QString &role, const QString &content);
    QString detectMood(const QString &reply) const;

    ILlmClient *m_llm = nullptr;
    ICredentialStore *m_creds = nullptr;
    MoodTrigger m_moodTrigger;

    QJsonArray m_history;         // [{role, content}]，只保留最近 kMaxMessages 条
    QString m_baseUrlCache;       // 本扩展私有的接口配置（随对话历史一起持久化）
    QString m_modelCache;
    QString m_streamingText;      // 正在生成的回复（逐字增长）
    QString m_lastError;
    int m_activeRequest = 0;      // 进行中的请求 id；0 表示无
    int m_panelRequestCount = 0;  // openPanel() 累计调用次数（诊断用）
    bool m_busy = false;
    bool m_enabled = false;
    bool m_initialized = false;
    bool m_apiKeySet = false;

    static constexpr int kMaxMessages = 50;
    static QString apiKeyCredKey() { return QStringLiteral("llm.apiKey"); }
};

} // namespace SpiritPet

#endif // CONVERSATIONEXTENSION_H
