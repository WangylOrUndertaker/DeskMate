#ifndef ILLMCLIENT_H
#define ILLMCLIENT_H

#include <QObject>
#include <QString>
#include <QStringList>
#include <functional>

namespace SpiritPet {

// 大模型对话配置（用户可在设置面板随时修改，T-205）。
struct LlmConfig {
    QString baseUrl;   // 接口基础地址，如 https://ark.cn-beijing.volces.com/api/plan/v3
    QString apiKey;    // 密钥（只存凭据管理器，不落明文）
    QString model;     // 模型名，如 glm-5.3-flash
    bool authOptional = false;   // true = 免密钥端点（内置默认通道），isComplete() 不要求 apiKey

    bool isComplete() const {
        return !baseUrl.isEmpty() && !model.isEmpty() && (authOptional || !apiKey.isEmpty());
    }
};

// 一条对话消息（与 OpenAI 的 role 约定一致：system / user / assistant）
struct ChatMessage {
    QString role;
    QString content;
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
    // 返回请求 id；同一时刻只允许一个进行中的请求，新的请求会取消旧的。
    virtual int chat(const QList<ChatMessage> &messages) = 0;

    // 取消进行中的请求（已生成的部分内容不回滚）
    virtual void cancel() = 0;

    // 是否有请求进行中
    virtual bool isBusy() const = 0;

signals:
    // 收到一段增量文本（逐字输出）
    void deltaReceived(int requestId, const QString &text);
    // 回复结束（完整文本一次性给出，便于持久化）
    void finished(int requestId, const QString &fullText);
    // 出错（网络/鉴权/额度/解析），message 为用户可读的中文说明
    void failed(int requestId, const QString &message);
};

} // namespace SpiritPet

#endif // ILLMCLIENT_H
