#ifndef CONVERSATIONEXTENSION_H
#define CONVERSATIONEXTENSION_H

#include <QObject>
#include <QJsonObject>
#include <QJsonArray>
#include <QDateTime>

#include "interfaces/IFeature.h"
#include "integration/ILlmClient.h"

namespace DeskMate {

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
    Q_PROPERTY(bool usingDefault READ usingDefault NOTIFY configChanged)   // 当前是否走内置默认（免费）通道
    Q_PROPERTY(QString defaultModel READ defaultModel CONSTANT)            // 内置默认通道的模型名（设置页展示用）
    Q_PROPERTY(bool customEnabled READ customEnabled NOTIFY configChanged)  // 用户是否已在设置里开启自定义接口
    Q_PROPERTY(bool customReady READ customReady NOTIFY configChanged)     // 自定义配置是否完整（地址+模型+密钥）
    // T-243：设置页要能"直观看到模型通不通、上次什么时候通过"。
    // 用户原话："可以在设置页面，直观的知道是否连接成功模型，比如上一次连接成功模型，
    // 下一次打开软件还是需要保持连接"。
    Q_PROPERTY(QString lastModelOkAt READ lastModelOkAt NOTIFY connCheckChanged)
    Q_PROPERTY(QString lastModelFailReason READ lastModelFailReason NOTIFY connCheckChanged)
    Q_PROPERTY(QString connCheckText READ connCheckText NOTIFY connCheckChanged)
    Q_PROPERTY(bool connChecking READ connChecking NOTIFY connCheckChanged)
    // T-237：importError / customDirty 已删除——拖放导入功能按用户要求砍掉，
    // 只剩手动输入（输入即保存，"待保存"这个中间态不再存在）。

public:
    // 内置默认通道（T-209）：免密钥的公共 AI 服务，开箱即用。
    // 默认始终走它；只有用户在设置里主动打开"使用自定义接口"开关、且自定义配置完整时才改用自定义接口。
    // 注意：公共端点无服务保障、对话内容会发往第三方——设置页必须如实告知，由用户决定是否改用自己的接口。
    static QString defaultBaseUrl() { return QStringLiteral("https://text.pollinations.ai/openai"); }
    static QString defaultModel() { return QStringLiteral("openai"); }
    // 自定义接口开关的持久化键（存放在对话扩展私有状态文件里）
    static QString customEnabledKey() { return QStringLiteral("customEnabled"); }
    // 备用通道开关的持久化键（T-212）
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

    // 待办桥（T-276 / D-56）：组合根注入，把"解析并创建待办"委托出去。
    //
    // 与飞书桥的**本质差别**：飞书桥只取数（回答给模型组织），
    // 待办桥要**真的执行动作**（建一条待办）。所以它的返回不是数据，
    // 而是一个动作结果——由对话层直接把处理结果转述给用户，
    // **不交给模型去组织**。理由：这是"做了什么"，不是"知道什么"，
    // 让模型转述就有编造空间（用户最痛的失败就是"它说已经设好了"）。
    //
    // 返回结构：
    //   handled=false → 这句话与待办无关，正常走模型对话
    //   handled=true  → 已处理，reply 是要直接显示给用户的话
    struct TodoBridgeResult {
        bool handled = false;
        QString reply;        // 直接呈现给用户的话（建成告知 / 反问 / 错误）
        bool created = false; // 是否真的建成了（供断言与测试区分"建了"和"问了"）
    };
    using TodoBridge = std::function<TodoBridgeResult(const QString &userText)>;

    // 任务查询桥（T-946 / D-80）：「我有什么任务」→ 程序直接列出真实任务。
    // 与待办桥同模式：handled=true 时 reply 直接呈现给用户，**不经模型转述**
    //（任务列表是确定事实，让模型转述就有编造空间）。
    // 返回结构复用 TodoBridgeResult 的 handled/reply 语义（created 恒 false）。
    using TaskQueryBridge = std::function<TodoBridgeResult(const QString &userText)>;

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

    // 注入待办桥（组合根调用；T-276 / D-56）
    void setTodoBridge(TodoBridge bridge) { m_todoBridge = std::move(bridge); }

    // 注入任务查询桥（组合根调用；T-946 / D-80）
    void setTaskQueryBridge(TaskQueryBridge bridge) { m_taskQueryBridge = std::move(bridge); }

    // 供进程内断言驱动待办桥（命令通道 todo-say 用）。
    //
    // 为什么放在这里而不是组合根：桥的**持有者**是本类（m_todoBridge）。
    // 组合根若另存一份去调用，验的就是复制品；从本类转发才保证
    // "断言走的桥"与"用户说话时走的桥"是同一个对象。
    // 返回 handled 与 reply 的扁平结构，不暴露 TodoBridgeResult 之外的细节。
    Q_INVOKABLE QString invokeTodoBridgeForTest(const QString &text, bool *handledOut);

    // 供进程内断言/命令通道驱动任务查询桥（T-946）。与待办桥同理：
    // 走对话里同一份 m_taskQueryBridge 对象，验的才是真实链路。
    Q_INVOKABLE QString invokeTaskQueryBridgeForTest(const QString &text, bool *handledOut);

    // ---- QML 可调用 ----
    // 发送一条用户消息并请求回复；返回 false 表示未配置/正在忙/内容为空
    Q_INVOKABLE bool sendMessage(const QString &text);
    // T-240：带图片发送（用户 2026-12-11："我发送的内容也需要支持图片"）。
    // imagePaths 为本地绝对路径；内部会过滤不存在的文件与超大图片，
    // 并在免费通道下明确拒绝（该通道实测不支持图片输入）。
    Q_INVOKABLE bool sendMessageWithImages(const QString &text, const QStringList &imagePaths);
    // 当前通道是否支持图片输入（QML 据此决定粘贴时是否放行，避免用户粘了才被拒）
    Q_INVOKABLE bool supportsImages() const;
    // 2026-12-14 删除了 pickImageFile()（原生选图对话框）：发图入口改成输入框
    // Ctrl+V 粘贴后它已 0 调用点。为什么当年走 C++ 而不是 QML 两个方案的选型记录
    // 在 TASKS.md T-239，删代码不丢信息。
    // T-253：把剪贴板里的图片落成临时文件，返回绝对路径；剪贴板没有图片时返回空。
    // 存在意义是"减少入口"——用户直接 Ctrl+V 粘贴截图即可，这是发图的唯一入口。
    // 内部已做体积上限校验（超 kMaxImageBytes 返回空并设置 lastError）。
    Q_INVOKABLE QString saveClipboardImage();
    // T-967：剪贴板里是否有可用图片（不落盘、不改 lastError）。
    // 为什么需要它：原来 QML 对 Ctrl+V 无条件 accepted=true 再调 saveClipboardImage()，
    // 剪贴板里只有文字时该方法返回空串、且不设置任何错误 → **文字既没进输入框，
    // 也没有任何提示**，"编辑框不支持复制"的体感就是这么来的。
    // QML 现在先问这一句：有图才走贴图，否则把 Ctrl+V 交还给 TextArea 正常粘贴。
    Q_INVOKABLE bool clipboardHasImage() const;
    // T-967：把指定文本写入系统剪贴板（消息右键"复制"用）。
    // 为什么放 C++ 而不是 QML：铁律 4 / R8 禁止 QML 做 IO，剪贴板同属进程外资源。
    Q_INVOKABLE void copyTextToClipboard(const QString &text);
    // T-967：把第 index 条消息的**全文**写入剪贴板（右键菜单"复制全文"用）。
    // 返回是否复制成功（下标越界或内容为空返回 false，由 QML 决定是否提示）。
    Q_INVOKABLE bool copyMessageToClipboard(int index);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void clearHistory();

    // 配置保存（设置面板调用）：apiKey 非空时才写入凭据管理器（空 = 保持原值）
    Q_INVOKABLE void saveApiConfig(const QString &baseUrl, const QString &model, const QString &apiKey);
    // 自定义接口开关（T-210）：默认关闭 = 始终走内置免费通道；打开后若自定义配置完整则改走自定义接口
    Q_INVOKABLE void setCustomEnabled(bool enabled);
    // T-237：importCustomConfig() 已删除（用户："拖入密钥这个功能砍掉，只需要手动输入就行"）。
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
    bool usingDefault() const { return m_usingDefault; }
    bool customEnabled() const { return m_customEnabled; }
    bool customReady() const { return !m_baseUrlCache.isEmpty() && !m_modelCache.isEmpty() && m_apiKeySet; }

    // ---- 模型连通性自检（T-243）----
    // 用户诉求："设置页面能直观知道是否连接成功模型，比如上一次连接成功模型"。
    //
    // 做法：发一个**最小**请求（一句话、不要长回答）走真实链路，把结果落盘。
    // 为什么必须真发一次而不是"看配置齐不齐"：配置齐 ≠ 能用。密钥过期、地址写错、
    // 模型名不存在、额度用尽——这些都只有真请求才知道，而用户正是因为
    // "看着配好了、用起来报错"才提这个需求的。
    Q_INVOKABLE void checkModelConnection();

    // 启动时恢复 AI 接口连接（T-249）。
    //
    // 用户诉求原话："ai配置和飞书配置，如果上一次打开配置了的话，需要登陆后直接连接，
    // 不需要我主动给你说"。也就是说：配过一次就该一直连着，不该每次开机再去点一下。
    //
    // 与 checkModelConnection() 的区别只在**调用时机与失败处理**：
    //   · checkModelConnection() 是用户主动点的，失败原因必须如实显示；
    //   · 本方法在启动时静默调用，**走内置免费通道时直接返回**——免费通道是内置的、
    //     不是用户配的，它通不通不该在开机时替用户判断，更不能因此落一条红字。
    //     （判据必须用 `m_usingDefault`，不能用 `isConfigured()`：后者对免费通道恒真。）
    void restoreModelConnectionOnStartup();

    QString lastModelOkAt() const { return m_lastModelOkAt; }
    QString lastModelFailReason() const { return m_lastModelFailReason; }
    QString connCheckText() const;
    bool connChecking() const { return m_connChecking; }

    // 持久化文件路径（供 selftest 断言）
    static QString storagePath();

    // 诊断：openPanel() 被调用的累计次数（确认 QML→C++ 调用链是否通畅）
    int panelRequestCount() const { return m_panelRequestCount; }

    // 测试钩子：直接向历史注入一条消息（不经网络），供 selftest 验证气泡渲染。
    // 返回注入前的历史长度，供调用方恢复（selftest 不得破坏用户真实对话记录）。
    Q_INVOKABLE int injectMessageForTest(const QString &role, const QString &content);
    // 测试钩子：把历史截断到指定长度（配合 injectMessageForTest 恢复现场）
    Q_INVOKABLE void truncateHistoryForTest(int length);

    // T-254：把消息正文转成"链接可点、其余照旧"的安全富文本（供 QML 的 StyledText 用）。
    //
    // 为什么放在 C++ 而不是 QML 的 JS 函数：
    //   ① **可被断言覆盖**。安全边界放在 QML 里，C++ 自测够不着，只能靠人肉看——
    //      而"链接注入"这类问题恰恰是看截图看不出来的。放这里就能写 E23 直接验。
    //   ② 每个气泡每帧都要跑一遍正则，放在 C++ 里省掉 QML 绑定表达式的重复求值。
    //
    // 安全契约（E23 逐条断言）：
    //   · 先转义 & < >，再插标签 —— 顺序反了会让正文里的 "a<b" 被当标签吞掉
    //   · 只放行 http/https —— file: / javascript: / data: 一律不生成 <a>
    //   · \n 必须转成 <br> —— StyledText 走富文本排版，裸 \n 会被折叠成空格，
    //     模型回复里的段落分隔会全部消失（T-254 自查实测：176 字回复少 2 行）
    Q_INVOKABLE QString renderMessageBody(const QString &raw) const;

signals:
    void busyChanged();
    void streamingChanged();
    void errorChanged();
    void configChanged();
    void messagesChanged();
    // 连通性自检结果变化（设置页据此刷新"上次成功 …"那一行）
    void connCheckChanged();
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
    void appendMessage(const QString &role, const QString &content);
    // 带图片的消息（图片只存路径，base64 只在真正发请求时才生成）
    void appendMessage(const QString &role, const QString &content, const QStringList &imagePaths);
    QString detectMood(const QString &reply) const;

    ILlmClient *m_llm = nullptr;
    ICredentialStore *m_creds = nullptr;
    MoodTrigger m_moodTrigger;
    FeishuBridge m_feishuBridge;   // 飞书查询桥（未注入时飞书意图识别不生效）
    TodoBridge m_todoBridge;       // 待办桥（未注入时"提醒我…"这类话不会被识别）
    TaskQueryBridge m_taskQueryBridge;   // 任务查询桥（T-946；未注入时"我有什么任务"漏给模型）

    QJsonArray m_history;         // [{role, content, images?}]，只保留最近 kMaxMessages 条
    QString m_baseUrlCache;       // 本扩展私有的接口配置（随对话历史一起持久化）
    QString m_modelCache;
    QString m_streamingText;      // 正在生成的回复（逐字增长）
    // T-255：本轮回复中由模型返回、已落盘的图片路径。
    // 流式过程中由 ILlmClient::imageReceived 累积，finished 时随 assistant 消息一起
    // 写入历史并清空；取消/失败时也要清（否则会串到下一轮回复上）。
    QStringList m_pendingReplyImages;
    QString m_lastError;
    int m_activeRequest = 0;      // 进行中的请求 id；0 表示无
    int m_panelRequestCount = 0;  // openPanel() 累计调用次数（诊断用）
    bool m_busy = false;
    bool m_enabled = false;
    bool m_initialized = false;
    bool m_apiKeySet = false;
    bool m_usingDefault = false;     // 当前是否走内置默认（免费）通道
    bool m_customEnabled = false;    // 用户是否主动开启了自定义接口（默认 false = 走免费通道）
    QList<ChatMessage> m_lastContext;   // 最近一次发送的上下文（调试/诊断用）

    // ---- 连通性自检（T-243）----
    QString m_lastModelOkAt;         // 上次真实连通成功的时间（ISO），空 = 从未成功
    QString m_lastModelFailReason;   // 上次自检失败的原因（中文，可直接展示）
    bool m_connChecking = false;
    int m_connCheckRequestId = 0;    // 自检所用的请求 id（与正常对话请求区分开）
    void saveConnState();
    void loadConnState();
    static QString connStatePath();

    static constexpr int kMaxMessages = 50;
    // 单张图片上限（T-240）。10MB 足够覆盖截图/照片，同时避免把请求体撑到离谱，
    // 也防止误选一个巨大文件把内存吃满（base64 后体积约 ×1.37）。
    static constexpr qint64 kMaxImageBytes = 10 * 1024 * 1024;
    static QString apiKeyCredKey() { return QStringLiteral("llm.apiKey"); }
};

} // namespace DeskMate

#endif // CONVERSATIONEXTENSION_H
