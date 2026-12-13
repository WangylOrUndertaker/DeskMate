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
    // 返回请求 id；同一时刻只允许一个进行中的请求，新的请求会取消旧的。
    virtual int chat(const QList<ChatMessage> &messages) = 0;

    // 取消进行中的请求（已生成的部分内容不回滚）
    virtual void cancel() = 0;

    // 是否有请求进行中
    virtual bool isBusy() const = 0;

signals:
    // 收到一段增量文本（逐字输出）
    void deltaReceived(int requestId, const QString &text);
    // T-255：回复中途收到一张图片（模型返回 image_url / 多模态数组形式时）。
    // 为什么单独一个信号而不是塞进 finished：流式回复的图可能先于文字到达，
    // 也可能有多张；单独信号能让调用方立刻落盘并渲染，不必等整条回复结束。
    // path 是本地临时文件路径（由集成层下载后写盘），调用方负责在合适时机清理。
    void imageReceived(int requestId, const QString &path);
    // 回复结束（完整文本一次性给出，便于持久化）
    void finished(int requestId, const QString &fullText);
    // 出错（网络/鉴权/额度/解析），message 为用户可读的中文说明
    void failed(int requestId, const QString &message);
};

} // namespace SpiritPet

#endif // ILLMCLIENT_H
