#ifndef ILLMCLIENT_H
#define ILLMCLIENT_H

#include <QObject>
#include <QString>
#include <QStringList>
#include <QJsonArray>
#include <QJsonObject>
#include <functional>

namespace DeskMate {

// 大模型对话配置（用户可在设置面板随时修改，T-205）。
// D-92：免费通道已删除——只有用户配置的付费 OpenAI 兼容接口，
// 地址+模型+密钥齐全才算配置完整（authOptional 随之删除）。
struct LlmConfig {
    QString baseUrl;   // 接口基础地址，如 https://ark.cn-beijing.volces.com/api/plan/v3
    QString apiKey;    // 密钥（只存凭据管理器，不落明文）
    QString model;     // 模型名，如 glm-5.3-flash

    bool isComplete() const {
        return !baseUrl.isEmpty() && !model.isEmpty() && !apiKey.isEmpty();
    }
};

// 模型发起的一次工具调用（OpenAI tool_calls 元素，D-92）。
struct ToolCall {
    QString id;         // 服务端给的调用 id，回传结果时必须原样带上
    QString name;       // 工具名（对应 CapabilityBus::ToolSpec::name）
    QString arguments;  // JSON 字符串（流式分片累积而成，可能为空串="{}"）
};

// 一条对话消息（与 OpenAI 的 role 约定一致：system / user / assistant）
//
// T-240（用户 2026-12-11："调用的模型如何支持图片，我需要在对话框支持图片。
// 我发送的内容也需要支持图片"）：新增 imagePaths。
// 为什么用本地路径而不是 base64 存进消息结构：
//   ① 图片可能有几 MB，塞进每轮上下文会让请求体暴涨、也会撑大对话历史文件；
//   ② 只有**真正要发出去的那一刻**才需要 base64，读文件属于 IO，放在集成层做更合适；
//   ③ 用户的历史记录里保留路径即可，界面按路径直接渲染缩略图。
// 注意：只有**用户**消息会带图片（模型不会返回图片，本项目未接入图片生成）。
struct ChatMessage {
    QString role;
    QString content;
    // 本条消息附带的本地图片绝对路径。
    // user 消息 = 用户要发给模型的图；assistant 消息 = 模型回复里的图（T-255 起支持）。
    QStringList imagePaths;

    // ---- D-92：工具循环上下文 ----
    // assistant 消息：模型本轮发起的工具调用（有 toolCalls 时 content 可为空）。
    QList<ToolCall> toolCalls;
    // tool 消息：对应哪次调用的 id（role=="tool" 时必填）。
    QString toolCallId;

    bool hasImages() const { return !imagePaths.isEmpty(); }
};

// 集成层接口：大模型对话客户端（OpenAI 兼容接口，事实标准；换厂商只改配置）。
//
// 设计约定：
//   - 异步流式：回复边生成边回调，首字延迟最低；不阻塞 GUI 线程
//   - 可取消：用户关面板/退出程序时必须能立刻中断请求（评审风险 c）
//   - 错误以信号报出，调用方不得假设一定会收到 finished
class ILlmClient : public QObject
{
    Q_OBJECT
public:
    explicit ILlmClient(QObject *parent = nullptr) : QObject(parent) {}
    ~ILlmClient() override = default;

    // 更新配置（设置面板保存后调用，立即对下一次请求生效）
    virtual void setConfig(const LlmConfig &config) = 0;
    virtual LlmConfig config() const = 0;

    // 是否已配置完整（地址/密钥/模型齐全）
    virtual bool isConfigured() const = 0;

    // 发起一次流式对话。messages 为完整上下文（含历史）。
    // tools 非空时随请求发出 OpenAI function calling 声明（D-92）；
    // 模型若选择调用工具，本轮以 toolCallsReceived 结束（正文可能为空，属正常）。
    // 返回请求 id；同一时刻只允许一个进行中的请求，新的请求会取消旧的。
    virtual int chat(const QList<ChatMessage> &messages,
                     const QJsonArray &tools = QJsonArray()) = 0;

    virtual int chatWithConfig(const LlmConfig &config,
                               const QList<ChatMessage> &messages,
                               const QJsonArray &tools = QJsonArray()) = 0;

    // 取消进行中的请求（已生成的部分内容不回滚）
    virtual void cancel() = 0;

    // 是否有请求进行中
    virtual bool isBusy() const = 0;

signals:
    // 收到一段增量文本（逐字输出）
    void deltaReceived(int requestId, const QString &text);
    // T-999（D-116）：收到一段模型思考过程（reasoning / reasoning_content 增量）。
    // 与正文分开报：正文进气泡，思考过程进可折叠卡片，不混在回答里。
    void reasoningReceived(int requestId, const QString &text);
    // T-255：回复中途收到一张图片（模型返回 image_url / 多模态数组形式时）。
    // 为什么单独一个信号而不是塞进 finished：流式回复的图可能先于文字到达，
    // 也可能有多张；单独信号能让调用方立刻落盘并渲染，不必等整条回复结束。
    // path 是本地临时文件路径（由集成层下载后写盘），调用方负责在合适时机清理。
    void imageReceived(int requestId, const QString &path);
    // 回复结束（完整文本一次性给出，便于持久化）
    void finished(int requestId, const QString &fullText);
    // D-92：模型本轮选择调用工具（finish_reason=tool_calls）。
    // 与 finished 互斥：收到本信号表示"还没答完，先执行工具再续问"。
    void toolCallsReceived(int requestId, const QList<ToolCall> &calls);
    // 出错（网络/鉴权/额度/解析），message 为用户可读的中文说明
    void failed(int requestId, const QString &message);
    // T-1039（D-143）：结构化错误分类（在 failed 之前同步发出；kind 为 LlmErrorKind 值）。
    // 旧实现/测试替身不发此信号时，对话层按 failed 文本回退分类（llmClassifyMessage）。
    void errorClassified(int requestId, int kind, const QString &advice);
};

} // namespace DeskMate

#endif // ILLMCLIENT_H
