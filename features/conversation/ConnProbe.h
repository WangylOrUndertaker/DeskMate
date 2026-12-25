#ifndef CONNPROBE_H
#define CONNPROBE_H

#include <QObject>
#include <QString>
#include <QJsonArray>
#include <functional>

#include "integration/ILlmClient.h"

namespace DeskMate {

// T-1033（D-138）：两步探针。
//   第一步：文本探针（只回复一个字）→ 判断连通性（原有行为，文案不变）；
//   第二步：函数调用探针（带一个 __desk_probe__ 工具）→ 判断服务端是否真的返回
//           原生 tool_calls（vLLM/Qwen3 未开 --enable-auto-tool-choice 时只会把调用写成文字）。
// 结果记入 conn-state.json（toolCallsSupported，bool，仅已知时写）并在 connCheckText 追加说明。
class ConnProbe : public QObject
{
    Q_OBJECT
public:
    using ConfiguredFn = std::function<bool()>;
    using ChatFn = std::function<int(const QList<ChatMessage> &, const QJsonArray &tools)>;
    using ChatWithConfigFn = std::function<int(const LlmConfig &, const QList<ChatMessage> &,
                                               const QJsonArray &tools)>;
    using SavedConfigFn = std::function<LlmConfig()>;

    explicit ConnProbe(QObject *parent = nullptr);

    void setConfigured(ConfiguredFn f) { m_configured = std::move(f); }
    void setChat(ChatFn f) { m_chat = std::move(f); }
    void setChatWithConfig(ChatWithConfigFn f) { m_chatWithConfig = std::move(f); }
    void setSavedConfig(SavedConfigFn f) { m_savedConfig = std::move(f); }

    void load();
    void check();
    void checkWithConfig(const LlmConfig &config);
    void clearDraftResult();
    void syncDraftToSaved(const LlmConfig &config);
    void restoreOnStartup();
    void onFinished(int requestId, const QString &fullText);
    void onFailed(int requestId, const QString &message);
    void onToolCalls(int requestId, const QList<ToolCall> &calls);
    // T-1034（D-139）：探针请求被别的请求打断（用户发言会让底层客户端 cancel 当前探针，
    // 而 cancel 不会触发 finished/failed）→ 复位探针状态：清 checking/请求号/步骤，
    // **不写失败、不污染 conn-state.json**；草稿模式回到「未测」而不是卡在「正在检查…」。
    void abortCheck();

    QString lastModelOkAt() const { return m_lastModelOkAt; }
    QString lastModelFailReason() const { return m_lastModelFailReason; }
    QString connCheckText() const;
    bool connChecking() const { return m_connChecking; }
    int requestId() const { return m_connCheckRequestId; }
    void clearRequest() { m_connCheckRequestId = 0; }
    // T-1033（D-138）：原生函数调用能力探针结果：-1 未知 / 0 不支持 / 1 支持。
    int toolCallsSupported() const
    { return m_draftMode ? m_draftToolCallsSupported : m_lastToolCallsSupported; }

signals:
    void connCheckChanged();

private:
    void save();
    void failIncomplete(bool draft);
    void finishDraft(const QString &okAt, const QString &failReason);
    void startStep1();
    void startStep2();
    void finishStep2(int toolSupported);
    int sendStep(const QList<ChatMessage> &probe, const QJsonArray &tools);
    static QString connStatePath();
    ConfiguredFn m_configured;
    ChatFn m_chat;
    ChatWithConfigFn m_chatWithConfig;
    SavedConfigFn m_savedConfig;
    QString m_lastModelOkAt;
    QString m_lastModelFailReason;
    int m_lastToolCallsSupported = -1;
    int m_draftToolCallsSupported = -1;
    bool m_connChecking = false;
    int m_connCheckRequestId = 0;
    int m_probeStep = 0;          // 0 空闲 / 1 文本探针 / 2 函数调用探针
    QString m_probeOkAt;          // 第一步成功时间（第二步结束才落盘）
    bool m_probeIsDraft = false;
    bool m_discardDraft = false;
    bool m_draftMode = false;
    QString m_draftOkAt;
    QString m_draftFailReason;
    LlmConfig m_draftConfig;
};

} // namespace DeskMate

#endif // CONNPROBE_H
