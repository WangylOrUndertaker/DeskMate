#ifndef TEXTCATALOG_H
#define TEXTCATALOG_H

#include <QString>

namespace DeskMate {

// 用户可见话术的唯一事实源（D-92 / T-975，用户要求"文案静态化，别让 cpp 膨胀"）。
//
// 为什么放 interfaces/：本层是所有层都能引用的最底层（integration 只能依赖
// interfaces，core 只能依赖 interfaces/platform）。话术是纯数据、零依赖，
// 放这里让 core/features/integration 都能引用，不破坏六层单向依赖。
//
// 约定：
//   · 只收**用户可见的展示文案**（回复/报错/引导/状态/通知标题）。
//   · **解析词表与匹配关键词不收**（TodoIntent 动作词、FeishuCapabilities.keywords
//     是逻辑数据，留在原处——它们决定"程序认什么"，不是"给用户看什么"）。
//   · 带 %1/%2 占位符的，调用方用 .arg() 填充；常量本身不含运行时值。
//   · 改文案只改本文件，不动逻辑代码、不需理解上下文。
//
// 命名：Text::<域>::<语义>，域按功能划分（Todo/Task/Conv/Feishu/Local/Shell/Cmd/Llm）。
namespace Text {

// ---- 待办（create_todo 工具 / 待办页 / 提醒通知）----
namespace Todo {
extern const QString kCreated;          // "好，已设好：%1 —— %2"（时间, 标题）
extern const QString kCreatedNoDue;     // "好，已记下：%1（无期限）"
extern const QString kAskTime;          // "记下了「%1」。什么时候提醒你？"
extern const QString kAskTitle;         // "提醒你做什么？"
extern const QString kNotUnderstood;    // "没看懂这句话。可以说「明天九点 交周报」这样的说法。"
extern const QString kEmptyTitle;       // "请先说要做什么"
extern const QString kSaveFailed;       // "保存失败，请重试"
extern const QString kInputEmpty;       // "请先输入要做什么"（待办页输入框）
extern const QString kNotWired;         // "待办功能未接好，请重启应用"
extern const QString kParseFallback;    // "没看懂这句话，换个说法试试"
extern const QString kReminderTitle;    // "待办提醒"（通知/提醒标题）
extern const QString kDoneTitle;        // "任务完成"（完成通知标题）
extern const QString kManifestName;     // "待办提醒"（扩展名）
}

// ---- 任务查询（list_tasks 工具）----
namespace Task {
extern const QString kEmpty;            // "当前没有正在跟踪的任务。WorkBuddy 联动开启后，它会把任务进度同步到这里。"
extern const QString kListHeader;       // "当前有 %1 个任务：\n"
extern const QString kItem;             // "· %1（%2%3）\n"
extern const QString kRunning;          // "进行中"
extern const QString kCompleted;        // "已完成"
extern const QString kError;            // "出错"
extern const QString kWaiting;          // "等待"
extern const QString kPercent;          // "，%1%"
}

// ---- 对话（ConversationExtension）----
namespace Conv {
extern const QString kManifestName;     // "AI 对话"
extern const QString kNoSkill;          // "没有这个技能：%1。输入 / 查看可用技能。"
extern const QString kExecFailed;       // "执行失败：%1"
extern const QString kChecking;         // "正在检查…"
extern const QString kLastFailWithOk;   // "上次失败：%1（此前成功过：%2）"
extern const QString kLastFail;         // "上次失败：%1"
extern const QString kLastOk;           // "上次连接成功：%1"
extern const QString kNeverChecked;     // "还没检查过"
extern const QString kProbeSys;         // "这是一次连通性检查，请只回复一个字：好"
extern const QString kProbeUser;        // "在吗"
extern const QString kProbeNotSent;     // "请求未能发出，请检查接口地址"
extern const QString kImgTooLarge;      // "图片太大（%1 MB），请选择 %2 MB 以内的图片"
extern const QString kImgTooLargeUse;   // "图片太大（%1 MB），请使用 %2 MB 以内的图片"
extern const QString kImgTmpDirFail;    // "无法创建临时目录，粘贴图片失败"
extern const QString kImgSaveFail;      // "粘贴的图片保存失败：%1"
extern const QString kImgPasteTooLarge; // "粘贴的图片太大（%1 MB），请使用 %2 MB 以内的图片"
extern const QString kImgMissing;       // "图片不存在或无法读取：%1"
extern const QString kImgPlaceholder;   // "看看这张图片"
extern const QString kSendNotSent;      // "请求未能发出，请检查接口配置"
extern const QString kConnEmptyReply;   // "接口能连通，但模型没有返回内容"
extern const QString kEmptyReply;       // "模型没有返回内容，请稍后重试或换个模型"
// D-117 / T-916：kToolLoopLimit 已删除——撞工具上限不再报错终止，改为暂停并问用户是否继续；
// 提示文案走界面文案表（QML tr.id("#000482") 等），见 ui/assets/translate.json。
extern const QString kToolRelayFail;    // "工具结果回传失败，请检查接口配置"
// ---- T-1033（D-138）：对话防死循环护栏 ----
extern const QString kRepeatAborted;          // 流式复读熔断提示
extern const QString kPseudoToolCallUnsupported; // 伪工具调用重试后仍不改的终止提示
extern const QString kPseudoRetryHint;        // 伪工具调用纠偏（并入 system 的提醒）
extern const QString kToolCallOkSuffix;       // 连通成功且探针支持原生函数调用的后缀
extern const QString kToolCallUnsupported;    // 连通成功但探针未返回原生函数调用的提示
extern const QString kProbeToolName;          // 函数调用探针工具名 "__desk_probe__"
extern const QString kProbeToolSys;           // 函数调用探针 system
extern const QString kProbeToolUser;          // 函数调用探针 user
extern const QString kNotConfigured;    // 未配置引导（含 / 技能提示）
extern const QString kLeftoverHint;     // "（%1）需配置 AI 后才能进一步分析。"
extern const QString kLocalGuide;       // 无AI不命中引导：换说法示例 + / 仅查看
extern const QString kBlocked;          // 否定/询问否决："这是%1，我先不执行。如需…请明确说。"
extern const QString kCandidateHead;    // 候选兜底开头："这句我有点拿不准，你是想："
extern const QString kCandidateTail;    // 候选兜底结尾：直接回复即可；/ 仅查看
extern const QString kCorrected;        // 显式纠正："好，已记下这次纠正，下次不会认错。"
extern const QString kSlashFuzzyAsk;    // 模糊命令确认："没有「%1」，你是想 /%2 吗？确认后请重发。"
extern const QString kRateLimitHold;    // 限流窗口内降级："接口还在限流冷却（约 %1 秒），这条先不发。可稍后重发，或换个说法用本地技能。"
extern const QString kSystemPrompt;     // 系统提示词主体
extern const QString kCapabilityCtx;    // 已配能力上下文（D-108：%1=能力清单文本）
extern const QString kTimeCtx;          // 本地时间上下文（%1=日期时间 %2=星期）
extern const QString kFeishuPrompt;     // 飞书能力补充提示
extern const QString kFeishuStatusCtx;  // 飞书连接状态上下文（%1=状态）
extern const QString kFeishuDataCtx;    // 飞书真实数据上下文（%1=能力,%2=数据）
extern const QString kFeishuErrCtx;     // 飞书取数失败上下文（%1=能力,%2=原因）
// 飞书云文档搜索（T-1035 / D-140）
extern const QString kFeishuDocSearchToolDesc; // 能力表描述
extern const QString kFeishuDocSearchClarify;  // 缺搜索词反问
extern const QString kFeishuDocSearchEmpty;    // 未搜到结果
extern const QString kFeishuDocSearchHead;     // 结果头（%1=关键词）
extern const QString kFeishuDocSearchItem;     // 结果行（%1=序号 %2=标题 %3=类型 %4=链接 %5=摘要）
extern const QString kFeishuDocSearchMore;     // 还有更多（%1=总数）
// 相对时间
extern const QString kJustNow;          // "刚刚"
extern const QString kMinutesAgo;       // "%1 分钟前"
extern const QString kHoursAgo;         // "%1 小时前"
extern const QString kDaysAgo;          // "%1 天前"
// ---- 对话附件（T-1000 / D-119）----
extern const QString kImgTooMany;       // "一条消息最多 %1 张图片"
extern const QString kAttachPlaceholder; // "看看这些附件"
extern const QString kAttachTooMany;    // "最多添加 %1 个文件或文件夹"
extern const QString kAttachMissing;    // "文件不存在或无法读取：%1"
extern const QString kAttachIntro;      // 附件上下文总标题
extern const QString kAttachTextHeader; // 文本附件头（%1=文件名 %2=路径）
extern const QString kAttachTextTruncated; // 超 64KB 截断提示（%1=文件名 %2=总KB %3=嵌入KB %4=下一 offset）
extern const QString kAttachTextBinary; // 文本类附件实际是二进制
extern const QString kAttachTextMissing; // 发送时文件不存在
extern const QString kAttachFolder;     // 文件夹只给路径（提示 list_dir 看第一层）
extern const QString kAttachDoc;        // docx/xlsx/pptx/pdf 只给路径（正文用 read_file 抽取）
// ---- 上下文治理（T-1038 / D-143）----
extern const QString kCtxSummaryHead;    // 较早对话摘要说明（%1=省略条数）
extern const QString kCtxSummaryUser;    // 摘要行：用户（%1=内容）
extern const QString kCtxSummaryAssistant; // 摘要行：助手（%1=内容）
extern const QString kCtxSingleClipped;  // 单条超上限截断说明（%1=原字符数 %2=保留字符数）
}

// ---- 本地文件插件（LocalFilesExtension）----
namespace Local {
extern const QString kManifestName;     // "本地文件"
extern const QString kReadNeedPath;     // "请给出文件路径，如 /读取文件 C:\note.txt"
extern const QString kNeedAbsolute;     // "需要绝对路径（以盘符开头），收到：%1"
extern const QString kFileMissing;      // "文件不存在：%1"
extern const QString kFileTooLarge;     // "文件太大（%1 KB），超过 %2 KB 上限"
extern const QString kFileOpenFail;     // "无法打开文件：%1"
extern const QString kFileBinary;       // "这是二进制文件，暂不支持读取：%1"
// ---- 分段读取与不支持格式（T-1000 / D-119）----
extern const QString kFormatUnsupported; // "这类格式暂不支持直接读取（%1，.%2）……"
// ---- 文档正文抽取（T-1035 / D-140）----
extern const QString kDocNotZip;        // 不是有效 ZIP（损坏/格式不符）
extern const QString kDocZip64;         // ZIP64 暂不支持
extern const QString kDocCorrupt;       // 文档损坏/结构不完整
extern const QString kDocUnsupportedCompression; // 不支持的压缩方式
extern const QString kDocEncrypted;     // 加密文档
extern const QString kDocNoText;        // 没有文字内容
extern const QString kDocPdfNoText;     // PDF 无文字层（扫描件）
extern const QString kDocLegacyUnsupported; // 旧版 .doc/.xls/.ppt
extern const QString kDocSheetHeader;   // "【工作表：%1】"
extern const QString kDocSlideHeader;   // "【第 %1 页幻灯片】"
extern const QString kDocTruncatedNote; // 抽取正文超上限被截断的说明
extern const QString kDocReadOffsetNote; // 文档正文分段：已省略前文（%1=起始字符）
extern const QString kDocReadMoreNote;   // 文档正文分段：继续读（%1=总字符 %2=已读 %3=下一 offset）
extern const QString kDocOffsetBeyond;   // 文档正文 offset 超出长度（%1=总字符 %2=offset）
extern const QString kReadBadRange;      // "offset/limit 需要是非负整数，收到：offset=%1，limit=%2"
extern const QString kOffsetBeyond;      // "offset 超出文件大小（文件共 %1 字节，收到 offset=%2）"
extern const QString kReadOffsetNote;    // "…（从第 %1 字节开始，前面内容已省略）\n"
extern const QString kReadMoreNote;      // "\n…（文件共 %1 字节，已读到第 %2 字节；用 read_file 的 offset=%3 继续读）"
extern const QString kDirNeedPath;      // "请给出目录路径，如 /列出目录 C:\Users"
extern const QString kDirMissing;       // "目录不存在：%1"
extern const QString kDirHeader;        // "%1 下共 %2 项：\n"
extern const QString kDirMore;          // "…（其余 %1 项未列出）"
extern const QString kDirTag;           // "[目录]"
extern const QString kFileTag;          // "[文件]"
extern const QString kDirItem;          // "%1 %2\n"
// ---- 写入文件（D-103 / T-986）----
extern const QString kWriteNeedPath;    // 请给出文件名或绝对路径
extern const QString kWriteNeedContent; // 请给出要写入的内容
extern const QString kWriteTooLarge;    // 内容超上限（%1 KB > %2 KB）
extern const QString kWriteMkdirFail;   // 无法创建保存目录（%1）
extern const QString kWriteFail;        // 写入失败（%1：%2）
extern const QString kWriteOk;          // 已写入 %1（%2 字节）
extern const QString kWriteOverwrite;   // （同名文件已存在，已覆盖）
}

// ---- 外部规则（RulesExtension，D-103 / T-986）----
namespace Rules {
extern const QString kManifestName;     // "外部规则"
extern const QString kToolTitle;        // "匹配规则"
extern const QString kToolDesc;         // 给模型的能力说明
extern const QString kNeedQuery;        // 请说明要做什么（如"算工时"）
extern const QString kDirMissing;       // 规则目录不存在（%1）+ 引导
extern const QString kDirEmpty;         // 规则目录为空（%1）+ 引导
extern const QString kNoMatch;          // 未匹配（%1）+ 现有文件列表 + 下一步
extern const QString kMatchHead;        // 命中头（%1=查询 %2=目录）
extern const QString kMatchItem;        // 候选行（%1=文件名 %2=完整路径 %3=匹配依据）
extern const QString kMatchTail;        // 下一步：read_file 读路径解析规则
}

// ---- 飞书（FeishuExtension）----
namespace Feishu {
extern const QString kManifestName;     // "飞书连接"
extern const QString kNotReady;         // "飞书扩展未就绪"
extern const QString kNoAppId;          // "还没填 App ID / App Secret"
extern const QString kNoAuth;           // "还没授权。点「连接飞书」按提示同意一次即可"
extern const QString kConnOk;           // "连接正常"
extern const QString kConnOkWho;        // "连接正常（%1）"
extern const QString kConnFailUnknown;  // "连接失败，原因未知"
extern const QString kBackendNotReady;  // "飞书后端未就绪"
extern const QString kAuthStartFail;    // "发起授权失败"
extern const QString kStateNotReady;    // "未就绪"
extern const QString kStateDisconnected;// "未连接"
extern const QString kStateConnecting;  // "连接中…"
extern const QString kStateConnected;   // "已连接"
extern const QString kStateError;       // "连接失败"
extern const QString kConnTime;         // "（连接时间 %1）"
extern const QString kConnectedDesc;    // "飞书已连接，可以正常查询考勤、待办和日历%1。"
extern const QString kConnectedWho;     // "飞书已连接，当前授权用户是 %1%2，可以直接问我考勤、待办或日程。"
extern const QString kConnFailDesc;     // "飞书现在连不上：%1\n请到右键菜单「查看功能」→「飞书办公」重新连接。"
extern const QString kTokenStale;       // 授权信息在但连不上（长文案）
extern const QString kBackendNotInit;   // "飞书后端未初始化"
extern const QString kConnFailUnknown2; // "连接飞书失败，原因未知"
extern const QString kUnsupportedCap;   // "不支持的能力：%1"
extern const QString kQueryFail;        // "飞书查询失败"
}

// ---- 外壳（AppShell）----
namespace Shell {
extern const QString kDoneTitle;        // "任务完成"
}

// ---- 命令通道（CommandChannel，诊断报错）----
namespace Cmd {
extern const QString kBusNotReady;      // "能力总线未就绪"
extern const QString kShellNotReady;    // "外壳未就绪"
extern const QString kTodoFmt;          // "格式：todo-add <标题> | <+ms 或 ISO时间>"
extern const QString kTodoDisabled;     // "待办扩展未启用"
extern const QString kTodoInvalid;      // "时间无效或标题为空"
extern const QString kUnknownCmd;       // "未知命令"
extern const QString kUnknownTool;      // "未知工具：%1"
}

// ---- LLM 错误文案（integration/LlmErrorText）----
namespace Llm {
extern const QString kWaitSec;          // "请等 %1 秒"
extern const QString kWaitMinute;       // "请约一分钟后"
extern const QString kRateLimit;        // "接口有频率限制（每 45 秒 1 条消息），%1再发。如需连续对话，请在设置里填入自己的 API Key。"
extern const QString kBadKey;           // "密钥无效或已过期，请在设置里更新 API Key"
extern const QString kBadUrl;           // "接口地址不正确（404），请检查 Base URL"
extern const QString kTooFrequent;      // "请求过于频繁或额度已用尽，请稍后再试"
extern const QString kQuota;            // "账户额度已用尽，请检查该 API Key 的可用额度"
extern const QString kTimeout;          // "模型响应超时，请稍后重试"
extern const QString kUnavailable;      // "模型服务暂时不可用（%1），请稍后重试"
extern const QString kConnFail;         // "连接模型服务失败：%1"
extern const QString kReasoningOnly;    // "这条通道的模型只返回了思考过程、没有返回正文，请换个模型后重试"
extern const QString kNoContent;        // "模型没有返回任何内容，请稍后重试或换个模型"
// T-1036（D-141）：finish_reason=length（单轮输出达上限被服务端截断）的如实提示。
// 不再把截断误报成「只返回思考请换模型」——截断是单轮长度不够，模型本身正常。
extern const QString kReasoningTruncated;  // 思考到一半被截断、正文还没开始
extern const QString kTruncatedEmpty;      // 输出被截断且没有任何正文
extern const QString kTruncatedPartial;    // 已收到部分正文但被截断（附在回复末尾）
extern const QString kToolCallTruncated;   // 工具调用参数被截断（不执行残缺调用）
extern const QString kBadToolCall;      // "模型请求调用工具，但没有给出有效的工具名"
extern const QString kConnectTimeout;   // "连接模型服务超时，请检查网络或接口地址"
extern const QString kNetworkError;     // "网络错误"
extern const QString kConnClosed;       // 中途连接被关闭（模型/服务端断开）
extern const QString kPartialReply;     // 收到部分回复后中断
// T-1039（D-143）：错误分型 16 类主提示（新类；既有类的 key 沿用上面不动）与每类一行可操作建议。
extern const QString kFirstTokenTimeout;  // "模型迟迟没有开始回答（等待 %1 秒无响应）。"
extern const QString kMidStreamStall;     // "模型回答中途停住了（已输出 %1 字后 %2 秒无新内容）。请重试。"
extern const QString kDnsFail;            // "找不到模型服务地址（域名解析失败）"
extern const QString kConnRefused;        // "模型服务拒绝连接"
extern const QString kSslFail;            // "安全连接（HTTPS）握手失败"
extern const QString kContextTooLong;     // "这次请求的内容太长，超出了模型的上下文上限"
extern const QString kRejected;           // "请求被服务端拒绝（HTTP %1）：%2"
extern const QString kNoRawBody;          // "（服务端未返回错误原文）"
extern const QString kAdviceDnsFail;
extern const QString kAdviceConnRefused;
extern const QString kAdviceConnClosed;
extern const QString kAdviceSslFail;
extern const QString kAdviceConnectTimeout;
extern const QString kAdviceFirstToken;
extern const QString kAdviceMidStream;
extern const QString kAdviceAuth;
extern const QString kAdviceNotFound;
extern const QString kAdviceContextTooLong;
extern const QString kAdviceTooFrequent;
extern const QString kAdviceRateLimit;
extern const QString kAdviceQuota;
extern const QString kAdviceServer5xx;
extern const QString kAdviceOther4xx;
extern const QString kAdviceTruncated;
extern const QString kAdviceEmptyOrToolCall;
extern const QString kAdviceTimeout;
extern const QString kAdviceUnknown;
}

// ---- 飞书错误文案（integration/FeishuErrorText）----
namespace FeishuErr {
extern const QString kAuthExpired;      // "飞书授权已失效，请到设置页重新连接飞书"
extern const QString kScopeMissing;     // "飞书应用缺少所需权限（%1）。请让应用管理员在飞书开放平台为该应用开通权限并发布版本"
extern const QString kScopeDefault;     // "scope 未开通"
extern const QString kNoPermission;     // "你没有这个飞书应用的使用权限，请联系应用管理员添加"
extern const QString kCodeExpired;      // "授权码已失效或被重复使用，请重新点「连接飞书」授权一次"
extern const QString kBadSecret;        // "App Secret 不正确，请到设置页重新填写飞书应用的 App Secret"
extern const QString kAppNotFound;      // "飞书应用不存在，请检查 App ID 是否填错"
extern const QString kAppDisabled;      // "飞书应用未安装或未启用，请联系应用管理员"
extern const QString kRedirectRejected; // 回调地址被拒（长文案）
extern const QString kAuthConflict;     // "飞书鉴权方式冲突，请检查 App Secret 是否填错"
extern const QString kBadField;         // "飞书说这次请求的字段不合法（%1）。这是DeskMate的接口参数写错了，请把这个提示反馈给开发者。"
extern const QString kBadFieldDefault;  // "飞书说这次请求的字段不合法（错误码 99992402）。通常是接口参数与服务端要求不一致，请反馈给开发者。"
extern const QString kFieldDetail;      // "%1：%2；"（字段违规明细）
extern const QString kGenericErr;       // "飞书返回错误：%1（错误码 %2）"
extern const QString kUnrecognized;     // "飞书返回了无法识别的内容，请稍后重试"
}

// ---- 网页直读插件（D-101 / T-984，WebReadExtension）----
namespace Web {
extern const QString kManifestName;     // "网页读取"
extern const QString kToolTitle;        // "读网页"
extern const QString kToolDesc;         // 给模型的能力说明（何时调、参数语义）
extern const QString kNotReady;         // 插件未就绪
extern const QString kNeedUrl;          // 请给出完整网址
extern const QString kFetchFail;        // 抓取失败（%1=原因）+ 降级指引
extern const QString kRedirect;         // 页面要求跳转（%1=状态码），未跟随
extern const QString kLoginWall;        // 需要登录态，如实报不编造
extern const QString kLoginWallWithToken; // 已配令牌仍被拒（失效/权限不足）
extern const QString kHttpStatus;       // 站点返回错误（%1=状态码）
extern const QString kEmptyPage;        // 页面需浏览器渲染，拿不到正文
extern const QString kEvidenceHead;     // 证据头（%1=url %2=抓取时间 %3=标题）
extern const QString kTruncatedNote;    // 正文已截断提示
extern const QString kLoginWallApiHint; // T-997：已配令牌撞登录墙且未配 API 模板时的补充指引
// ---- 站点内检索（D-108 / T-991；D-109 默认化，search_site）----
extern const QString kSearchToolTitle;  // "搜站点"
extern const QString kSearchToolDesc;   // 给模型的能力说明（何时调、参数语义）
extern const QString kSearchNeedQuery;  // 请给出搜索关键词
extern const QString kSearchNeedHost;   // 请给出要搜索的站点域名
extern const QString kSearchNoToken;    // 该域未配令牌（%1=host）+ 引导
extern const QString kSearchFail;       // 检索请求失败（%1=原因）
extern const QString kSearchEmpty;      // 检索无结果（%1=关键词）
extern const QString kSearchHead;       // 检索结果头（%1=host %2=关键词 %3=时间）
extern const QString kSearchMoreNote;   // T-997：已净化候选列表后的补充说明（还有更多/可换词）
// ---- 全网免费搜索（D-109 / T-992，web_search）----
extern const QString kWebSearchToolTitle; // "全网搜"
extern const QString kWebSearchToolDesc;  // 给模型的能力说明
extern const QString kWebSearchNoKey;     // 未配搜索 Key + 设置页引导
extern const QString kWebSearchNetClosed; // 全网开关未开 + 引导开开关
extern const QString kWebSearchFail;      // 搜索请求失败（%1=原因）
extern const QString kWebSearchHead;      // 搜索结果头（%1=关键词 %2=时间）
}

} // namespace Text
} // namespace DeskMate

#endif // TEXTCATALOG_H
