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
#include "integration/ILlmClient.h"
#include "integration/MarkdownRender.h"   // D-113：模型回复多格式渲染
#include "core/CapabilityBus.h"
#include "core/IntentResolver.h"

namespace DeskMate {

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
// 数据：历史持久化到保存根下 conversation.json（D-111，最近 50 条，QSaveFile 原子写）
//       密钥不在此处——apiKey 只存 Windows 凭据管理器，经 ICredentialStore 读写
class ConversationExtension : public QObject, public IFeature
{
    Q_OBJECT
    // 供 QML 绑定的状态
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString streamingText READ streamingText NOTIFY streamingChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY errorChanged)
    Q_PROPERTY(bool configured READ configured NOTIFY configChanged)
    Q_PROPERTY(QVariantList messages READ messages NOTIFY messagesChanged)   // 全部历史（每项含 role/content/format/images/time/tools/reasoning）
    // T-999（D-116）：分页窗口——QML 只渲染最近一段，滚动到顶再经 loadOlder() 往前扩页。
    // 为什么单独一个属性而不让 QML 切 messages：全量列表最多 500 条，QML 侧 slice 会
    // 每次消息变化全量重建 delegate（T-999 卡顿根因之一）；窗口从 C++ 出、只给要画的那些。
    Q_PROPERTY(QVariantList visibleMessages READ visibleMessages NOTIFY visibleMessagesChanged)
    // T-999：可见窗口的增量模型（QML Repeater 的 model；append/prepend 走 insertRows，不重建已有 delegate）
    Q_PROPERTY(QObject* messageModel READ messageModel CONSTANT)
    Q_PROPERTY(int loadedStart READ loadedStart NOTIFY pageChanged)
    Q_PROPERTY(int loadedCount READ loadedCount NOTIFY pageChanged)
    Q_PROPERTY(int totalCount READ totalCount NOTIFY pageChanged)
    Q_PROPERTY(bool hasMoreOlder READ hasMoreOlder NOTIFY pageChanged)
    // T-916（D-117）：工具循环达上限（kMaxToolRounds）时暂停并等用户确认是否继续。
    // 与 lastError 分开：这不是错误，是"已拿到部分结果、需要用户拍板"的状态。
    Q_PROPERTY(bool toolLimitReached READ toolLimitReached NOTIFY toolLimitChanged)
    // 单轮连续工具调用上限（QML 提示文案用同一常量，避免两处各写一个数）。
    Q_PROPERTY(int maxToolRounds READ maxToolRounds CONSTANT)
    Q_PROPERTY(QString apiBaseUrl READ apiBaseUrl NOTIFY configChanged)
    Q_PROPERTY(QString apiModel READ apiModel NOTIFY configChanged)
    Q_PROPERTY(bool apiKeySet READ apiKeySet NOTIFY configChanged)
    // D-92：免费通道已删除。usingDefault/defaultModel/customEnabled 随之删除；
    // configured = 地址+模型+密钥齐全（customReady 语义），未配置时界面给引导。
    Q_PROPERTY(bool customReady READ customReady NOTIFY configChanged)     // 配置是否完整（地址+模型+密钥）
    // T-243：设置页要能"直观看到模型通不通、上次什么时候通过"。
    // 用户原话："可以在设置页面，直观的知道是否连接成功模型，比如上一次连接成功模型，
    // 下一次打开软件还是需要保持连接"。
    Q_PROPERTY(QString lastModelOkAt READ lastModelOkAt NOTIFY connCheckChanged)
    Q_PROPERTY(QString lastModelFailReason READ lastModelFailReason NOTIFY connCheckChanged)
    Q_PROPERTY(QString connCheckText READ connCheckText NOTIFY connCheckChanged)
    Q_PROPERTY(bool connChecking READ connChecking NOTIFY connCheckChanged)
    // T-914（D-118）：多会话管理——会话列表只常驻元数据（id/标题/时间/条数），
    // 消息正文只加载当前激活会话（切换时先存后载，其他会话文件按需读后释放）。
    Q_PROPERTY(QVariantList sessionList READ sessionList NOTIFY sessionsChanged)
    Q_PROPERTY(QString activeSessionId READ activeSessionId NOTIFY activeSessionChanged)
    Q_PROPERTY(QString activeSessionTitle READ activeSessionTitle NOTIFY activeSessionChanged)
    // T-237：importError / customDirty 已删除——拖放导入功能按用户要求砍掉，
    // 只剩手动输入（输入即保存，"待保存"这个中间态不再存在）。

public:
    // D-92：内置免费通道已彻底删除（用户拍板"本次可以去掉"）。
    // 只有用户配置的付费 OpenAI 兼容接口；未配置时对话给引导，/技能菜单仍可用。

    // 飞书查询桥（REQ-232）：组合根注入，把"查飞书数据"这件事委托出去。
    // 参数：用户原话 → 成功则写 dataOut（原始数据 JSON 文本）；失败写 errorOut。
    // 返回命中的能力 id；空字符串表示这句话不是在问飞书（正常走普通聊天）。
    // 用 std::function 而不是直接持有 FeishuExtension：两个扩展之间不硬绑定，
    // 删掉飞书扩展时对话功能照常工作（只是不再识别飞书意图）。
    // D-92 登记例外：飞书桥本期保留旧形态，后续再迁工具注册表。
    using FeishuBridge = std::function<QString(const QString &userText,
                                               QString *dataOut,
                                               QString *errorOut)>;

    ConversationExtension(ILlmClient *llm, ICredentialStore *creds,
                          CapabilityBus *bus, QObject *parent = nullptr);
    ~ConversationExtension() override;

    // ---- IFeature ----
    FeatureManifest manifest() const override;
    void initialize() override;
    void setEnabled(bool enabled) override;
    bool isEnabled() const override { return m_enabled; }
    void shutdown() override;   // 持有 llm/creds/bus 指针，必须解除（铁律 12）

    // 注入飞书查询桥（组合根调用；REQ-232；D-92 登记例外保留）
    void setFeishuBridge(FeishuBridge bridge) { m_feishuBridge = std::move(bridge); }

    // D-108：能力上下文提供者（组合根注入）。返回程序现算的「已配能力清单」文本
    // （令牌域/鉴权/模板有无、白名单、规则目录、飞书状态、保存目录），buildContext
    // 每轮注入 system，模型据此路由且不得否认已配能力。用 std::function 避免
    // 对话扩展直接依赖 SettingsStore/FeishuExtension（扩展间不硬绑定）。
    using CapabilityContextProvider = std::function<QString()>;
    void setCapabilityContextProvider(CapabilityContextProvider p) { m_capCtx = std::move(p); }
    // 供自测/诊断：现算能力上下文（未注入提供者时返回空串）。
    QString capabilityContext() const { return m_capCtx ? m_capCtx() : QString(); }

    // ---- /技能菜单支撑（D-92）----
    // 可本地执行的工具列表（QML 直接渲染；无 AI 配置也能用）。
    Q_INVOKABLE QVariantList localSkills() const;
    // 执行一条 /技能命令（如 "/读取文件 C:\\a.txt"）。
    // 返回 true=已处理（结果以 assistant 消息直呈）；false=不是技能命令/未知技能。
    // 与 AI 路径共用 CapabilityBus::invokeTool 同一 handler——一份事实源两条路。
    Q_INVOKABLE bool runSlashCommand(const QString &text);
    // D-93 ④：无 / 自然语言 + 无 AI 时，输入含某工具完整 title/alias 才命中→
    // 提取参数本地执行；不命中→友好引导（列出可用 /命令），不瞎猜不瞎执行。
    // 返回 true=已处理（执行或引导）；false=不接管（交上层）。
    bool tryLocalNaturalLanguage(const QString &text);
    // D-95：候选兜底回复 / 可用命令列表 / 学习表落盘。
    QString buildCandidateReply(const IntentResolver::IntentResult &r) const;
    QStringList availableCommands() const;
    void saveLearned();

    // ---- QML 可调用 ----
    // 发送一条用户消息并请求回复；返回 false 表示未配置/正在忙/内容为空
    Q_INVOKABLE bool sendMessage(const QString &text);
    // T-240：带图片发送（用户 2026-12-11："我发送的内容也需要支持图片"）。
    // imagePaths 为本地绝对路径；内部会过滤不存在的文件与超大图片，
    // 并在免费通道下明确拒绝（该通道实测不支持图片输入）。
    Q_INVOKABLE bool sendMessageWithImages(const QString &text, const QStringList &imagePaths);
    // T-1000（D-119）常量：单条消息最多 10 张图片（用户拍板 4 → 10）；附件最多 20 个；
    // 文本/代码附件嵌入上下文的软上限 64KB（超出只嵌入前 64KB 并附 read_file 续读 offset）。
    static constexpr int kMaxImageCount = 10;
    static constexpr int kMaxAttachFiles = 20;
    static constexpr qint64 kMaxAttachTextBytes = 64 * 1024;
    // T-1000（D-119）：带附件发送（文本/代码文件嵌内容、文件夹与文档只给路径引用）。
    // filePaths 为拖入/粘贴加入待发区的本地路径；内部按当下文件状态重新分类并落盘 files 字段。
    Q_INVOKABLE bool sendMessageWithAttachments(const QString &text, const QStringList &imagePaths,
                                                const QStringList &filePaths);
    // T-1000（D-119）：把拖入的路径按扩展名/存在性分类（图片/文本/文件夹/文档/二进制/缺失/超大），
    // 返回 [{path,name,kind,size,isDir,error}]，同批去重。QML 据此分流到待发图片或待发附件。
    Q_INVOKABLE QVariantList classifyPaths(const QStringList &paths) const;
    // 单条消息最多图片数（QML 待发列表与 C++ 校验同一常量）
    Q_INVOKABLE int maxImages() const { return kMaxImageCount; }
    // 单条消息最多文件/文件夹附件数
    Q_INVOKABLE int maxAttachFiles() const { return kMaxAttachFiles; }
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
    // T-999（D-116）：分页加载更早历史——把可见窗口往前扩 count 条（默认 kPageSize），
    // 返回本次实际新加载的条数（0 = 已到最早）。数据已在内存（最多 kMaxMessages 条），
    // 所谓"加载"是把窗口往前移，让 QML 少建 delegate；滚动锚点补偿由页面负责。
    Q_INVOKABLE int loadOlder(int count = 25);
    // T-916（D-117）：工具循环撞上限后的两个分支——继续（保留上下文续问模型）/ 停止（部分结果直呈）。
    Q_INVOKABLE bool continueToolLoop();
    Q_INVOKABLE void stopToolLoop();
    // T-916（D-117）：页内搜索——在全部历史里按关键词 + 日期起止筛选。
    // 返回 {dateInvalid: bool, results: [{index, role, time, timeLabel, dateText, snippet}]}；
    // 关键词为空只按日期筛；起止都空返回空；日期格式非法或起止反转 → dateInvalid=true 且 results 空。
    Q_INVOKABLE QVariantMap searchMessages(const QString &keyword, const QString &fromDate,
                                           const QString &toDate) const;
    // T-916（D-117）：定位到第 index 条消息（全量历史下标）——窗口扩到包含它，
    // 返回它在当前窗口模型中的行号；越界返回 -1。
    Q_INVOKABLE int revealMessage(int index);

    // ---- T-914（D-118）：多会话管理 ----
    // 新建会话并切换为激活会话（先保存当前会话）；返回新会话 id，失败返回空串。
    Q_INVOKABLE QString newSession();
    // 切换激活会话：先保存当前会话（生成中则按「中途关闭」口径停止并保留已得部分），
    // 再按需载入目标会话消息（重置分页窗口/高亮/工具循环/思考与工具元数据）。
    Q_INVOKABLE bool switchSession(const QString &id);
    // 重命名会话（空标题拒绝）；激活会话同步刷新标题。
    Q_INVOKABLE bool renameSession(const QString &id, const QString &title);
    // 删除会话（删除文件与元数据）；删激活会话则切到其它会话，删最后一个则新建空默认会话。
    Q_INVOKABLE bool deleteSession(const QString &id);
    // 会话搜索：关键词匹配标题 + 各会话消息（大小写不敏感）。非激活会话逐个读文件、
    // 本地解析后立即释放（不驻留内存）；返回 [{id,title,snippet,matchCount,firstIndex,
    // count,updatedAt,updatedLabel,titleMatch}]，按最近更新排序；空关键词返回空。
    Q_INVOKABLE QVariantList searchSessions(const QString &keyword) const;
    // 刷新并返回只读诊断（memory/懒加载自检用）：只返回元数据与激活会话几何，不含其它会话正文。
    Q_INVOKABLE QVariantMap sessionState() const;

    // 配置保存（设置面板调用）：apiKey 非空时才写入凭据管理器（空 = 保持原值）
    Q_INVOKABLE void saveApiConfig(const QString &baseUrl, const QString &model, const QString &apiKey);
    // D-92：setCustomEnabled 已删除——免费通道没了，配置齐全即生效，无需开关。
    // T-237：importCustomConfig() 已删除（用户："拖入密钥这个功能砍掉，只需要手动输入就行"）。
    // 清除已保存的密钥
    Q_INVOKABLE void clearApiKey();

    // ---- QML 可读 ----
    bool busy() const { return m_busy; }
    QString streamingText() const { return m_streamingText; }
    QString lastError() const { return m_lastError; }
    bool configured() const;
    QJsonArray messagesJson() const;    // 原始 JSON 数组（命令通道/持久化用）
    QVariantList messages() const;      // 全部历史（兼容诊断/测试；每项 QVariantMap）
    QVariantList visibleMessages() const;   // 当前分页窗口（QML 渲染用）
    QObject *messageModel() const { return m_model; }
    int loadedStart() const { return m_history.size() - (m_model ? m_model->count() : 0); }
    int loadedCount() const { return m_model ? m_model->count() : 0; }
    int totalCount() const { return m_history.size(); }
    bool hasMoreOlder() const { return loadedStart() > 0; }
    bool toolLimitReached() const { return m_toolLimitReached; }
    int maxToolRounds() const { return kMaxToolRounds; }
    QString apiBaseUrl() const;
    QString apiModel() const;
    bool apiKeySet() const;
    bool customReady() const { return !m_baseUrlCache.isEmpty() && !m_modelCache.isEmpty() && m_apiKeySet; }
    QVariantList sessionList() const;
    QString activeSessionId() const { return m_activeSessionId; }
    QString activeSessionTitle() const;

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
    //   · 本方法在启动时静默调用，**未配置完整时直接返回**（D-92：免费通道已删，
    //     判据改为 customReady()——地址+模型+密钥齐全才算"用户配过"）。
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
    // D-94 测试钩子：注入一条错误（模拟撞工具上限/空回复设的红条），
    // 再模拟一次正常回复（走真实 onFinished 路径），验"正常回复清除旧错误"。
    Q_INVOKABLE void injectErrorForTest(const QString &msg);
    Q_INVOKABLE void simulateFinishedForTest(const QString &fullText);

    // T-254：把消息正文转成"链接可点、其余照旧"的安全富文本（供 QML 的 StyledText 用）。
    // T-996（D-113）：保留签名但转调统一纯文本渲染 renderPlainTextHtml（逻辑只有一份）。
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

    // ---- T-996（D-113）：模型回复多格式渲染 ----
    // 消息项字段语义（messages() 每项）：
    //   role:    "user" | "assistant"
    //   content: 原文（持久化/复制/上下文只认它；渲染结果不落盘，渲染期派生）
    //   format:  "markdown" | "plain"（可选；缺省按角色补：assistant→markdown，其余→plain；
    //            未知值回退 "plain"，保证旧历史与未来的新值都能稳定显示）
    //   images:  本地图片路径数组（可选）
    //
    // renderMessageHtml：按 format 选渲染器（markdown→MarkdownRender；plain→转义+换行+裸链），
    //   输出"安全受控 HTML 子集"（无 img/script/style，链接仅 http/https）。
    // theme：QML 从 ThemeTokens 传主题对象（键：text/link/codeBg/codeText/inlineCodeBg/
    //   inlineCodeText/quoteText/quoteBg/tableBorder/tableHeadBg/ruleColor/imageLabel/bodyPx/
    //   headingMaxPx）；空对象用 C++ 默认兜底。
    Q_INVOKABLE QString renderMessageHtml(const QString &content, const QString &format,
                                          const QVariantMap &theme) const;
    // 流式回复（模型输出）按 Markdown 渲染；同上 theme。
    Q_INVOKABLE QString renderStreamingHtml(const QString &text, const QVariantMap &theme) const;
    // 外链点击入口（QML onLinkActivated 调用）：先过 isSafeExternalUrl（仅 http/https 且有 host），
    // 通过才交 QDesktopServices 打开系统浏览器；返回是否已发起打开。危险协议一律拒绝并返回 false。
    Q_INVOKABLE bool openExternalLink(const QString &url);
    // 测试钩子：按指定 format 注入一条消息（验证 markdown/plain 两条渲染路径）。
    Q_INVOKABLE int injectMessageWithFormatForTest(const QString &role, const QString &content,
                                                   const QString &format);
    // T-999：带指定时间的注入（验证日期分隔/消息时间）；isoTime 空 = 当前时间。
    Q_INVOKABLE int injectMessageWithTimeForTest(const QString &role, const QString &content,
                                                 const QString &isoTime);
    // T-999：模拟本轮回答的思考过程增量（与 OpenAiLlmClient 的 reasoningReceived 同一累积路径）。
    Q_INVOKABLE void simulateReasoningForTest(const QString &text);
    // T-999：模拟本轮一次工具调用记录（名称/参数/结果/是否成功）。
    Q_INVOKABLE void simulateToolStepForTest(const QString &name, const QString &args,
                                             const QString &result, bool ok);
    // T-916（D-117）：测试钩子——模拟/清除「工具循环已达上限暂停」态，
    // 供 QML 侧验证提示条显隐与「停止」按钮链路（不依赖真实模型/网络）。
    Q_INVOKABLE void injectToolLimitForTest(bool reached);
    // T-916（D-117）：测试钩子——临时换入 LLM 替身（脱离网络驱动工具循环与「继续/停止」续问）；
    // 收尾用 llmClient() 取回原客户端再传回恢复。
    void setLlmForTest(ILlmClient *llm);
    ILlmClient *llmClient() const { return m_llm; }

signals:
    void busyChanged();
    void streamingChanged();
    void errorChanged();
    void configChanged();
    void messagesChanged();
    void visibleMessagesChanged();   // T-999：分页窗口内容变化
    void pageChanged();              // T-999：窗口边界/总数变化（loadedStart/loadedCount/hasMoreOlder）
    void toolLimitChanged();         // T-916：工具循环暂停/恢复状态变化
    void sessionsChanged();          // T-914：会话元数据列表变化（增删改/条数/排序）
    void activeSessionChanged();     // T-914：当前激活会话变化（切换/新建/重命名/删除）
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
    // D-92：模型本轮调用工具 → 执行 → 结果回传续问（循环上限 kMaxToolRounds）
    void onToolCalls(int requestId, const QList<ToolCall> &calls);

private:
    // ---- D-110：工具异步执行链（GUI 不阻塞）----
    // onToolCalls 不再同步 invokeTool（那会把 GUI 钉死 15~25s/条）。改为：
    // 把本轮 calls 排成队列，逐条经 bus->invokeToolAsync 在 worker 线程执行，
    // 每条结果回到 GUI 线程累积，全部完成后统一续问模型 / 直呈。
    void startToolBatch(int requestId, const QList<ToolCall> &calls);
    void runNextTool();                 // 取队首工具投 worker；队列空则收尾
    void onToolResult(const QJsonObject &result);   // worker 结果回 GUI（QueuedConnection）
    // T-999：模型推理过程增量（OpenAiLlmClient reasoningReceived）→ 累积到本轮待落盘。
    void onReasoning(int requestId, const QString &text);
    void finishToolBatch();             // 全部工具完成：续问模型或直呈
    // /技能命令与自然语言本地执行的异步收尾（结果直呈/续问），与 AI 工具循环分开。
    void finishLocalTool(const QString &userText, const QJsonObject &result,
                         bool directResult, const QString &leftover);
    // D-110：发送管线收尾——上下文备好后续问模型（原 sendMessage 尾部抽出）。
    // 返回 false 表示请求未发出（m_llm->chat 返回 0）。
    bool dispatchChat(const QList<ChatMessage> &context);
    // D-110：飞书桥异步取数（worker 线程）→ 回 GUI 拼上下文 → dispatchChat。
    // 原来 sendMessage 里同步调飞书桥（网络 25s）会钉死 GUI。
    void startFeishuBridgeAsync(const QString &trimmed, const QList<ChatMessage> &context);

private:
    void load();
    void save();
    void applyConfigToClient();
    void refreshApiKeyFlag();                 // 从凭据管理器刷新 m_apiKeySet
    // T-996（D-113）：format 可选，空=按角色补默认（assistant→markdown，其余→plain）；
    // 本地工具结果/错误直呈显式传 "plain"，避免把工具原文当 Markdown 解析。
    void appendMessage(const QString &role, const QString &content, const QString &format = QString());
    // 带图片的消息（图片只存路径，base64 只在真正发请求时才生成）
    void appendMessage(const QString &role, const QString &content, const QStringList &imagePaths,
                       const QString &format = QString());
    // T-999：完整落盘入口（时间/思考过程/工具步骤显式传入；旧调用方走上面两个重载）。
    // T-1000（D-119）：files 可选（附件路径引用只落元数据，不落文本内容）。
    void appendMessageFull(const QString &role, const QString &content, const QStringList &imagePaths,
                           const QString &format, const QString &isoTime,
                           const QString &reasoning, const QJsonArray &tools,
                           const QJsonArray &files = QJsonArray());
    // T-1000（D-119）：附件路径的现有文件分类结果（不含 error 字段的纯元数据数组）。
    QJsonArray classifyFileMeta(const QStringList &paths, QStringList *errorsOut) const;
    // T-999：构造消息项（含 time/timeLabel/dateLabel/reasoning/tools）
    QVariantList buildMessageList(int from, int to) const;
    // T-999：按消息对象构造一行（prevDate 用于决定 dateLabel：与上一条同一天则不插分隔）
    QVariantMap makeRow(const QJsonObject &o, QDate *prevDate) const;
    // T-999：从 m_history 全量重建 m_allRows（时间/日期分隔以全量历史为基准）
    void rebuildAllRows();
    // T-999：调用 reset 把模型重置为当前可见窗口
    void resetModelToWindow();
    // T-999：把一轮的思考/工具步骤清空（落盘后/取消/失败时调用）
    void clearTurnMeta();
    // T-916（D-117）：把本轮已成功的 tool 结果拼成可直呈文本（停止/超限时用）。
    QString collectToolPartial() const;
    // T-916（D-117）：清工具循环暂停态并 emit（仅状态变化时）。
    void clearToolLimit();
    // T-916（D-117）：清整轮工具循环状态（上下文/轮数/暂停标志/元数据）。
    void resetToolLoop();
    // D-113：消息格式归一化（"markdown"/"plain"；空值按角色补默认；未知值回退 plain）
    static QString normalizeFormat(const QString &role, const QString &format);
    // D-113：QML 主题对象 → MarkdownTheme（缺键用 C++ 默认兜底）
    static MarkdownTheme themeFromMap(const QVariantMap &map);
    // D-92：把注册表工具声明转成 OpenAI tools 数组；组装 system+历史上下文
    QJsonArray buildToolsJson() const;
    // T-916（D-117）：把 m_llm 的五条信号接到本扩展（initialize 与 setLlmForTest 共用）
    void connectLlm();
    QList<ChatMessage> buildContext() const;

    // ---- T-914（D-118）：多会话存储（只常驻元数据；激活会话消息在 m_history）----
    struct SessionMeta {
        QString id;
        QString title;
        QString createdAt;
        QString updatedAt;
        int count = 0;
    };
    void saveIndex();
    void writeConfigFile();
    void saveSessionFile(const SessionMeta &meta, const QJsonArray &messages) const;
    QJsonArray readSessionMessages(const QString &id) const;
    void migrateLegacyConversation(const QJsonObject &oldRoot);
    void createDefaultSession();
    void setActiveHistory(const QJsonArray &messages);
    void resetSessionTransientState();
    QString newSessionId() const;
    QString newSessionTitle() const;
    int metaIndex(const QString &id) const;
    QList<int> sortedMetaIndices() const;
    static QString sessionFilePath(const QString &id);
    static bool isSafeSessionId(const QString &id);

    ILlmClient *m_llm = nullptr;
    ICredentialStore *m_creds = nullptr;
    CapabilityBus *m_bus = nullptr;   // 工具注册表（D-92；shutdown 置空，铁律 12）
    IntentResolver *m_intent = nullptr;   // D-95：意图匹配编排器（Ph1-Ph4）
    QString m_lastLocalTool;          // D-95 Ph4：上轮本地执行的工具（供纠正）
    QString m_lastLocalUtterance;     // D-95 Ph4：上轮本地表述
    bool m_suppressTools = false;     // D-95 Ph2：本轮否定/询问→不声明工具
    FeishuBridge m_feishuBridge;   // 飞书查询桥（D-92 登记例外保留；未注入时飞书意图不生效）
    CapabilityContextProvider m_capCtx;   // D-108：已配能力上下文（组合根注入）

    // ---- D-92：工具循环状态 ----
    QList<ChatMessage> m_toolContext;   // 本轮工具循环的完整上下文（含 tool 结果）
    int m_toolRound = 0;                // 已执行的工具轮数（防无限循环）
    // T-916（D-117）：用户拍板「5 轮太少，改成 20 次；超过要给提示问是否继续」。
    static constexpr int kMaxToolRounds = 20;
    bool m_toolLimitReached = false;    // 达上限已暂停，等用户选继续/停止
    // T-916（D-117）：本轮已成功执行的工具结果（toolCallId, 正文），停止时直呈用。
    QList<QPair<QString, QString>> m_toolDoneResults;

    // ---- D-110：异步工具批处理状态（仅 GUI 线程读写）----
    QList<ToolCall> m_pendingCalls;     // 本轮待执行工具队列（逐条投 worker）
    int m_toolBatchRequest = 0;         // 本批所属请求 id（取消/失配时丢弃结果）
    bool m_batchAllDirect = true;       // 本批是否全为直呈工具
    QString m_batchDirectReply;         // 直呈工具结果累积
    bool m_toolBatchActive = false;     // 是否有工具批在跑（cancel 时据此中断）
    // D-110：本地工具（/技能、自然语言命中）异步执行代号。cancel/清历史时自增作废旧回调。
    int m_localToolGen = 0;
    // D-110：飞书桥异步取数代号（cancel 时自增作废迟到回调）。
    int m_feishuBridgeGen = 0;

    // T-914（D-118）：会话元数据列表（id/标题/创建与更新时间/条数）与当前激活会话 id。
    // 消息正文不常驻：只加载激活会话到 m_history，其余会话按需读文件后立即释放。
    QList<SessionMeta> m_sessions;
    QString m_activeSessionId;
    bool m_sessionDirty = false;  // 激活会话消息有增删改（save 时刷新 updatedAt 并通知列表重排）
    QJsonArray m_history;         // [{role, content, images?, files?, time?, reasoning?, tools?}]，最多 kMaxMessages 条（激活会话）
    // T-999：可见窗口（尾部窗口：模型始终持有最近 min(size, m_loadedCount) 条）。
    // 新消息到来时窗口不自动纳入更早消息（只滑一格），loadOlder() 才往前扩。
    QVariantList m_allRows;       // 与 m_history 下标对齐的全量行缓存
    ConversationMessageModel *m_model = nullptr;
    int m_loadedCount = kInitialWindow;
    // T-999：本轮（一条用户消息触发的一整轮工具循环）累积的思考过程与工具步骤，
    // 最终随 assistant 消息一起落盘，供气泡渲染可折叠卡片；取消/失败/落盘后清空。
    QString m_pendingReasoning;
    QJsonArray m_pendingToolSteps;
    QTimer *m_streamTimer = nullptr;   // T-999：流式渲染节流（60ms 合并 streamingChanged）
    mutable QHash<QString, QString> m_htmlCache;   // T-999：消息 HTML 渲染缓存（按内容+格式+主题）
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
    QList<ChatMessage> m_lastContext;   // 最近一次发送的上下文（调试/诊断用）

    // ---- 连通性自检（T-243）----
    QString m_lastModelOkAt;         // 上次真实连通成功的时间（ISO），空 = 从未成功
    QString m_lastModelFailReason;   // 上次自检失败的原因（中文，可直接展示）
    bool m_connChecking = false;
    int m_connCheckRequestId = 0;    // 自检所用的请求 id（与正常对话请求区分开）
    void saveConnState();
    void loadConnState();
    static QString connStatePath();

    // T-999（D-116）：历史保留上限 50 → 500（分页窗口渲染，不再全量建 delegate）。
    static constexpr int kMaxMessages = 500;
    static constexpr int kInitialWindow = 30;   // 首屏只渲染最近 30 条
    static constexpr int kPageSize = 25;        // 每次上滑多加载 25 条
    // 单张图片上限（T-240）。10MB 足够覆盖截图/照片，同时避免把请求体撑到离谱，
    // 也防止误选一个巨大文件把内存吃满（base64 后体积约 ×1.37）。
    static constexpr qint64 kMaxImageBytes = 10 * 1024 * 1024;
    static QString apiKeyCredKey() { return QStringLiteral("llm.apiKey"); }
};

} // namespace DeskMate

#endif // CONVERSATIONEXTENSION_H
