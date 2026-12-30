# 用户指令台账（Directives Log）

<!-- capability-allow B11: 指令台账引用用户原话（含站点名举例），非产品适配，站点无关约束见 D-102 -->

> **本文件记录用户下达的全部指令及其落地结论**，零遗漏、可追溯。AI 接手必读：它回答「为什么是现在这个样子」。
> **格式（D-120/T-1002 分片）**：主文件每条只留「标题 + 一句话结论 + 指针」；完整落地过程（排查步骤/被推翻方案/事故复盘）迁 `docs/archive/directives/D-xx.md`，追溯时经指针进归档。短指令（已是结论）保留全文。
> **维护**：用户下达新指令时，执行前先登记，执行后更新结论。落成硬规则的条目在第 3 节登记执行点。**长指令落地过程必须进归档分类目录，不得散在主文件**（check-ledger-shard 门禁强制）。
> **现行硬约束见第 3 节**，不必逐条翻记录。聚合现算：`python tools/dev/sp.py ledger D-xx`。

---

## 一、指令索引

| 阶段 | 编号 | 主题 |
|---|---|---|
| 立项与工作方式 | D-01 ~ D-18 | 架构解耦、交付前自验、Plan 先行、测试自动化、文档体系、安装包、HTML 文档 |
| 办公助手与 AI 对话 | D-19 ~ D-29 | 接入 AI、通道开关、视觉外发、测试分级、流程核查与门禁初建 |
| 飞书连接与方向纠偏 | D-30 ~ D-37 | 工时功能被推翻、改为「只做连接能力」、独立程序自建 OAuth、验证必须驱动真机 |
| 流程门禁加固 | D-38 ~ D-55 | 推送改按需、文档精炼、脚本化下沉、规则强门禁、单文档可接手、入口文档终审 |
| 产品形态收敛 | D-56 ~ D-64 | 撤掉能力宿主、功能手册、提醒可处理、弹窗独立成窗、候选需求进路线图 |
| 形态大改版 | D-65 ~ D-72 | 删宠物改常驻主窗 + 托盘、改名迁移、只搬能力不搬窗口知识、交付即推送 |
| 文档收敛 | D-73 | 精简重写：门禁一条不改、过程只留结论、已交付需求单回收 |
| 入口收敛与体检 | D-74 ~ D-76 | 删总纲并入指南、换形态后流程门禁体检、图标走字体 |
| 意图路由 | D-77 | 不做统一路由中枢，单一事实源词表 + 长尾交模型 |
| 架构整改开工 | D-78 | 通知接通 / 死 QML 删除 / 推送边界限本仓库 / 架构优化先行 |
| 七项决策拍板 | D-79 | CI 静态门禁+留痕 / T-207 改验收 / 发图补回 / 飞书反问+日期补齐 / 意图收表①（L2/L3 先不做） |
| 欠账总攻 | D-80 | 一并完成状态总表全部未完成项：结构基建/日志取证/网络异步/门禁补强/隐式契约表/T-946；用户既有「先不做」决策不推翻 |
| T-923 拆号 | D-81 | 尺寸/页头/退出键三件产品决策从 T-923 拆出独立任务（T-952/953/954），退出键用户原话登记 |
| 检查报告整改 | D-82 | 按 C→B→A 完成检查报告未完成项：回写遗漏/门禁补强/规范制度化；D 基建加固用户拍板废弃（T-958 已撤销） |
| 状态一致性根治 | D-83 | 状态不一致反复出现→制度+脚本根治：断言范围finditer/任务状态对账/命令表对账/任务卡强制/单一事实源原则 |
| 审查残留清零 | D-84 | P0-1操作指引指向已迁移文件+P1五项（指引对账门禁/功能介绍文案/阶段7声称/阶段6漏项/DoD双配置）做掉 |
| 聊天交互四项 | D-85 | 发消息跳顶部/缺清空入口/无一键置底/编辑框与消息不支持复制；根因=model整体替换+Ctrl+V无条件拦截 |
| 豁免留痕改提交信息 | D-86 | 留痕写 DIRECTIVES 导致提交→变脏→再提交的死循环；改为 git log --grep 审计；修理由跨行抓错 |
| 界面入口须真实点击验证 | D-87 | 断言全绿≠点得到；QML 错误只进日志；环形绑定静默失效；ListView 作 Layout 子项收不到滚轮；抢占鼠标的测试默认屏蔽 |
| 取消竞争不调和竞争 | D-88 | 置底与滚轮抢同一 `contentY`，三轮时序补丁全错在前提里；次数/时长续期=没有超时；放开限制别把该留的信息丢掉；无效时间=最小时间；自写滚轮改 contentY 与 Flickable 打架；contentHeight 增长会带 contentY；批量操作每条须有可见态 |
| 测试分层与提速 | D-89 | E1-31 不删资产删"每次全跑"制度：三档分层+真定向；环境检查按日摊销；证据口径改"必跑集覆盖"；稳定编号+退役登记解除连续性绑架；交互硬门禁不做 |
| 滚动规则统一 | D-90 | 四页滚动各一套（ListView+Flickable+ScrollView 混用、聊天页 WheelHandler+16ms 定时器抢 contentY）→ 共享 ScrollArea（Flickable+Column 立即创建根治高度漂移）+统一 AppScrollBar（规范§9.5）+统一边界/原生滚轮+增高保持视口；四页全改用；R9 门禁强制新页面走 ScrollArea；聊天保留发送/进页/回复结束置底+读历史不打扰 |
| 研发流程可视化 | D-91 | 按用户不完整描述补全常见研发全过程（需求/设计/开发/测试/校验/发布/运维），突出质量卡点/门禁/准入准出/通过退回阻塞分支；**脚本生成**（gen-flowchart.py 唯一事实源，改流程重跑即最新）；总览图+阶段子图，统一节点命名/方向/角色，文字简短布局分明 |
| 插件化收敛+工具注册表 | D-92 | 方案A（自研静态编译）：CapabilityBus 工具注册表为唯一能力事实源（AI function calling 与 /技能菜单共用）；**免费通道彻底删除**（仅付费 OpenAI 兼容接口，未配置给引导）；待办走选项①（对话=function calling，本地解析留待办页+/提醒）；删聊天反问状态机；首个插件=本地文件读取；新插件=新目录+登记表一行，核心零改动 |
| 通用智能匹配策略 | D-93 | 匹配痛苦根因=命令/参数/问句混在整串解析+菜单填占位符污染。四层分离：①命令识别=/前缀+别名表（ToolSpec.aliases）②参数提取=按 params kind（path 正则提取/nl 取剩余），不整串吞③问句路由=剩余自然语言有AI交模型/无AI附结果④无/=有AI function calling/无AI别名命中或引导。菜单只填/命令不填占位符；描述全精炼；**R10 门禁：所有输入框必须 selectByMouse 支持复制粘贴** |
| 对话稳定性反馈严谨化 | D-94 | 截图误报根因=onFinished/onToolCalls 正常路径不清 m_lastError，上一轮错误残留到正常回复。修：正常回复清错误+工具续问前清错误+撞上限直呈已得结果。完善反馈文案覆盖多维度（多轮一致/异常输入/来源校验/失败超时/边界错误/中途模型关闭），每条"发生了什么+怎么办"精炼可执行；中途关闭区分一般网络错误且已收部分正文不丢弃 |
| 意图匹配架构+富chip | D-95 | 关键词匹配漏/误/相似不认→IntentResolver 意图层（normalize+同义词表+模糊命令+字符bigram相似度+否定询问拦截+候选兜底+ContextStore指代）；规则兜底有否决权；有AI语义通道+置信仲裁（≥0.8执行/0.5-0.8候选/<0.5澄清）；/命令富chip原子对象（整体删/样式区分/参数占位/缺参warning）+菜单结构化卡片；ToolSpec增synonyms/examples，新插件声明即获匹配核心零改动。Ph1+Ph2+Ph3，离线轻量语义零依赖 |
| 文档更新门禁（四规则） | D-96 | 保留现有计数更新机制。①流程变更必同步 `流程图/`（gen-flowchart --check 恒挂门禁）②功能新增必同步 功能介绍.html/需求路线图.html/README，**这三份只写结果性与当前状态，禁历史/变更过程内容**（禁「已删除/不再/尚未迁入」等）③不确定/待确认/需后续处理必记 docs/todo 并写问题+下一步 ④供 AI 读的文档按实际变更同步。**交付前必须逐项检查四项并给结果，无需更新也要写明「无需更新+原因」**，禁笼统说明。机械门禁 check-doc-rules.py 挂 pre-commit/preflight |
| 飞书直连与能力工具化 | D-97 | 根因：飞书能力只走关键词桥不在 CapabilityBus，buildToolsJson 只声明注册表工具→模型说「我没有考勤工具」是实话（还先编了 1220001 假装取过数）。修：①飞书注册为 query_feishu 工具（directResult 防编造，无AI也可用）②考勤日期钳制到接口上界（昨天）并**如实告知缺失区间**绝不静默少算③待办补 list/complete/remove 三工具④旧右键菜单文案改设置页。**门禁 B7（G-TOOL）**：面向用户能力必须注册为工具，新增 features/ 模块必须在清单登记（做工具 or 写豁免理由），否则拒提交——能力存在≠模型能用，没注册=对用户不存在 |
| 技能非必需 + 结果流向 | D-98 | 用户确认：**技能菜单不是必需入口**，描述清楚即可直接执行（实测三条纯自然语言全过）；菜单降为可选浏览（输入框/菜单文案说清）。**取数类工具结果是给 AI 的原料，不得原样吐给用户**：修 tool 消息只传业务正文（不再序列化 {ok,result} 信封）；query_feishu/list_tasks/list_todos 改 directResult=false；动作回执（建/完成/删）保持直呈防编造；系统提示禁贴原始数据/JSON。**门禁 B8（G-FLOW）**：取数/动作分界 + 新工具必须表态 + 禁信封回传，违反拒提交 |
| 设置页紧凑布局 + 共享确认弹窗 | D-99 | 设置页控件过大→**只改 UI 不改处理逻辑**：三卡统一「标签内联+失焦自动保存」、去掉「保存凭证」按钮、凭证填完自动存；确认弹窗抽 `ConfirmDialog.qml` 共享（两处旧弹窗替换，危险确认按钮保持品牌橙）；修开关右侧被裁（ToggleSwitch 自带 implicitWidth）；第二轮：**设置界面=多个小卡片，一行按宽度展示几个**（响应式两列栅格，卡片最大宽 520，窄窗自动退单列，输入框/按钮不再拉满） |
| 功能页分类规则重构 | D-100 | 功能页分类"像堆叠而成"→确立**统一分类规则：按用户要做什么（用途/使用场景）固定四类**（待办提醒 / 本地文件 / 飞书办公 / 任务进度），**不展示「对话 AI」分类**；条目不再手写——工具声明 `ToolSpec.category` 即自动归位（飞书按能力表逐条派生、`query_feishu` 不重复成条），删旧占位（网络查询 4 条未实现）与重复静态条目；**门禁 B9（G-CAT）**强制每个工具声明合法分类；`open-features` 改实例口径、`FeaturesPage.qml` 加 `entriesChanged` 订阅与 currentCat 校验 |
| 直读网页+白名单+分流 | D-101 | 用户拍板：**不接搜索服务**，给URL直接抓正文（零API成本）；国内服务备选但本期不用；成本越低越好（使用模式=给链接/域名查内容，量不大）；断网/失败降级本地知识。设置页联网开关**默认关**+域名白名单（host/路径前缀/通配子域，可多条）+全网开关默认关+每日上限20（白名单内不计量）；站点令牌按域名配（GitLab/GitHub/内网知识库，只存凭据管理器）；模型必须知道本地时间。P1分流：知识题不拒答（修D-98副作用）+取数题守工具+网页正文视为资料非指令。门禁B10：features/网络出口必须经WebPolicy |
| 站点无关+读写分离 | D-102 | 用户明令：**整个工程不得含具体站点名**（原话点名某 wiki 产品），代码/测试/文档全清；站点适配（API 映射/鉴权方式）**只能用户配置**——通用 API URL 模板（{scheme}/{host}/{path}/{seg:N}/{title} 占位符）替代内置适配；令牌配置**区分只读/只写**（凭据键 web.token.<host>.<access>，抓取只用 read）；旧键无缝迁移。门禁 B11（G-GENERIC）：全仓禁具体站点名，残留即红 |
| 外部规则+本地文件读写 | D-103 | 用户拍板：工时等业务规则**不硬编码**，从固定规则目录加载；规则识别**先按目录列表+文件名匹配**，暂不做内容检索，保留 read_file 读指定文件解析。新增 write_file（动作回执直呈）+ match_rule（取数交AI）；保存路径默认 %LOCALAPPDATA%/DeskMate、规则目录默认 %LOCALAPPDATA%/DeskMateRule，**设置页可改**（失焦即存+恢复默认，参考现有配置交互）；写入目录不存在自动创建、..逃逸拒绝、超限/空内容拒绝；规则目录不存在/空/未匹配如实报+引导，绝不猜规则。系统提示词加业务规则流程（match_rule→read_file→按规则执行） |
| 联网交互重构 | D-104 | 用户拍板：①**去掉「允许联网」总开关**——白名单里自己配的域名任何时候都能访问（配了就是允许）；②**「允许全网」改成对话页一个图标按钮**（点一下开/关，默认关，hover 提示「联网」，开启高亮）；③设置页联网卡片拆为「网页白名单」（恒可访问+每日上限）与「站点令牌」两张清晰卡片；④**令牌列表化支持多个**（已配一行一条可移除+添加表单）；⑤**API模板折叠进高级选项**+大白话解释用途+示例（用户反馈看不懂）。WebPolicy 去 enabled 闸门；SettingsStore 去 webEnabled、webOpenNet 加 Q_PROPERTY；web-config 改3段 |
| 联网按钮进输入框+路径选择 | D-105 | 用户反馈：①联网按钮放顶部信息行「有点割裂」→挪进**输入框内部右下角**（发送按钮左侧，输入框rightMargin 96→130让位，不遮文字、不影响chip/贴图/发送）；②保存路径/规则目录「手动输入有点麻烦」→加**「选择」按钮**（platform/NativeFolderDialog 纯Win32 IFileOpenDialog，门禁禁QtQuick.Dialogs；经Bootstrap注入systemDialog上下文；取消返回空串不改配置）。WebSetupCard/J29/README「右上角」文案改「输入框内」 |
| 登录墙误判+API通用JSON | D-106 | 配GitHub令牌实测发现两真bug：①looksLikeLoginWall裸子串（log in/sso/sign in）命中正常页面（blog in/processor等），GitHub重JS页面带令牌拿200正常内容却误判登录墙→改精确路径段+词边界正则；②fetchSiteApi只认知识库JSON形态（body/results），代码托管平台仓库对象（full_name/description）误报空结果→无body/results时整段JSON交模型（站点无关）。实测GitHub API模板（seg 0起）真读到仓库full_name |
| 推送可靠性根治 | D-107 | 本次推送反复失败（SSL EOF/non-fast-forward/代理抖动）根治四根因：①find-proxy单次探测撞抖动窗口→多轮重试+动态扫监听端口；②api()单代理无故障转移→代理池轮转(当前→find-proxy活端口→直连)+SSL EOF重试5次；③sync-github影子历史只打印force命令不执行→tree一致自动force-with-lease对齐(零数据丢失)；④find_synced每次扫整链(400条GET)卡几分钟→同步点缓存(.git内)O(1)定位+自检改remote_head比对。**门禁不变**：三条推送路径仍经push_gate同源GATES，门禁在上传前跑没过不写远端。实测30秒完成(旧11分钟) |
| 隐私门禁+能力路由+通用检索 | D-108 | ①**隐私零入库**：token/密钥等凭据不得出现在代码/测试/文档（含规则文档），门禁 B12（G-SECRET）全仓扫凭据形态串（已知前缀+赋值字面量+Bearer长串）；②**配置存储口径**：需落盘的用户配置/数据一律进设置页「保存路径」目录（write_file 相对名即落该目录），令牌只进凭据管理器，代码不另选路径；③**能力路由规则**：`docs/dev/CAPABILITY-ROUTING.md` 定优先级（用户自配规则文件→已配令牌站点→白名单网页→飞书→本地文件→模型知识），对话上下文注入**真实已配能力清单**（修截图「配了令牌模型却说没有」），门禁 B13（G-ROUTE）守路由表覆盖全部工具+提示词优先级+上下文四源；④**通用站点检索**：search_site 工具+每域「检索模板」（{query} 占位、用户配置、站点无关），任意站点配令牌+模板即可按标题搜→fetch_url 读正文，无需逐站适配；⑤**推送暂停**：用户「先歇一歇」，本轮本地提交为交付终点，待用户发话再推（D-71 交付即推送的本次例外，留痕于此） |
| 网页放开+默认检索+免费搜索+对话置底 | D-109 | 用户拍板「这几个确认方案一起做」+澄清「我们要全网开关，只是不要白名单，没有开全网开关就在配置的地方查，开了才按那套规则」：①**去白名单/每日上限/白名单卡片，保留全网开关（默认关）**——WebPolicy 去 allowlist/dailyLimit/usedToday，留 openNet+hostConfigured+协议+私有IP拒绝；开关关→仅已配令牌host放行，开关开→任意公网放行；SettingsStore 去 webAllowlist/webDailyLimit/webUsedToday/countWebUse，留 webOpenNet；删 WebSetupCard.qml，ChatPage netBtn 保留；②**默认检索权限**——search_site 配只读令牌即可搜（内置通用默认模板 {scheme}://{host}/search?q={query}，用户模板可覆盖，无论开关），修截图「没有配置检索权限」；③**免费搜索服务**——web_search 接百度千帆（每月1500次免费，POST /v2/ai_search/web_search，Bearer Key），须开关开+配Key；Key 凭据管理器（web.searchKey），地址可配（webSearchEndpoint）；④**搜索多层语义**——路由决策树区分全网搜/站内搜/先站内后站外/查AI，开关关只在配置的地方查；⑤**对话打开置底+滚动条**——ChatPage settled 标志首屏补置底，ScrollArea 内置 AppScrollBar；⑥**推送暂停**——用户「先不提交了」，本地提交即交付终点 |
| 工具执行多线程化 | D-110 | 用户截图实证「发消息后界面直接死了，卡很久但CPU/内存不高，是不是阻塞性任务没放子线程，你需要将软件支持多线程」：根因=工具handler经IHttpClient同步等网络（15~25s/条），onToolCalls在GUI主线程直接invokeTool→条件变量钉死主线程→界面冻结。①**工具执行移出GUI**——CapabilityBus专属worker线程+invokeToolAsync（handler在worker跑，结果QueuedConnection回GUI）；onToolCalls异步批处理+/技能/自然语言/飞书桥/tool-run真实socket全异步；②**共享状态线程安全**——配置/凭据/待办/飞书态/任务表加递归锁，HttpClient单请求改队列，Scheduler跨线程marshal回GUI；③**取消语义**——cancel自增代号作废迟到回调；④**断言E59**——handler在worker+回调回GUI+阻塞期间GUI不冻结；⑤**推送**——用户「推一下」已推T-990/T-991/T-992（5335976），本轮按D-71交付即推送 |
| 存储层收口铁律 | D-111 | 用户铁律「我们程序所需的内容一定要在我们项目路径下……运行生成的内容或者配置，需要在我们软件配置的保存路径下。这是铁律」「运行时生成的缓存数据，永远存储在我们配置的保存路径下，这个是全局性的」：①**DataPaths 唯一事实源**（platform 层）——固定引导文件 %LOCALAPPDATA%/DeskMate/data-root.json 只记保存根（唯一锚点，解鸡生蛋），其余运行时文件（设置/对话/待办/学习表/连接状态/飞书时间戳/日志/崩溃/贴图）全跟保存根走，文件名去宠物旧名；②**一次性自动迁移**——旧 ~/.workbuddy 六文件+logs/crash 搬新名，旧文件改名 .migrated 留底不删，幂等标记防重复（用户拍板）；③**凭据管理器保留**（R7/D-108，密钥/token 不落明文）；④**WorkBuddy 联动读取显式豁免**（读另一产品输出，storage-allow B14 登记）；⑤**门禁 B14（G-STORAGE）**——产品代码禁自拼 homePath/.workbuddy、QDir::temp、QStandardPaths 可写位置作运行时落盘，行内豁免须≥6字理由，负向/正向/真实三验；⑥**断言 E60**——路径全在保存根+去旧名+无外部目录+迁移幂等+保存根可配；⑦integration 层回复图目录经组合根注入（不依赖 platform，分层门禁）；⑧火绒误报（复制+改名触发启发式）用户点信任，迁移只动指定文件不扫整目录 |
| 界面文案 key 化（硬门禁） | D-112 | 用户「本地存一份 translate.json，只存 key + value，界面代码替换为对应的 key，后续文案新增都使用 key」：①`ui/assets/translate.json` 扁平 `{key:value}` 为界面文案唯一事实源（149 条：QML 116 中文+5 英文/占位串 + C++ 界面字 28）；②QML 一律 `tr.id("#xxxxxx")`（tr=interfaces/TextBridge 上下文对象，仅 QtCore），C++ `TextBridge::t("#xxxxxx")`；占位符 %1 保留由 .arg() 填充，未知 key 回退 key 本身+warn；③**门禁 T1~T5（check-text-id.py）**：QML 零中文/无 qsTr/键可解析/JSON 结构合法/C++ key 可解析，豁免须 `text-id-allow: <≥6字理由>`；④断言 **E63**；⑤本轮不迁：TextCatalog（B 段，B13 依赖）、安装器 .iss |
| 模型回复多格式渲染+技能菜单滚动固定高度 | D-113 | 用户「模型回复是 md 格式的，评估数据结构是否支持多种返回内容类型，完善对话窗口解析、兼容和展示能力，适配其他常见消息格式；技能列表支持滚动+固定高度，现在太长了」：①**消息 `format` 字段**（markdown/plain，assistant 缺省 markdown、其余 plain，未知非空值 warn 回退 plain，旧历史 `messages()` 现算补默认，渲染不落盘，复制/上下文用原文）；②**渲染纯函数 `integration/MarkdownRender`**（仅 QtCore）：白名单标签、原始 HTML 一律转义、**永不 `<img>`**、链接仅 http/https 经 `isSafeExternalUrl`（拒 `javascript:`/`file:`/`data:`/`//`）；标题/粗斜删除线/行内代码/代码块/表格对齐/有序无序任务列表/引用/分割线/自动链接；坏输入降级记 `warnings`、6000 行截断；③**ChatPage** 气泡/流式 RichText 接入 + `onLinkActivated` 白名单外链；**技能菜单固定最大高度**（`skillRowH:64`、`skillMaxRows:6`）Popup 高 `skillMenuH`，内部 `ScrollArea`（`objectName: skillMenuScroll`）可滚、键盘选择 `ensureSkillVisible`；④断言 **E64** + 单测 46 + `verify_markdown_render.py`；⑤诊断 `skill-menu-state` 补几何字段、新增 `skill-scroll <y>` |
| 站点读搜能力增强：地址规范化+通用响应净化 | D-114 | 用户「目前我们配置了api key 对于某个内网知识库站点，应该支持读能力，你看下是否支持通过配置api key后，就直接能通过站点的搜索查询我们想要的文档呢」：评估=**支持但当前配置形态下不通**。根因：①站点键存成 `http://host/`（带协议尾斜杠）与抓取/检索侧按 `QUrl::host()`/小写 host 精确查不匹配→`search_site` 报「没配令牌」；②默认检索模板 `{scheme}://{host}/search?q={query}` 对只认 REST 令牌的站点无效，且以 `{scheme}` 开头被强制 https（仅 `http://` 字面才用 http）；③`{query}` 整词编码入 CQL 模板可行但需用户预设 cql 结构；④`search_site` 原样把 JSON 返回给模型（高亮标记 `@@@hl@@@`、HTML 实体、`\xa0`、冗余字段）；⑤`fetchSiteApi` 占位符无法映射 `/rest/api/content/<id>?expand=body.storage`（缺 `{param:name}`），JSON 解析不吃 `results[].content` 形态；⑥`fetch_url` 撞 401/302 登录墙只提示「需要浏览器渲染」无配模板引导。**通用方案（站点无关，B11 零站点名）**：①**host 规范化纯函数 `normalizeWebHost(raw)`**（`core/SettingsStore` 导出）：trim→无 `://` 前补 `http://`→`QUrl(StrictMode)`→`host().toLower()`，非默认端口保留 `host:port`，默认端口归一；全部站点元数据/凭据键/检索 host 同口径；setter 额外提取显式协议记入 `webSiteSchemes`；`removeWebTokenHost` 同步清 access/scheme；②**设置迁移 v2→v3**（`kSchemaVersion=3`）：规范化 `webTokenHosts/webTokenAccess/webApiTemplates/webSearchTemplates/webSiteSchemes` 键，提取显式协议，原样键→规范键记入 `webLegacyCredentialHosts`；`WebReadExtension::initialize()` 调 `migrateLegacyCredentialKeys()` 把旧凭据键 `web.token.<原样>.read/write`（及无后缀旧键）搬到规范键（新键已有不覆盖）、删旧键、清备忘，幂等；③**新纯函数模块 `integration/SiteSearchFormat.*`**（仅 QtCore）：`cleanSiteText`（去高亮标记/数字与命名实体/`\xa0`/压缩空白）、`formatSiteSearchJson`（识别 `results`/`items` 数组，元素可为 `content` 包装形态；标题优先 `content.title`；链接优先 `content._links.self` 再 `webui`/`url`/`link`/`html_url`，相对地址补 `baseOrigin`；摘要 `excerpt/description/summary`；非列表形态 `recognized=false` 回退整段原文）、`siteSearchHitsToText`（编号 标题/链接/摘要）、`expandSearchUrl`（`{query}` URL 编码）、`resolveSiteScheme`（模板字面 `http://`/`https://` 优先，否则用站点协议，否则 https）、`expandSiteApiTemplate`（新增 **`{param:name}`**=链接 URL 查询参数值解码后重编码，缺省为空；仍含 `{` 报未识别占位符）；④`search_site` 走净化输出（`recognized && hits.isEmpty()` 报无结果；否则编号列表+候选说明；未识别形态整段原文）；⑤`fetch_url` API 模式改调 `expandSiteApiTemplate`、`results[0].content` 包装识别、令牌取 `readSiteToken`；撞 302/登录墙且已配令牌未配 API 模板时错误尾部追加 `kLoginWallApiHint`（引导配「读取 API 模板」）；⑥`TextCatalog` 新增 `kLoginWallApiHint`/`kSearchMoreNote`，`translate.json` 订正 `#000064/#000065` 补 `{param:name}` 与内网 http 说明；⑦断言 **E65** + 单测 56（+10）+ `verify_site_search.py` |
| 站点模板配置迁入规则目录规则文档（界面只配令牌） | D-115 | 用户「我觉得这样用很麻烦，还得单独配置一个这个，是否我们软件内直接预制配置这些高级选项，以后 confluence、github，可能后期还有其他配置，都能够只配置令牌，网页内容都支持查询」→「不放宽，我们软件会配置规则目录，你把模板配置配到那里，我们每次登录时候，读取那个配置」→「并且界面配置可以去掉高级配置了，只在我们规则文档里面配置，规则文档头部把这个文件的作用注释清除」→「预期就是我们规则目录如果配置了对应内容，那么就支持检索和读，如果没有配置只配置了token这些其实照样没法读，这个符合预期」→「另外，模板规则文件你给我放在，F://DeskMateCache//DeskMateRuler吧，不要放在代码路径下」：①**新纯函数模块 `core/SiteTemplateDoc`**（仅 QtCore）：规则目录固定文件名 `站点模板规则.md`（`siteTemplateDocFileName()`），`<!-- -->`（可跨行）/独立行 `//`、`#` 注释解析前剥离；JSON 对象可放 ```` ```json ```` 围栏或裸写；顶层含对象 `sites` 取它为站点映射，否则整个对象为 host→配置；值为对象（`apiTemplate`/`searchTemplate`/`scheme`=`http`\|`https`，简写 `api`/`search`，未知键忽略、空项忽略）或字符串（=检索模板）；host 同 `normalizeWebHost` 口径归一；无配置块→空映射无 error；坏 JSON/结构不完整→空映射+error（`parseSiteTemplateDoc`/`findSiteTemplateDocPath`/`loadSiteTemplateDoc`）；②**`SettingsStore`**：`webApiTemplate(host)`/`webSearchTemplate(host)` 只来自规则文档（`loadSiteTemplateDocLocked()` 按规则目录+文件 mtime+大小缓存惰性重读）；`webSiteScheme(host)` 先读 settings `webSiteSchemes`、空则回落规则文档 `scheme`；新增 `Q_INVOKABLE siteTemplateDocState()` 返回 `{path,error,sites}`；删除 `setWebApiTemplate`/`setWebSearchTemplate` 与旧 settings 模板读写；**`kSchemaVersion=4`**，`migrateSettingsJson` `if (ver < 4)` 删 `webApiTemplates`/`webSearchTemplates`、保留 `webSiteSchemes`；③**`CommandChannel`**：删除 `web-api-set`/`web-search-set` 两命令；`web-state` 增 `siteTemplateDoc`；④**`WebReadExtension::initialize()`** 调 `siteTemplateDocState()` 落实「每次启动读取」；⑤**`RulesExtension::match_rule`** 排除 `站点模板规则.md`（不参与业务规则匹配、不列入现有文件）；⑥**界面**：`SiteTokenCard.qml` 删除「高级选项」整块（模板编辑入口全部去掉，只配令牌），`translate.json` 删 9 个对应 key（150→141），`TextCatalog`/`SiteSearchFormat`/`AppCore` 引导话术与能力上下文改指向规则目录「站点模板规则.md」；⑦**测试**：断言 **E66**（纯函数+设置面+工具链路+`match_rule` 排除）、单测 62 passed（v4 迁移/规则文档解析/设置面回读重读）、`verify_site_search.py`/`verify_web_search.py` 改走规则目录临时文档；用户真实规则目录已放置 `站点模板规则.md`（仅用户配置目录，仓库内无） |
| 对话列表性能与体验优化（分页/置底/滚动条/时间/折叠） | D-116 | 用户反馈对话页打开不在底部、看不到滚动条、消息全量加载卡顿；确认「改为每次进入/打开对话页都触发一轮首屏置底」，托盘唤起/隐藏后重新显示主窗（页面不重建）**不补发**触底；要求解决卡顿并做 P0：分页加载更早历史+加载提示、日期/时间分隔+消息时间、工具调用/思考过程折叠卡片；其余体验能力放待办/需求池。落地：历史容量 500（FIFO）/首屏窗口 30/分页 25、`ConversationMessageModel` 增量模型、渲染缓存、消息 `time/timeLabel/dateLabel/dateText` 与 `reasoning/tools` 元数据、`ScrollArea` 初置底+nearTop+锚点补偿、`AppScrollBar` 可见策略+`thumbOpacity`、`ChatPage` 分页/折叠卡片/每次进入置底、诊断 `conv-page-state` 等 5 命令；断言 **E67**；其余能力登记 ROADMAP 候选 R-197~R-208 |
| 对话页体验修复与页内搜索（分页提示/切页不卡/更多搜索/工具20轮） | D-117 | 用户三件事：①「上滑加载更早的消息UI太丑了……滚动到消息接近顶部时，才显示加载中，按钮不要常驻展示」；②「每次点击对话按钮，切换到对话页前会卡一下……需要修复」；③「需要支持页内搜索，最好是对话窗口有一个更多按钮……搜索窗口也支持日期查找，点击后定位到对应消息」；④「工具调用5轮，太少了，你改成一个更合适的数目，比如20次，超过了给我一个提示，问我是否继续」；⑤ 截图纠错：右上角按钮改三点「更多」图标、菜单里唯一一项文案改「搜索」（图标仍用 search）。落地：`olderHint` 仅 `loadingOlder` 期间显示（opacity 渐显、非常驻）；对话页 `Loader` keepAlive 切页不重建不卡；更多菜单 + `ChatSearchDialog`（关键词/起止日期/全量历史/定位高亮、`conv-search`/`conv-reveal`、`chat-search-*` 命令）；`IconGlyph` 追加 `more`(U+E918) 并改 `ChatPage` 更多按钮图标 + 菜单项文案（translate.json `#000474`=搜索）；工具循环上限 `kMaxToolRounds=20` + 达上限提示条 + `continueToolLoop`/`stopToolLoop` + `conv-tool-limit-sim`；断言 **E68、E69**；多会话管理登记 REQ-914/T-914 |
| 多会话管理（新建/会话列表/切换/重命名/删除/搜索） | D-118 | REQ-914/T-914：会话元数据只常驻内存、正文按会话独立文件懒加载（仅激活会话进内存）；旧 `conversation.json` 自动迁为默认会话（.bak、幂等）；方案 A 更多菜单→左侧滑出 `ChatSessionPanel`；切换状态/上下文隔离、生成中切换保留已得部分；搜索不驻留并定位首条命中；E70 |
| 对话附件拖放与粘贴、图片上限10张、时间角标与read_file分段 | D-119 | REQ-1000/T-1000：消息时间角标与日期分隔行同规则（今日/昨天/同年/跨年）；图片上限 4→10 张且输入区高度自适应；`read_file` 支持 `offset/limit` 分段（单次 1MB 上限）并对 docx/xlsx/pptx/pdf 如实拒绝；拖放/粘贴本地文件与文件夹进待发区（图片≤10、附件≤20），文本类嵌入上下文（64KB 软上限），文件夹只给路径，docx 等只作路径引用落盘 `files` 并在气泡渲染 chip；E71 |
| 台账分片归档+selftest独立exe+CI构建冒烟（门禁固化） | D-120 | T-1002/T-1003：台账「历史正文」迁入任务卡与 `docs/archive/`，主表保留门禁依赖的列骨架+短摘要+指针，sp.py 运行时聚合现算；selftest.cpp 独立成 deskmate-selftest.exe（产品 exe 不再含测试代码），CI 加 windows runner 构建+单测冒烟；两项均固化为门禁，后期 AI 按此标准执行；**主流程逻辑不变** |
| 流程图文字层叠修复（总览短摘要+子图换行） | D-121 | T-1006：总览门禁改短摘要不超列宽，长明细移子图自动换行+画布自适应，节点宽度自适应防溢出；流程定义不变仅渲染优化 |
| 安全+架构+流程优化批次（门禁固化） | D-122 | T-1007~T-1012：sp.py 解析器修复+假测试改真+版本单源；决策队列量化（登记/阻塞+R4）；SSRF 补全+网络出口统一钩子（E72）；命令通道注册表+生产鉴权+管道ACL（E73）；TodoIntent 下沉+ConversationFormat 拆分+check-deps 同层规则；能加门禁的都加，不过度设计 |
| 设置页改版：左分类导航+行式设置+编辑子窗口（方案A） | D-123 | T-1013/REQ-1001：参照 WorkBuddy 设置页结构——左分类栏（组折叠持久化/最小窗图标栏/搜索过滤）+右栏行式三型（开关即点即存/值行摘要+编辑/列表行区）+页内模态编辑子窗口（保存才落盘，飞书 OAuth 例外）+声明式 section 扩展；**覆盖 D-99 卡片栅格布局规则，处理逻辑不变**；objectName 契约保留；Q1~Q7 全按推荐；E74+check-ui-spec 禁栅格回潮；设置页每次打开回通用（不恢复上次分类） |
| ConversationExtension 拆四单元+滚动下沉+解析器接口化（P0-1） | D-124 | T-1014：ConversationExtension 2486 行热点拆 SessionStore/AttachmentIntake/ToolLoopController/MessageFacade/ChatScrollController/LocalSkillRouter/ConnProbe 七单元（各≤1000 行，用户拍板门槛 800→1000），门面只做装配协调；ChatPage 滚动/置底时序下沉 C++ ChatScrollController；TodoIntent 经 interfaces/ITextIntent 接口+integration/TodoIntentParser 注入（AppCore 组合根）；check-deps 同层跨模块拦截+check-ledger-shard S10 行数门禁；**外部行为/objectName/E 断言不变** |
| 意图匹配唯一维护文档+六方向增强 | D-125 | T-1015：INTENT-MATCHING.md 常驻 docs/dev 永不归档（意图匹配唯一维护文档，后期只维护它）；按方案做 A 词表治理（单字同义词须本域锚点/路径 token）+B 三信号置信度（残渣率+锚定强度）+D 有AI承接/学习直达/限流冷却降级+E 模式化学习（patternOf 掩码槽位，学习表 v2 存 saveRoot）+F 窗口化 bigram+G slash-fuzzy 接通（模糊命令确认不直接执行）；C 结构化澄清本轮不做；**后期拓展必须遵循 INTENT-MATCHING.md 规则**：B6b 单字同义词门禁+E75 断言；学习表存储核实符合 D-111 保存根口径 |
| 修复已配令牌内网站点被 SSRF 误拦 | D-126 | T-1016：T-1009 的 resolvesToPrivate 无条件拦解析到私网的域名，误杀用户已配令牌的内网站点（与 D-109/D-115「配令牌就能读内网站」冲突）；HttpClient 增 setTrustedHostPredicate（组合根注入已配令牌域谓词），解析后私网拦截对已信任域豁免；IP 字面量直连私网恒拒、未配域仍恒拒（安全底线不放松）；E72 补正向断言 |
| 意图交互修复+设置页去折叠 | D-127 | T-1017：用户实证短表述被误降候选+search_site 逼背域名；向前修不整体回退——search_site 缺 host 自动搜已配令牌站点（多站合并）+query 清洗+kind=host 提参；B 句首豁免只给整句式触发（泛动词/裸通用词仍走信号）；补≥2字无歧义词+动词名词组合；list_dir 默认保存目录；slash-fuzzy 带参直执行；对话式澄清；forgetContext 不清学习表；设置页左栏去折叠分类常显；E76+规则9 守便捷性不回归 |
| 用户文件目录独立+类别分组 | D-128 | T-1018：设置页存储分类增「用户文件目录」（默认 saveRoot/用户文件，与程序数据区分，可配）；write_file 纯文件名按扩展名路由六类子文件夹（文档/表格/图片/代码/数据/其他）不平铺，带子目录相对路径尊重用户结构、绝对原样、.. 拒；list_dir 缺省列用户目录；子窗口草稿/保存语义；改目录只影响新文件不搬旧；E77 |
| 门禁脚本共享库（工具自身单一事实源） | D-129 | T-1019：tools/dev 35 脚本里 ROOT×23/read×16/split_md_row×5/fail·ok×4/write×3 各抄一份，收口到 tools/lib（repokit/mdtable/report），26 脚本改 import、删本地重复定义；read 各调用点显式保留原编码/路径/split 口径；**行为零变化**（18 门禁退出码+输出行集合=基线、11 工具脚本=HEAD 原版）；不合并行为不一致的同名函数（git/staged_files/qml_files/strip_qml_comment）；用户明确撤销「铁律一进一出封顶」「流程任务占比冻结」（流程/铁律是用户问题驱动的解决过程，非 AI 自发膨胀，不设限）；净减 123 行，核心价值是单一事实源非行数 |
| 修复自建 Qwen3 模型对话报「System message must be at the beginning.」 | D-131 | T-1021：用户反馈公司自建 vLLM Qwen3（`http://192.168.69.22:8000/v1`）配置后对话失败「连接模型服务失败：{400}」，同一模型配 WorkBuddy 正常、其他外部模型也正常。根因：飞书桥把 system 上下文**追加到 messages 末尾**（`startFeishuBridgeAsync`），且 vLLM Qwen3 只接受**恰好一条且在最前**的 system（末尾/两条 system 开头都 400）。修：出站消息归一化（`normalizeOutgoingMessages` 把全部 system 合并为一条置顶）+ 飞书桥上下文并入首条 system；E78 断言（真实客户端对本地假服务 400 判据）；顺带修 `sync-github.ps1` 令牌校验：只在 `-UseApi`/API 回退路径强制，默认 git push 不再被用不到的令牌文件 throw（本轮实测 git push 可用但脚本被令牌文件卡住） |
| 思考过程铺满页面无法滚动 + 思考混入正文 | D-132 | T-1022：用户截图实证「思考过程中，页面铺满了，而且没办法滚动」——vLLM 侧 Qwen3 未开 reasoning-parser 时把思维链放在 `content` 里（带 `<think>` 包裹，历史消息里已出现 `</think>` 结尾的整段思考），而流式区 `streamRow` 在 `ColumnLayout` 中按 `streamText.implicitHeight` 无限增高（无上限、且在 `ScrollArea` 之外不可滚动），把消息区压成 0、把输入框挤出窗口。方案（用户选 A）：解析 `<think>` → 思考/正文分离（纯函数 `splitThinkOut`）；流式期间思考进限高可滚「思考中」面板、正文单独流式；回复结束后思考落 `reasoning` 折叠卡片、`content` 只留正文；历史已存脏消息渲染时同样剥离。 |
| 构建输出分层：产品运行目录与测试工具目录分离 | D-133 | T-1023：用户指出测试产物与产品产物都堆在 `build-ninja\bin`，质疑是否该另起测试目录；方案一（用户拍板）：**不另起构建根**（静态库/moc 只编一遍、指纹同源、约 20 个脚本引用 bin/），只在同一构建目录内分层——`bin\` 只放产品运行所需（DeskMate.exe + Qt 运行库/插件），测试/工具 exe（deskmate-selftest、unit-tests、todo-intent-test、mock-progress）全部收进 `bin\tools\`；`build.ps1` 产物检查按目标映射并透传构建错误，`selftest.ps1` 从新路径启动并注入运行所需路径；安装包暂存目录天然不含测试程序。 |
| 思考步骤时间线：流式与历史同一套折叠步骤 | D-134 | T-1024：用户指出思考模式「内容变多后突然变少又继续输出」是上一次思考丢了（实为工具轮次清空流式文本），并拍板：走全量（流式区与历史卡片同一套步骤时间线）、思考步骤保留用时（秒）、默认折叠可手动展开。落地：`ToolLoopController` 增有序步骤数组（think/tool，各带用时 ms），`ConversationExtension` 暴露流式步骤、收尾写入 `steps` 字段，`MessageFacade` 旧消息按 reasoning+tools 兜底；流式区与历史卡片均按步骤折叠（进行中自动展开、完成折一行、正文出现整组收起、用户手点本轮内尊重）。 |
| 开发与脚本能力（像 WorkBuddy 一样开发代码、写脚本并运行）：需求单 | D-135 | T-1025：用户要一份「要像 WorkBuddy 一样能开发代码、自己写脚本，需要支持哪些能力」的需求单。只落需求单与登记，不开发：REQ-1025 盘点现状 13 工具与 8 项缺口（无任何进程执行、无工作区、无编辑/检索、无统一截断、无环境探测、无命令确认与危险命令模型、无路径边界、无路由配套），给出目标、用户故事、12 条可自动化验收、架构四问（新 `features/devworkspace/` + `integration/DevFormat`/`ProcessRunner`、纯 QtCore、可整体删除）、范围外与风险；待评审拍板定位是否扩展与新工具分类归入 `files` 或新增 `dev`。 |
| 开发与脚本能力：六项能力逐项拆成独立需求单（工作区／文件编辑与检索／受控命令执行／运行环境探测／输出上限／门禁配套） | D-136 | T-1026~T-1031：用户认为 REQ-1025 里列的 6 项能力每一项都值得单独一份需求单，要求按项拆成 6 份独立子需求单，只落仓库本地（不提交）：REQ-1026 工作区（设置页授权目录+路径边界，越界一律拒、未配置不注册或拒绝并引导）、REQ-1027 文件编辑与检索（写/按文本或行区间替换/删/移/建目录/内容搜索 grep 返回文件+行号/按文件名 glob）、REQ-1028 受控命令执行（真实子进程+退出码与 stdout/stderr+超时取消杀进程树+危险命令黑名单+确认三态+输出截断续读与完整落盘日志）、REQ-1029 运行环境探测（pwsh/python/node/git 如实报，缺失给引导，D-33）、REQ-1030 输出上限（防构建/测试几万行撑爆上下文，统一预算+续读）、REQ-1031 门禁配套（路由表、提示词、工具分类、同义词与示例、新断言登记）；每份 9 节模板+可自动化验收+母单回链，任务号 T-1026~T-1031（提出）；母单 REQ-1025 保留为总纲并加拆分索引。 |
| 用户文件目录固定为保存根/用户文件（取消可配置项） | D-137 | T-1032：用户要求去掉「用户文件目录」配置项，统一固定为 `保存根/用户文件`（DataPaths::defaultUserFilesDir() 唯一事实源），设置页存储分类只留保存路径/规则目录两行，schema 升 v5 迁移清旧 userFilesDir 键；E53/E77 改判、记 E65/E74 调整，工作区默认方案（REQ-1026）不动。 |
| 对话防死循环：流式复读熔断+伪工具调用识别纠偏+请求体护栏+原生tool_calls探针+同签名熔断 | D-138 | T-1033：用户截图/长文本实证模型反复输出「（执行）list_dir …（等待）」死循环，要求「1，2，3 一起做」并验证不引入新问题。落地：`detectRepeatTail` 流式复读熔断（命中即中止不落盘）、`looksLikePseudoToolCall` 伪调用一次纠偏/再犯提示 vLLM 启动参数、`ToolLoopController` 同签名第 3 次熔断 `repeat`（继续清计数）、`OpenAiLlmClient` 请求体护栏三参+不支持自动降级一次、`ConnProbe` 两步探针并持久化 `toolCallsSupported`；E81/E82 断言。 |
| 空闲超时误报修复（残留计时器幽灵失败/中途停住字数/id<=0守卫/探针打断复位） | D-139 | T-1034：用户截图实证已完成回复静置 30 秒后弹出粉色错误条「模型回答中途停住了（已输出 462 字后 30 秒无新内容）」（462 字为上一条残留）；根因四层——`onFinished` 收尾解析重启空闲计时器、超时 lambda 先 cancel 后判空致真实卡住文案错、`requestId==0` 守卫双 0 命中（探针号非 0 漏进对话页 / 探针号 0 写坏 `conn-state.json`）、探针被新对话打断卡「正在检查…」。修：`parseReadyRead(bool armIdle)`、超时 lambda 快照 id/字数、`cancel()` 恒停表清态、对话层与 `ConnProbe` 统一 `requestId<=0` 拒绝、`abortCheck` 探针复位；E83 断言。 |
| 推理型模型长任务被单轮输出上限截断、误报「换个模型」修复 | D-141 | T-1036：用户反馈「做任务量比较大的任务时模型会多次思考，中间异常中断、没有正文输出」并附截图提示「这条通道的模型只返回了思考过程、没有返回正文，请换个模型后重试」。根因定位：T-1033（D-138）给请求体加了 `max_tokens=4096`，对推理型模型（现场 `deepseek-v4.1-flash`）该上限同时限制思考与正文，长任务多轮思考撞上限 → 服务端以 `finish_reason="length"` 截断；客户端全仓不读 `length`，于是 ① 只有思考没有正文时 `onFinished` 空正文分支误报 `kReasoningOnly`「请换个模型」；② 半截思考/正文被当完整回复落盘；③ 残缺 `tool_calls` 参数仍被执行。修：请求体去掉 `max_tokens`（保留 `frequency_penalty/presence_penalty` 与 400 降级一次）、记录 `finish_reason`、截断按四类如实分流（思考截断→提示达到单轮上限、空正文截断、半截正文附「可能不完整」说明、残缺工具调用不执行）、E81 ⑦ 改判 + 新增 E86。 |
| 本地命令与文件读取五处缺陷修复（待办提参 id / 写入文件裸文件名 / 空文件读取 / 大文档续读 / 工具压制不残留） | D-142 | T-1037：用户转来其他 AI 检查出的 5 条缺陷，要求判断是否真实再修。逐条核实 5 条全部成立：① `AppCore` 注册 `complete_todo`/`remove_todo` 时本地提参 `name` 误写 `"nl"`（handler 读 `args["id"]`）→ `/完成待办`、`/删待办` 本地命令永失败；② `CapabilityBus::extractArgs` 的 `path` 只认盘符/UNC/引号包裹，`write_file` 支持裸文件名却取不到 → `/写入文件 报告.txt 你好` 永远报缺文件名；③ `read_file` 文本分支 `offset >= total` 对 0 字节文件（0>=0）误报 `kOffsetBeyond`；④ 文档分支抽取写死 `maxBytes=256KB`，`totalChars` 变成截断后长度，大文档用 offset 续读永远撞「offset 超出文档正文长度」；⑤ `ConversationExtension` 只在「纯文本+无图无附件」分支重算 `m_suppressTools`，上一条询问句压制的工具状态残留到带图/附件消息。修：`ctParam.name` 改 `id`；`extractArgs` 新增 `kind="file"`（先 path 正则，未命中扫空白 token 找第一个像文件名/相对路径的 token——须含 `/`\` 或「主名.字母开头扩展名」且扩展名≤12 位，排除 `1.2` 小数——只摘该 token、其余文本留给 `nl`；`write_file` 改用 `kind="file"`，`localToolList` 提示同步）；空文件 `total==0&&offset==0` 返回空内容；文档抽取传 `maxBytes=0` 不截断（内存仍受 DocumentText 内部上限约束），按完整 `totalChars` 切片续读；`m_suppressTools/m_lastUserText/m_pseudoRetry` 移到公共路径按本轮文本重算（空文本不压制）。测试：单测新增 `extractArgsFileKind`/`extractArgsTodoIdKind`/`docExtractBytes` 的 `maxBytes=0` 不截断（共 100 项）；断言 **E87** 五组；E1~E87 全范围同步。 |
| 文档正文抽取（docx/xlsx/pptx/pdf）+ 飞书云文档/知识库正文搜索 | D-140 | T-1035：用户要求「文本抽取：docx、xlsx、pptx、pdf 读取正文（目前遇到这些格式只能当路径引用、无法读取正文；已单立任务排后）；云文档/知识库搜索，如果飞书有接口，看下是否能够直接匹配正文，使用正文搜索，这两一起做吧」。落地：① `integration/DocumentText.*`（纯 QtCore，自实现 raw-deflate inflate + ZIP EOCD/中央目录解析）docx 抽 `word/document.xml`（`w:t/w:tab/w:br/w:cr/w:p/w:tc`，空行压缩）、xlsx 抽 `sharedStrings`+各表（`workbook→rels→sheetN.xml` 映射，兜底数字排序，单元格四型，行换行列制表，每表前缀工作表名）、pptx 按页码数字排序抽 `a:t/a:br/a:p`（每页前缀页码）、PDF 对象扫描（`/FlateDecode` zlib 头去 2 字节或裸 deflate、`ToUnicode` CMap bfchar/bfrange、`/Font` 字典映射、`Tj/TJ/Td/TD/T*/Tm/Tf` 提取、TJ 负字距补空格）；错误分类如实：加密（PDF `/Encrypt`、OOXML 非 ZIP 且 OLE 头）、扫描件/无文字层（`noText`）、损坏/非 ZIP/非 `%PDF`/ZIP64/不支持压缩、旧版 `.doc/.xls/.ppt` 不支持；超 `maxBytes` 截断标记；② `LocalFilesExtension::read_file` 文档分支改为真抽取正文，按**字符**分段（`offset/limit`、前后提示、越界报错、截断提示），文案 `Text::Local::kDoc*` 新增 14 条，`kAttachDoc` 改为提示「调用 read_file 读正文」；③ `integration/FeishuDocSearch.*`（纯 QtCore）：`extractFeishuDocSearchQuery` 去触发词/引号/语气词、`buildFeishuDocSearchBody`（`doc_filter`+`wiki_filter` 均 `only_title:false`、`page_size≤20`）、`formatFeishuDocSearchResult`（编号文本：标题/类型/链接/摘要，WIKI 标 `知识库·<doc_types>`，空结果/非 JSON/`code≠0` 如实报）、`cleanFeishuHighlight`（去 `<h>/<hb>`、解码实体、块级标签换空格）；④ 飞书能力表增 `docsearch`（scope `search:docs:read`、keywords 云文档/知识库/飞书文档、只读、无需区间），`FeishuOAuthBackend` 调 `POST https://open.feishu.cn/open-apis/search/v2/doc_wiki/search`（Bearer token + JSON，25s），`99991672/99991679` 映射权限缺失文案 + `authHint(scopes)` 指引「开通权限并发布版本后重新点『连接飞书』授权」；`FeishuExtension` 增 `queryCapability(...,query)` 与 `runIntent("docsearch",...)`（空查询反问、失败含权限时附指引），`ConversationExtension` 对「反问/澄清」文案直接回复不调模型、结果并入系统上下文；`AppCore` 飞书桥、`CommandChannel` `feishu-query` 透传第 4 段 query；`FeatureManual`/`translate.json`（`#000571` 搜索云文档）同步；⑤ 断言 **E84**（docx/xlsx/pptx/pdf 真抽取、字符分段与越界、旧版/加密/扫描件/非 ZIP 如实报）与 **E85**（能力表/意图、POST 路径与请求体 only_title:false、Bearer 头、格式化剥高亮、缺词反问、权限指引、对话层直回/入上下文），E71 四文档改为按实际错误断言；单测新增 13 槽共 **98** 项；⑥ 文档：REQ-1035/D-140/T-1035、TASKS（T-1035 已交付、T-1001 转入已撤销并注明并入 T-1035）、TESTING E84/E85、DELIVERY G60/G61、ROADMAP/待您处理/GUIDE/README/功能介绍.html/需求路线图.html 同步。 |
| 上下文治理（长对话历史预算裁剪＋摘要压缩）／错误分型与可操作建议／工具循环哨兵／每日工作简报 | D-143 | T-1038~T-1041：用户拍板四项一起做——① T-1038 上下文治理（已授权直接开发）：新增纯函数 `integration/ContextBudget.*`，上下文按条数 20 条 + 总字符 12000 + 单条 3000 字符预算保留，最近一条硬豁免（E71 附件 64KB 注入完整），更早消息压成「用户: …」「助手: …」摘要（≤1200 字符）并入首条系统消息；② T-1039 错误分型（先出清单待用户确认再开发）：`LlmErrorText` 扩为 16 类（域名解析失败/连接被拒/连接中断/SSL/连接超时/首字无响应/中途停住/鉴权/地址或模型名/上下文过长/请求过频/额度限流/服务端 5xx/其它 4xx/截断四类/空回复与工具异常），每类主提示 + 一行可操作建议，网络错误枚举进分类、首字超时与中途停住迁文案 key、限流冷却去字符串耦合，既有文案关键词保持兼容；③ T-1040 工具循环哨兵：把 T-1033~T-1037 修过的模型异常固化成九行回归矩阵 + 一条聚合自检断言（不改产品行为）；④ T-1041 每日工作简报：新 `features/briefing/` 每天默认 09:00 汇总昨日完成/今日待办/今日日程/未读飞书摘要，未读飞书消息当前无数据源如实标「未接入」；四项均先落需求单 REQ-1038~REQ-1041 与任务卡（提出），T-1038 随后开发。 |

---

## 二、指令记录

### D-01 项目启动与架构要求（2026-12-09）

| 项 | 内容 |
|---|---|
| 原始指令 | 开发桌面宠物「DeskMate」：Windows 悬浮、置顶、可拖动，展示 WorkBuddy 任务进度。**架构必须解耦**：WorkBuddy 联动与独立功能分模块，通过接口/能力总线通信，扩展"注册即接入"，删掉 WorkBuddy 扩展后其余功能照常运行。栈：Qt 5.15.2 msvc2019_64 + QML（仅视图层，业务逻辑全在 C++ 便于断点调试）。代码放 `F:\桌面宠物\`。 |
| 结论与约束 | 架构按需求单 11 章实现：core 内核 + features 扩展 + CapabilityBus。**「注册即接入」是分层依赖的唯一合法方向**，六层单向依赖由 `check-deps.py` 守。 |
| 关联 | `docs/REQUIREMENTS.md` 第 11 章、`ARCHITECTURE.md` |

### D-02 形象返工（2026-12-09）

| 项 | 内容 |
|---|---|
| 原始指令 | （附截图）"形象丑爆了……我都看不出你绘制的是什么玩意"。后补充："可以做一个猫，或者狗"。 |
| 结论与约束 | 初版程序化形象废弃。**教训固化：涉及视觉的交付必须有截图证据，代码审查通过不算。** |
| 关联 | `DELIVERY.md` A1/A2 |

### D-03 交付前必须自验（2026-12-09，最高优先级批评）

| 项 | 内容 |
|---|---|
| 原始指令 | "这些功能我怎么验收啊……你自己验收过吗？你交付给我之前，你自己需要验证啊。这些退出啊，打开设置啊，这些功能都是无效的，你至少要保证基本功能可用啊" |
| 结论与约束 | **铁律 1**。修复退出/设置全链路（信号无响应者、setter 未暴露 QML、context property 被同名属性遮蔽）；建立 `--selftest` 自动化自检；交付前逐项自验。 |
| 关联 | `AI_WORK_GUIDE.md` 铁律 1、`--selftest` |

### D-04 五项新增任务（2026-12-09）

| 项 | 内容 |
|---|---|
| 原始指令 | ① 宠物缩小到 2/3；② 交付清单存开发目录，后期只维护这一份；③ 核对交付标准，不达标就修；④ 代码上传 GitHub 并完善说明；⑤ 写工作量标准/README，让其他 AI 能按标准执行。 |
| 结论与约束 | 形成 `DELIVERY.md`（S1~S5 总则 + 功能表）、`TESTING.md`、`AI_WORK_GUIDE.md` 三份基础文档。**「交付标准只有一份」** 是后续所有状态统计的前提。 |
| 关联 | `DELIVERY.md`、`TESTING.md`、`AI_WORK_GUIDE.md` |

### D-05 四项新增任务（2026-12-09）

| 项 | 内容 |
|---|---|
| 原始指令 | ① 需求单也放开发目录；② 代码结构重排，避免目录膨胀；③ 执行完任务后都要更新到 GitHub；④ 所有指令都要落地到文档，后期 AI 需知道这套思路。 |
| 结论与约束 | 目录重构为 app/core/platform/interfaces/features/ui/docs/tools 八层。④ 是本项目台账制度的起点。**⚠ ③「每次任务完成必须同步」已被 D-38 改为按需、再由 D-71 改为交付即推送，本条只留记录。** |
| 关联 | `AI_WORK_GUIDE.md`、`README.md` |

### D-06 工作方式升级：Plan 先行 + 改动完整性 + 测试自动化（2026-12-09）

| 项 | 内容 |
|---|---|
| 原始指令 | ① 执行任务前先做 plan，再独立评估 plan 的合理性，最后执行；② 修改要完整，改一处必须把所有涉及的地方改好；③ 用户说的每句话都要落地到文件；④ 交付前必须验证；⑤ **开发和测试都要脱离人工**，最终交付给用户只负责体验、给建议，不负责测试。 |
| 结论与约束 | **铁律 9/10/11**。⑤ 确立了「人工确认不是可接受的交付状态」——一切验证必须自动化，用户角色从测试员变为体验官。 |
| 关联 | `AI_WORK_GUIDE.md` 铁律 9~11、`tools/e2e_test.py` |

### D-07 全量改名：lingchong → DeskMate（2026-12-09）

| 项 | 内容 |
|---|---|
| 原始指令 | "执行的修改，需要完整，比如我现在让你将 lingchong 改为仓库同名，你需要将所有涉及的地方全部修改好" |
| 结论与约束 | 命名空间/exe/管道/数据库连接/注册表五类映射全改，35 个 C++ 文件 + CMake + qmldir 清零。**改名完整性靠 `grep -ri` 清零验证，不靠肉眼**；注册表值变更要处理遗留值迁移而非仅改名。 |
| 关联 | `AI_WORK_GUIDE.md` 铁律 10 |

### D-08 测试全面自动化：E2E 黑盒驱动（2026-12-09）

| 项 | 内容 |
|---|---|
| 原始指令 | "我的目的是，开发，测试，都脱离人工……最终交付是给我的，我只是负责体验，给建议，不负责给你测试" |
| 结论与约束 | 单实例管道升级为行命令协议（activate/status/set-clickthrough/snapshot/quit）；`--selftest` 断言 E1~E5 建立；`tools/e2e_test.py` 纯 ctypes 黑盒驱动。**沙箱拦外部进程属于环境限制，必须在文档里如实写，不能伪装成通过。** |
| 关联 | `TESTING.md`、`tools/e2e_test.py` |

### D-09 办公助手定位 + 需求体系 + 研发流程（2026-12-09）

| 项 | 内容 |
|---|---|
| 原始指令 | ① 产品定位改为**办公助手**（链接飞书、配合 WorkBuddy，后期拓展提醒），优先级可到 P0~P1000，需支持外部接口与联网基建；② 输出任务表（需求视角，与交付清单的交付视角区分），文档分开发/测试目录；③ **用户只对需求负责，不对过程负责**：汇报只说需求、交付结果、无法解决的疑问；④ 功能必须解耦；⑥ 开发过程要像专业团队：需求单→评审→开发→自测→测试→提交。 |
| 结论与约束 | 三项拍板：桌面形态 = 办公助手第一种表现形态（可替换）；docs/dev 与 docs/test 二分，根目录只留 README；按「文档重组 → 任务表/需求 → 流程/脚本 → 架构 → 集成层」推进。**边界写死：需求条目只在 `TASKS.md` 维护一次，`DELIVERY.md` 通过 ID 引用。** |
| 关联 | `TASKS.md`、`ROADMAP.md`、`WORKFLOW.md` |

### D-10 流程文档自动产出（2026-12-09）

| 项 | 内容 |
|---|---|
| 原始指令 | 问：执行任务有没有清单？什么时候落地文档、开发、测试、评审？并明确：**工作流、架构等全部都需要文档，不要等我开口才输出**。用户一般不看这些文档，但它们必须存在。 |
| 结论与约束 | **铁律 14**。新增 `PROCESS-CHECKLIST.md`（七阶段责任矩阵 + 何时需要用户出面）。**文档受众是接手的 AI，不是用户**，故 README 只留结论。 |
| 关联 | `PROCESS-CHECKLIST.md`、`WORKFLOW.md` 第 1 章 |

### D-11 授权按计划自主执行（2026-12-09）

| 项 | 内容 |
|---|---|
| 原始指令 | "那就开始执行吧，按照你的计划" |
| 结论与约束 | 授权范围限于「依赖已满足且无需用户配合」的任务；需凭证或在沙箱外执行的环节仍属「需要用户出面」。文档产出不因自主执行而省略。 |
| 关联 | `PROCESS-CHECKLIST.md` 用户出面表 |

### D-12 UI 缺陷修复 + 需求认领透明化（2026-12-09）

| 项 | 内容 |
|---|---|
| 原始指令 | ① 场景文字被遮挡；② 拖拽不跟手；③ 不知道你接下来做的是什么需求，新增需求后要告诉我验收。 |
| 结论与约束 | **铁律 13**。拖拽位移从 QML 移到 C++ 屏幕坐标（QML 局部坐标会随窗口漂移）。**认领即告知 + 交付附验收步骤**成为汇报格式。 |
| 关联 | `AI_WORK_GUIDE.md` 铁律 13/15 |

### D-13 遗留项集中登记（2026-12-09）

| 项 | 内容 |
|---|---|
| 原始指令 | "你把需要我做的遗留内容存起来，晚点我再看，告诉我放在什么目录下。另外你继续执行 P1 或者之后的任务" |
| 结论与约束 | **铁律 16**。新建 `docs/todo/待您处理.md`，**只管「必须用户出面」的事**（技术待办留在 `TASKS.md`），否则两处重复。 |
| 关联 | `docs/todo/待您处理.md` |

### D-14 关联场景必须同步修改（2026-12-09）

| 项 | 内容 |
|---|---|
| 原始指令 | "你执行一个任务，需要把关联场景一起修改了，比如你增加 TODO 这个目录，README 就需要一起更新" |
| 结论与约束 | **铁律 17**。新增/删除/改名必须同步所有引用它的地方（目录树、文档地图、目录归属表、阅读顺序）。**同步不能靠记忆，要有清单**——落成 `check-doc-sync.py`。 |
| 关联 | `check-doc-sync.py`、`PROCESS-CHECKLIST.md` 第 3 章 |

### D-15 规则必须可执行（2026-12-09）

| 项 | 内容 |
|---|---|
| 原始指令 | "你需要保证我提到的内容，全部都落实的，不要记录在文档，但是又不照做。分析下原因，下次不要重复出现了，流程要定死" |
| 结论与约束 | **铁律 18：每条规则必须有执行点（自动检查或物理门禁），没有执行点的规则不算落地。** 落地为 `tools/dev/hooks/pre-commit`，通过 `git config core.hooksPath` 启用。**失败根因是「规则写成了原则，没写成动作」** ——「自检清单是读的，不是跑的」等于没有控制。 |
| 关联 | `tools/dev/hooks/pre-commit`、`AI_WORK_GUIDE.md` 铁律 18 |

### D-16 面向用户的 HTML 文档（2026-12-09）

| 项 | 内容 |
|---|---|
| 原始指令 | "你每个功能是什么作用，在 README 同级目录输出一下……不要用 md 格式，html 格式更友好。另外再输出一个需求路线图，也用 html。这两个文档如果有新增需要实时维护" |
| 结论与约束 | `功能介绍.html` + `需求路线图.html`，**从 `DELIVERY.md`/`TASKS.md`/`ROADMAP.md` 生成，不手写**。「实时维护」的执行点是 `gen-html-docs.py --check` 接进门禁——数据源变了而 HTML 没重生成则拒绝提交。 |
| 关联 | `gen-html-docs.py`、根目录两份 HTML |

### D-17 交互四项缺陷（2026-12-09 提出，12-10 完成）

| 项 | 内容 |
|---|---|
| 原始指令 | ① 左键点一次动一下，再点没反应；② "你说他有情绪和八种动画，我根本看不出来"；③ 勿扰模式选了就再点不到宠物，删掉；④ 陪伴微行为不需要用户选择，默认就该有。 |
| 结论与约束 | 两个问题的共性是**「看起来实现了其实没工作」**：动画用了四元数的 x 分量当俯仰角（从未正确播放过），`companionBehavior` 有 setter、有 UI 但没有读取方（死开关）。**结论：DELIVERY 的 ✅ 不能来自代码审查，涉及视觉的必须运行时可见。** 勿扰模式直接删除而非补解除入口；穿透能力保留给自动化测试。 |
| 关联 | `TESTING.md` E12 |

### D-18 安装包与一条命令可重复打包（2026-12-10）

| 项 | 内容 |
|---|---|
| 原始指令 | "你让这个程序支持安装包……后期运行这个脚本，就可以直接生成安装包" |
| 结论与约束 | Inno Setup 6 + 用户级安装（`{localappdata}`，不需管理员）；卸载保留用户数据。**`[Registry]` 节会进卸载日志并误删用户已有的自启项 → 改由 `[Code]` 写入，卸载前判断值是否仍指向本安装目录。** 打包脚本 `build-installer.ps1`。未做代码签名（SmartScreen 提示未知发布者），登记为已知限制。 |
| 关联 | `installer/DeskMate.iss`、`build-installer.ps1`、`DELIVERY.md` 限制 6 |

### D-19 接入 AI 对话（2026-12-10）

| 项 | 内容 |
|---|---|
| 原始指令 | "飞书连接器……现在做吧，你可以支持对话框，或者其他形式，我们可以直接和DeskMate对话，我们这个桌面宠物后面就直接接入 AI，你自己看一下形式吧，这个需要我来评估，你先给我方案" |
| 结论与约束 | 拍板：侧边对话卡片（不独立开窗）；**功能必须与 WorkBuddy 无关联**，不使用 WorkBuddy 云服务；大模型由用户提供配置，后期可重新配置。技术选型 **OpenAI 兼容接口**（`/v1/chat/completions` + SSE），换模型只改配置。分层：`integration/ILlmClient` + `features/conversation/`，密钥只进凭据管理器。 |
| 关联 | `ILlmClient.h`、`ConversationExtension`、`ChatPanel.qml`、`TESTING.md` E13 |

### D-20 AI 通道改为手动开启 + 交互精简 + 视觉外发（2026-12-10）

> 结论：通道选择只由开关决定，不能"配置完整就用自定义"——否则用户无法表达"配置留着但现在用免费的"
> 完整落地过程见 [D-20 归档](archive/directives/D-20.md)。

关联：`REQ-210`、`TASKS.md` T-210~T-216、`TESTING.md` E14/E15/E16、`check-doc-sync.py [5]`

### D-21 补登：内置免费通道 / 气泡层叠 / 微信式交互（2026-12-10）

| 项 | 内容 |
|---|---|
| 原始指令 | ① 内置免费通道，"默认免费入口，开箱即用"；② （附截图）对话消息气泡层叠覆盖；③ 对话交互参考微信。 |
| 结论与约束 | 本条是**事后补登**，由 D-20 新增的来源列校验反查发现——说明「来源列可写自由文本」等于无法追溯。三项均已交付（Pollinations 免费通道、行高取 `bubble.height`、Flickable 微信式滚动）。 |
| 关联 | `TASKS.md` T-209/T-912/T-913、`TESTING.md` E14 |

### D-22 视觉改造合入：宠物图片化 + 设置页重做（2026-12-10）

| 项 | 内容 |
|---|---|
| 原始指令 | "让其他ai直接提供图片，而不是采用QT自己绘制的方案"；设置页 UI 重做；要求产出**自包含交接书**；"前提是功能不变，只改UI"。 |
| 结论与约束 | 验收第一顺位不是好不好看，而是**契约有没有被破坏**（`objectName` 一改，E11/E15/E16 全挂）。**对方提供的证据本身可能不可信**——本次对方标注为「设置页」的两张截图实际都是桌面照，照抄结论等于零验证。**验收必须自己产出证据。** |
| 关联 | `docs/handoff/T-215-T-216/`、`DELIVERY.md` |

### D-23 消除启动控制台窗口 + UI 二轮重做（2026-12-10）

| 项 | 内容 |
|---|---|
| 原始指令 | ① "为什么每次打开程序的时候，会弹出一个控制台"；② 设置页和聊天页"有标题栏，按钮很丑"；③ "你把UI的调整输出一个文档，我让其他ai做。逻辑的你可以自己做"。 |
| 结论与约束 | 边界确立：**视觉设计外发，窗口机制/逻辑自做**——去标题栏看起来是视觉，实质是交互契约（去掉后拖不动、缩不了）。`WIN32_EXECUTABLE` 的连带风险是 GUI 子系统丢掉 stdout，**必须同步补 `--log` 落盘，否则 E1~E16 静默失效**。判定控制台用「PE 头 Subsystem + `conhost` 子进程」双判据（按 PID 找 `ConsoleWindowClass` 永远找不到，因为控制台属于 conhost）。 |
| 关联 | `CMakeLists.txt`、`check-no-console.py`、`REQ-217` |

### D-24 皮肤合入 + 测试分级（2026-12-10）

| 项 | 内容 |
|---|---|
| 原始指令 | ① 外部 AI 提供新皮肤；② "全套测试流程太长了……我们尽量修改了什么内容，就测什么地方，然后比如我们一天，可以测一次全部功能，不要每次所有功能都测一遍"；③ 边界重申："窗口的优化，我不需要你来做，你只负责做功能"。 |
| 结论与约束 | **测试分级**：快速模式按改动面测，完整模式每天一次。快速模式 21.8s（原 51.9s），但**`-Quick` 跳过三项环境检查，不足以作提交依据**（`WORKFLOW §2.4`）。 |
| 关联 | `WORKFLOW.md §2.4`、`selftest.ps1` |

### D-25 子窗口拖动 / 备用通道默认禁用 / 全量同步（2026-12-10）

| 项 | 内容 |
|---|---|
| 原始指令 | ① "窗体需要支持拖动，这个是必须的，不光是设置窗口还是聊天窗口"；② 默认用免费模型，"设置页面的备用按钮应该是禁用状态"；③ 大小切换和皮肤切换不需要重复测试；④ "所有修改，文档啊，用例啊，github啊，md文件啊，都需要同步更新"；⑤ "所有疑问你放文档里就行"。 |
| 结论与约束 | 拖动按**全局光标**算位移（与 `PetEngine` 同算法），带 3px 抖动阈值与屏幕边界约束；两个窗口拖动热区从标题文字扩到整块页头。`ScrollView` 的 Flickable 会偷走拖动事件，需 `preventStealing: true`。 |
| 关联 | `platform/WindowDragHelper.*`、`TESTING.md` E18 |

### D-26 AI 接手总纲（2026-12-10）

| 项 | 内容 |
|---|---|
| 原始指令 | "这个页面的上下文太长了，我打算将这个任务交给其他ai去做，你整理一个文档，其他ai可以通过这个文档了解完整项目内容和规则……最重要的是，让其他ai严格按照我们这套标准走，不要自己创造乱七八糟的东西" |
| 结论与约束 | `docs/handoff/AI-接手总纲.md`（10 章 + 3 附录）。**「单文档可接手」成为可验证目标**，由 `check-doc-sync.py` 守。 |
| 后续变更 | **总纲已于 2026-12-15（T-300）删除，内容并入 `AI_WORK_GUIDE.md`**。原因：它是 GUIDE 的**摘录副本**（自述"完整铁律在 AI 工作指南，这里只是最容易被违反的部分"），两处维护同一批数字是 D-45 记录过的老毛病。六个数字（任务数/C++ 文件数/QML 数/Markdown 份数/交付条目/版本号）改由 GUIDE「当前状态」表承载，`check-doc-facts.py` 的判据一条未改、只换指向。**「单文档可接手」因此才真正成立**——原先要发两份。 |
| 关联 | `AI-接手总纲.md`（已删）、`AI_WORK_GUIDE.md` |

### D-27 交接 + 文档事实漂移修正（2026-12-11）

| 项 | 内容 |
|---|---|
| 原始指令 | "请接手当前任务，严格沿用前序执行流程和既有方案……若文档信息不足或存在冲突，请明确指出"。用户拍板：先修文档漂移。 |
| 结论与约束 | 5 处漂移修正；新增 `check-doc-facts.py` 校验文档数字与代码实况一致。**负向验证**：故意改错数字 → 脚本精确报错并 exit 1。**「文档里的数字必须可校验」自此成为门禁项。** |
| 关联 | `check-doc-facts.py` |

### D-28 流程执行核查（2026-12-11）

| 项 | 内容 |
|---|---|
| 原始指令 | 「你确认下本次你处理的流程，是否按照我们文档内严格执行的。如果没按照文档执行，你需要严格按照文档执行」 |
| 结论与约束 | **结论：未严格执行。** 阶段 3（分支）违规、阶段 6（e2e）未执行且未说明、Debug 双配置未重建。**结构性原因：`WORKFLOW` 写了"不得跳过"，但物理上没有任何东西阻止。** |
| 关联 | `WORKFLOW.md` |

### D-29 流程门禁加固（2026-12-11）

| 项 | 内容 |
|---|---|
| 原始指令 | 「我制定规则，你不一定完全按照我说的做，所以之前的 AI 添加了流程的门禁，你看下你是不是每次都按照门禁执行，如果不是，就完善门禁功能，做到强限制」 |
| 结论与约束 | 实测出三个缺口：**① 校验对象错**——脚本读磁盘工作区，而 commit 写的是 index，造成完全静默的绕过通道；**② 不查分支**；**③ 不查自测**。修法：新增 `check-gate.py`（branch / staged-docs / selftest 三项），用 `git checkout-index -a --prefix=<tmp>/` 导出 index 后校验；自测完整模式通过写 `.selftest-passed` 标记。**分支约束必须独立为 `commit-msg` 钩子**——pre-commit 运行时本次提交信息尚未生成，判不出来。 |
| 关联 | `tools/dev/check-gate.py`、`hooks/pre-commit`、`hooks/commit-msg` |

### D-30 飞书连接器与工时查询（2026-12-11）

| 项 | 内容 |
|---|---|
| 原始指令 | "我们需要在DeskMate上面可以自定义访问飞书内容，比如我需要查询工时等" |
| 结论与约束 | **⚠ 已被 D-32 推翻：不做工时功能，只做连接能力。** 仍然有效的事实：飞书没有 C++ SDK，长连接是未公开的 protobuf 私有帧，只能自建 HTTP 客户端。 |
| 关联 | — |

### D-31 权限信息核实（2026-12-11）

| 项 | 内容 |
|---|---|
| 原始指令 | 转述飞书权限说明：工时统计只需 `attendance:task:readonly` + `offline_access`，后台已开通 221 个权限码，"不需要重复申请了"。 |
| 结论与约束 | **⚠ 主线随 D-30 一并推翻**（不做工时算法）。保留有效结论：权限清单以用户后台实况为准，不以文档推测为准。 |
| 关联 | — |

### D-32 方向纠偏：要「连接能力」，不要「工时功能」（2026-12-11）

| 项 | 内容 |
|---|---|
| 原始指令 | "我不是让你算工时，我是需要你支持连接飞书，我直接通过DeskMate连接上飞书后，我让他来查看工时，工时什么规则你不要关……工时规则你也不需要保留" |
| 结论与约束 | **产品职责边界：把数据取回来、说清取到了什么、查不到时说清为什么。算成什么样由用户在对话里当场交代。** 产品一旦替用户假设规则，就会给出「看起来很确定但其实错的数字」——比查不到更糟。**用户举例 ≠ 产品需求。** |
| 关联 | `ConversationExtension` 系统提示词 |

### D-33 独立程序：授权必须自己完成（2026-12-11）

| 项 | 内容 |
|---|---|
| 原始指令 | "我这个DeskMate和 workdbuddy 本身没有任何关联，他是一个独立的程序……我们这个程序不光运行在我电脑上，其他人也可以使用，所以我们只需要提供一个飞书连接授权通道就行……员工号这些也不需要……授权需要它自己做" |
| 结论与约束 | **⚠ 推翻 D-32 的「借 lark-cli」方案**——别人的电脑上没有这个 CLI。判据：**「别人的电脑上有没有这个东西？」答案是"我碰巧装了"就不能作产品依赖。开发机环境 ≠ 用户环境。** 改为自建 OAuth：固定回调端口、state 随机、错误说清原因。 |
| 关联 | `FeishuOAuthBackend.*`、`features/feishu/` |

### D-34 只留两条通道 + 配置一次生效（2026-12-11）

| 项 | 内容 |
|---|---|
| 原始指令 | "备用通道去掉吧，只保留一个自定义通道和免费通道，另外 token 等数据，不要保留在代码里，我可以手动去传。设置页面的所有配置，需要支持修改一次，一直生效，除非手动切换" |
| 结论与约束 | 删备用通道（减少一条计费暗路）；token 一律不落代码、只进凭据管理器；配置持久化后默认沿用，只有手动切换才变。 |
| 关联 | `TESTING.md` E16 |

### D-35 验证必须驱动真实程序（2026-12-11）

| 项 | 内容 |
|---|---|
| 原始指令 | （承接 D-33 的批评）"你先做还是没有验证功能就直接提交了，这是大忌"。 |
| 结论与约束 | **自测通过 ≠ 真能用。** 凡涉及外部服务 / 持久化 / 跨进程的功能，交付前必须有一步"启动真实程序 → 走真实链路 → 看真实返回"。落成 `verify_persist.py`（存→杀进程→重启→读回）与 `verify_feishu_chain.py`（13 环逐项断言）。**顺带查出的产品缺口：原先只能覆盖不能清空 App 凭证，用户换应用时旧 ID 永远留在凭据管理器里。** 另外两条自省：断言前先看真实返回，别照记忆写参数名；脚本声称的清理动作必须真写代码。 |
| 关联 | `tools/test/verify_persist.py`、`verify_feishu_chain.py` |

### D-36 六条收敛（2026-12-11）

| 项 | 内容 |
|---|---|
| 原始指令 | ① 大小切换砍掉，只要最小尺寸再小一点；② 拖入密钥砍掉，只手动输入；③ "这个宠物一定不能超过屏幕范围"；④ 对话框要支持图片（收发都要）；⑤ 任务执行变慢，清理冗余历史数据；⑥ 提交前要保证任务准确，不要来回改。 |
| 结论与约束 | 尺寸固定 110px 单档；宠物位置受屏幕边界约束；对话支持 base64 内联图片；校验前置。**⑥ 是「提交前先自证准确」的再次重申，与 D-03/D-06 同源。** |
| 关联 | `TESTING.md` E16、`ChatPanel.qml` |

### D-37 两个「看着成功、实际不通」（2026-12-12）

| 项 | 内容 |
|---|---|
| 原始指令 | （附截图）① 聊天气泡提示模型超时，"有时候正常他还是会报错"；要在设置页直观知道是否连接成功，下次打开软件还是保持连接。② 设置页提示飞书连接成功，但对话时提示不支持飞书，"你可以在聊天本身试一下"。 |
| 结论与约束 | **「程序说连上了」和「真的能用」是两件事**；设置页必须显示可复核的连通性状态，而不是只显示"已配置"。**判定必须在真实使用路径上做**——设置页的绿灯不算，要让对话本身去请求一次。 |
| 关联 | `SettingsPanel.qml` 连通性区块 |

### D-38 推送 GitHub 改为按需（2026-12-12）

| 项 | 内容 |
|---|---|
| 原始指令 | "代码推送到 github，这个以后根据我指令进行，不需要每次都提交到 github。原因是：你提交然后修改然后提交，反复了好多次，很占时间" |
| 结论与约束 | **⚠ 已被 D-71 取代（改为交付即自动推送）。** 仍然有效：推送必须走 `sync-github.ps1`，禁止裸 `github_sync.py` 绕过门禁；脚本内同步前强制跑门禁不变——按需推送不等于放松质量。 |
| 关联 | `sync-github.ps1` |

### D-39 文档精炼：一类信息只留一个事实源（2026-12-12）

| 项 | 内容 |
|---|---|
| 原始指令 | "你把仓库内容优化下，在文档还有 md 文件等逻辑不改变的情况下，精炼下，现在内容有点混杂" |
| 结论与约束 | "混杂"的实质不是字太多，而是**同一信息多副本且副本已互相矛盾**（阅读顺序 3 份、七阶段 4 份、文档地图 4 份）。解法：为每类信息指定唯一事实源，其余只留一句指针；**断言表不修而删**（漂移的根源是有第二份表）。校验器改为「写了就必须对，不写不罚」——目的是发现不一致，不是制造维护负担。 |
| 关联 | `AI_WORK_GUIDE.md`、`WORKFLOW.md`、`TESTING.md` |

### D-40 自测看门狗起点错了（2026-12-12）

| 项 | 内容 |
|---|---|
| 原始指令 | （自查发现）看门狗报出的原因与真实原因无关。 |
| 结论与约束 | **判据正确但测量起点写错，报出的原因就和真实原因无关。** 看门狗职责是「退出卡住」，就必须从"发出退出请求"起算，而不是从"程序启动"起算。**凡带超时的兜底，都要问「它在等什么、从哪一刻开始等」。** |
| 关联 | `selftest.ps1` |

### D-41 复核 D-39：精炼时确实丢了 4 条（2026-12-13）

| 项 | 内容 |
|---|---|
| 原始指令 | "你检查一下，你的修改是否正确，有用的关键信息应该没丢失吧。" |
| 结论与约束 | **确实丢了 4 条操作约束**，已补回：① 同步后可能留 `MM` 状态，核对远端用 `git hash-object` 比对 blob，**禁止 `reset --hard`**；② 沙箱对启动方式有区别（Bash 直跑 exe 被拦，`Start-Process`/`Start-Job` 同样被拦）；③ 令牌路径 `%USERPROFILE%\.workbuddy\spiritpet-gh-token`；④ 子进程封装错误判据 `stdout 空 && stderr 空 && exitCode != 0` → 报"环境禁止启动子进程"，不误报成版本不匹配。**方法固化：每次精炼后用「实体比对」审一遍（抽取标识符/数字，看全仓是否仍有），不靠印象，也不等用户来问。** |
| 关联 | `AI_WORK_GUIDE.md` 第 6、7 章 |

### D-42 飞书考勤报 99992402 + token 不落盘（2026-12-13）

| 项 | 内容 |
|---|---|
| 原始指令 | （报障）飞书考勤查询返回 99992402。 |
| 结论与约束 | 四个根因：`employee_type` 用了非法值、`user_ids` 塞了 open_id、身份选错、**超长 token 写不进凭据管理器**。判据固化：**判断凭据是否真的持久化，唯一可靠办法是重启后再读一次**，不是看当次会话的表象。**凡是返回 bool 的写入操作都不该静默丢弃返回值。** |
| 关联 | `FeishuOAuthBackend.*` |

### D-43 配过就自动连（2026-12-13）

| 项 | 内容 |
|---|---|
| 原始指令 | "不要每次都要用户说一句"（配过就应自动连）。 |
| 结论与约束 | **判据要问「它在什么状态下为真」，不是「它看起来像不像那个意思」**——`isConfigured()` 名字像"配好了没有"，实际对内置免费通道恒真，于是保护为零。**名字对、语义错，比写错名字更难发现。** 用户说"别让我每次都说"不是要加开关，要查的是**这条链路在启动时到底有没有被触发**。 |
| 关联 | `ConversationExtension`、`FeishuExtension` |

### D-44 制定 UI 设计规范（2026-12-13）

| 项 | 内容 |
|---|---|
| 原始指令 | 要求制定 UI 设计规范，UI 不再逐次凭感觉改。 |
| 结论与约束 | 三项拍板：风格 = **软贴纸**（1.5px 描边、同色系深 2~3 档而非黑色、2px 硬投影）；宠物素材只在面板内加，本体与 sprite 不动；**先做一页样板验收再铺开**。规范必须写成可检查项，否则三个月后必然又散。 |
| 关联 | `UI-DESIGN-SPEC.md` |

### D-45 文档必须被主手册引入 + 规则是否都是门禁（2026-12-13）

| 项 | 内容 |
|---|---|
| 原始指令 | ① 每次新增功能都会加对应测试脚本吧？UI 样式调整按需；② 增加 md 文件需要给相关手册增加引入，"你可以确认下已有的规则，是否都是门禁"；③ 编辑器是否支持发图、回复能否含图、消息列表是否支持链接。 |
| 结论与约束 | 查出两个真缺口：**① `check-doc-sync [3]` 只做单向校验**（文档地图写的目标在不在），反向不查——`UI-DESIGN-SPEC.md` 自己就是漏网的那个；**② 铁律 17 承诺「PROCESS-CHECKLIST 第四章文档地图」，但该章实际不存在**，且 README 又说"完整文档地图只有一份"，两处矛盾。判据确立：**改坏了会不会有人发现**——颜色/圆角靠截图，视觉里夹交互契约的必须加断言。 |
| 关联 | `check-doc-sync.py [3][7]` |

### D-46 UI 规范做成硬门禁（2026-12-13）

| 项 | 内容 |
|---|---|
| 原始指令 | ① "要不要做 `check-ui-spec.py`……这个需要做，**以后这种门禁不需要我来说，对于我说的规则，你自动做了就行**"；② 设置页文字注释太多，hover 应能显示说明；③ "就要做成硬性限制，不需要给我们开发中太多自定义的空间"。 |
| 结论与约束 | **行为准则，不是一次性任务**：接到任何新规则，第一反应必须是「它能被什么脚本判定」。**把「合法例外」全部消灭而不是列白名单**——例外清单会腐化（今天 4 处，三个月后 15 处且没人记得为什么）。R1 因此可零例外硬判，代价是令牌表多 5 行。`check-ui-spec.py` 四项 R1~R8 判据写清"什么算违规"。**审门禁时要问的不是「有没有这一项」，而是「这一项在什么情况下会 FAIL」。** |
| 关联 | `check-ui-spec.py`、`UI-DESIGN-SPEC.md` |

### D-47 门禁齐全，但没有一项验证「脚本自己能不能跑」（2026-12-13）

| 项 | 内容 |
|---|---|
| 原始指令 | （事故）改了脚本却推不上去。 |
| 结论与约束 | **「提交通过」和「能交付出去」之间隔着一个「脚本自己会不会跑」。** 12 项门禁全绿时最不会怀疑工具链本身。判据：**判断一条规则是否该做成门禁，不看它重不重要，看它能不能被机械判定**——语法错误可被解析器百分百判定，没有理由靠人工发现。 |
| 关联 | `sync-github.ps1`、`check-gate.py` |

### D-48 未知参数被静默忽略（2026-12-13）

| 项 | 内容 |
|---|---|
| 原始指令 | （事故二）差一点对着远端推了一次不该推的。 |
| 结论与约束 | **判据要看「错误信号有没有出现」，不是「流程有没有跑完」。** 第一轮"验证"看到门禁正常输出就认定修好——那恰恰是缺陷仍在时的表现（参数被忽略→照常执行）。**「静默忽略」比「报错」危险得多**：报错会打断，静默忽略让人带着错误信念继续操作。 |
| 关联 | `tools/dev/` 脚本参数守卫 |

### D-49 「推送成功」被标成失败（2026-12-13）

| 项 | 内容 |
|---|---|
| 原始指令 | （如实记录，不下结论） |
| 结论与约束 | 三次推送远端**都真的收到了**，但调用方标 failed。排除五个假设（退出码、stderr、长流程、真实脚本、`if` 作末句）均不成立，**未能证明根因**，问题更可能在调用侧的完成状态判定。落地改动：末尾加显式 `exit 0`——**"成功"不该是"没有报错"的副产品，应该被显式说出来**。**通用判据：远端是否真的收到，唯一可靠判据是查 GitHub API，不是看本地输出。** |
| 关联 | `sync-github.ps1` |

### D-50 把判据下沉到脚本（2026-12-13）

| 项 | 内容 |
|---|---|
| 原始指令 | "频繁的 ai 交互太消耗 token 了，你把能直接脚本化的东西，都脚本化吧……这个诉求也需要门禁，你可以写一个手册，手册里面包含所有已知的脚本工具，可以用的直接去用，但是需要注意，避免频繁查询手册" |
| 结论与约束 | 新增 `SCRIPTS.md`（已知工具清单 + 决策树），判据下沉到脚本。三条通用结论：**① 静默忽略的成本不在修复，在误导排查方向；② 同一缺陷形状重复三次就该改结构，不该再改那一处；③ 用户提的规则要当场变成门禁。** |
| 关联 | `SCRIPTS.md` |

### D-51 agent 化的可行性（2026-12-13，只讨论未实施）

| 项 | 内容 |
|---|---|
| 原始指令 | "如果 agent 化，是否有现成的第三方库可以直接用……比如 agent 可以直接操作本地文件，这种又是怎么做到的" |
| 结论与约束 | 结论：可用库只覆盖「模型调度」一层，**真正的难点在设计而非库**（文件操作的边界与回滚、指令与数据的分离、失败可回溯）。本项目不接第三方 agent 框架。 |
| 关联 | — |

### D-52 规则全部做成强门禁 + 文档分层（2026-12-14）

| 项 | 内容 |
|---|---|
| 原始指令 | "规则流程需要做成门禁，进行强限制……目的是我们将任务交给其他AI接着去做，也可以按照同样的规则执行。**优化后，我们原本的规则逻辑不允许改变**。我们只是需要进行强门禁" |
| 结论与约束 | **文档分层**：人读只有 `README.md` / `功能介绍.html` / `需求路线图.html` / `待您处理.md`，其余都是给 AI 读的，要求无歧义。**最核心判据：判断一条规则该不该做成门禁，不看它重不重要，看它能不能被机械判定。** 正面：铁律 4/5/6 原标"靠自觉"，复核后发现 100% 可静态判定；反面：铁律 9/13/15 留在靠自觉，**不是不重要，而是判据在对话里不在仓库里**（用"存在 PLAN 文件"去判会退化成交空文件）。新增门禁：注册表只写 HKCU、空 catch 即 FAIL、QML 零宿主 API、断言编号连续性、需求单五要素、规模数字全覆盖、表格结构完整性。 |
| 关联 | `check-invariants.py`、`check-doc-sync.py [1][9]`、`check-doc-facts.py [1b][2b]` |

### D-53 入口文档上移到仓库根目录（2026-12-14）

| 项 | 内容 |
|---|---|
| 原始指令 | "你把 ai 读取的入口文档从 docs 内去掉，放在 `F:/桌面宠物` 目录下……**只需要发送这个文件**，ai 按这个文件内容去读取，就可以了解我们整个项目逻辑" |
| 结论与约束 | `AI_WORK_GUIDE.md` 移到根目录。**「只发一个文件就能接手」是可机械验证的**：位置唯一 + README 可达 + 六项内容齐 + 阅读顺序跳转全通。**教训：文档的自述不能当判据**（`AI-接手总纲` 自称"第一份文档"，而用户定的是另一份）。**移动文件不是 `git mv` 就完了**，真正的工作是改所有相对链接和引用处。 |
| 关联 | `AI_WORK_GUIDE.md`、`check-doc-sync.py [10]` |

### D-54 入口文档终审（2026-12-14）

| 项 | 内容 |
|---|---|
| 原始指令 | "请最后审查并确认：如果将 `AI_WORK_GUIDE.md` 作为唯一入口文档交给其他 AI，对方是否能依据它明确阅读顺序、识别并阅读所有关键文档，并准确理解规则与协作流程" |
| 结论与约束 | **够用，但只在修掉 4 处缺陷之后成立**：`branch.ps1` 命令照抄即报错、表里承诺的「用户边界」整节不存在、两处写死的项数已失实、两条提交硬门禁完全没写。**「读起来很全」和「照着做能成」是两件事**——4 处缺陷里 3 处通读完全看不出。**文档里每一句「用某命令做某事」都是一个可执行断言，应被真的执行一次。** |
| 关联 | `AI_WORK_GUIDE.md` |

### D-55 「全绿却标 failed」的根因（2026-12-14）

| 项 | 内容 |
|---|---|
| 原始指令 | "你把这个问题排查并解决了吧"（指推送全成功但任务被标 failed，连发三次）。 |
| 结论与约束 | 根因是**环境判定**：本机对"后台任务进程树里出现过 GUI 子系统进程"判 failed，与脚本退出码无关。**「标红」和「真的坏」是两件事**；定位这类问题必须做单变量对照，不能靠读代码猜（先前 4 个假设都"讲得通"，实验一测全不成立）。 |
| 关联 | — |

### D-56 撤掉能力宿主，改用词表匹配（2026-12-14）

| 项 | 内容 |
|---|---|
| 原始指令 | "不行，这个功能去掉吧，这个太危险了，**我根本没办法控制这些**……主要思路还是走正则与关键词……这个思路" |
| 结论与约束 | **⚠ 推翻能力宿主方案（T-273/T-274）：让模型现场组合能力、包括执行命令。** 推翻判据是「不可控」，不是不好用。**能做出来 ≠ 应该让它自己决定做什么。** 改为「词表匹配 + 不确定就问」。 |
| 关联 | `ConversationExtension` |

### D-57 六项界面与功能调整（2026-12-14）

| 项 | 内容 |
|---|---|
| 原始指令 | "已有的功能很多也可以删掉了，比如外观设置……只支持灰色的就行。行为上面，只需要支持开机自启和任务完成系统通知……飞书接入放在功能手册里面……猫咪大小可以再小1/3……相关场景文档 Readme、docs，功能 html 都可以更新一下" |
| 结论与约束 | 删外观设置与多皮肤（只留灰）；行为只留开机自启 + 任务完成通知；**配置不揉在一个页面**——飞书配置归功能手册。 |
| 关联 | `FeatureManual.qml`、`REQ-277` |

### D-58 确立「功能手册」为能力的第一可见面（2026-12-14）

| 项 | 内容 |
|---|---|
| 原始指令 | "支持查询什么你可以在右键菜单中增加一个查看功能的入口，比如一个表格形式……但是这个表格需要进行分类……这个表格有点像用户手册，然后用户手册有支持配置，不要全部都揉在一起" |
| 结论与约束 | 功能手册 = 能力清单（分类表格）+ 该能力的配置入口，两者在同一处但不混排。右键菜单承担入口。 |
| 关联 | `FeatureManual.qml`、`T-279` |

### D-59 网络查询：先做关键几类（2026-12-14）

| 项 | 内容 |
|---|---|
| 原始指令 | "Q2 做"（要做网络查询） |
| 结论与约束 | 只做关键几类查询，**不做全网搜索**。范围写进功能手册，避免用户误以为能搜任意内容。 |
| 关联 | `ROADMAP.md` 候选需求 |

### D-60 提醒要能推动事情被处理（2026-12-14）

| 项 | 内容 |
|---|---|
| 原始指令 | 「这种代办提醒的UI很难看，有没有其他什么交互。」（附截图：Windows 传统气泡通知） |
| 结论与约束 | **「难看」不只是配色问题，而是「只读提示」这个形态本身没有价值**：看完只能点"知道了"，用户还得自己去找那条待办删掉。**提醒的意义是推动一件事被处理；只提供"我知道了"的提醒只是打扰。** 改为可当场处理的交互。 |
| 关联 | `T-280`、`TESTING.md` E26 |

### D-61 弹窗一律独立成窗（2026-12-14）

| 项 | 内容 |
|---|---|
| 原始指令 | 「右键菜单没办法一个页面展示完全，弹出菜单时把宠物遮挡了，以后这种弹窗能不能做成独立窗口啊……不要遮挡或者公用一个区域」 |
| 结论与约束 | **弹窗与主体不共用区域**，独立成窗——同窗方案第二次被否，不再尝试。 |
| 关联 | `T-280` |

### D-62 弹窗显隐只有一个真相（2026-12-14）

| 项 | 内容 |
|---|---|
| 原始指令 | 「第一个，是我软件一打开，右键菜单就弹出来了，这个不行，需要我点击才弹出，另外一个是菜单不要常驻，比如我点击其他地方你就消失就好」 |
| 结论与约束 | **显隐状态只有一个真相源**，不能两处各自维护；「点别处」按**坐标**判定而非焦点事件。 |
| 关联 | `T-282`、`TESTING.md` E28 |

### D-63 候选需求必须进路线图（2026-12-14）

| 项 | 内容 |
|---|---|
| 原始指令 | 「你先把需求存起来……比如需求线路图，里面可以包括这些需求」 |
| 结论与约束 | **候选需求是路线图的一等公民**，不是附件。用户要评估优先级，需要能一眼扫完、能勾选的地方；让他翻 Markdown 等于把成本转嫁给他。**明细只存一份**（`ROADMAP.md` 第六节），其他地方只引用条数。 |
| 关联 | `ROADMAP.md` 第六节、`check-doc-facts.py` 池条数校验 |

### D-64 远端同步必须携带真实历史（2026-12-15）

| 项 | 内容 |
|---|---|
| 原始指令 | 「我本地为什么有这么多分支啊，我刚才说一起提交到Github上面呀」；追问后拍板：① 分支全删只留 `main`；② GitHub 推**真实 git 历史**。 |
| 结论与约束 | 放弃 Git Data API 直传（它产生"影子历史"，每次都要对账）；改用真实 `git push`。**历史里的密钥要改历史，不是"下次小心"。** |
| 关联 | `sync-github.ps1` |

### D-65 形态改为常驻主窗 + 托盘（2026-12-15）

| 项 | 内容 |
|---|---|
| 原始指令 | 「我们需要进行一个大改版，我们不要宠物形态了，我们就做成类似workbuddy的这种，在托盘里面可以，任务列表也可以，需要一个主界面，然后自定义模型，以及聊天功能都要，功能列表也需要，功能一样，只是集成在一个窗口内了……所有场景代码啊，github啊，都用这个名字」 |
| 结论与约束 | **这不是换皮，是换形态**：宠物形态整体删除（`PetEngine`/`PetView`/`PetModel`/sprite 素材/8 条宠物专属断言）。可复用的比想象中多（状态机、对话、飞书、提醒、待办全留）。**分流期必须并存，不能一把替换。** 托盘不用 `QSystemTrayIcon`（需额外依赖与图标资源），自绘更可控。 |
| 关联 | `T-285`~`T-288`、`AppShell` |

### D-66 改名要区分新名字与迁移锚点（2026-12-15，T-287）

| 项 | 内容 |
|---|---|
| 原始指令 | 「灵宠这个名字也不要了，起名，DeskMate」 |
| 结论与约束 | **改名 ≠ 全局替换。** 教训：**改名遗留在非代码文件里**（文档、iss、rc）；**QML 硬编码宿主会让数据全对、界面全空**；三个布局故障只有真图能发现。**⚠ 后续由用户推翻「四处迁移锚点」——本项目没有老用户，锚点全部删除**（见 D-68）。 |
| 关联 | `T-287` |

### D-67 只搬能力，不搬窗口知识（2026-12-15，T-288 步骤 1）

| 项 | 内容 |
|---|---|
| 原始指令 | 「T-288 删宠物，需要保证所有文档都是最新的，把无用的东西都删掉……但是我们流程不能变，门禁不能变。不确定的内容需要与我讨论，不要擅自都决定了」 |
| 结论与约束 | 三项拍板：8 条宠物专属断言 → **接受减少，但要有替代覆盖**；`PetEngine` → 业务能力迁 `AppShell`、删 Engine；删除范围全选。**判据必须能失败**——两次写出假判据（与 D-65 同类）的根因是"断言在它要保护的状态下恒真"。 |
| 关联 | `T-288`、`TESTING.md` |

### D-68 删功能时命令通道的兜底会藏住假阳性（2026-12-15）

| 项 | 内容 |
|---|---|
| 原始指令 | 拍板：外壳断言扩到覆盖原有业务能力（窗口置顶/隐藏、托盘往返、提醒往返、待办往返、页面切换、截图核验），总数从 28 降到 20 左右。 |
| 结论与约束 | 四条硬结论：**① 未知命令的兜底会把「已删」变成「成功」；② 删功能必须同时加负向断言；③ 断言行不含编号/不含 PASS = 假 FAIL；④ 无差别赋值 = 无限合法输入。** 断言 28→20 的取舍必须能说清"为什么可以少"。 |
| 关联 | `TESTING.md` E1~E20、`--selftest` |

### D-69 规则必须有默认触发点（2026-12-15）

| 项 | 内容 |
|---|---|
| 原始指令 | 「你是不流程忘记了，推送Github需要我来命令，然后合并完成后删除开发分支，检查下为什么你忘记流程了，避免下次再出现同样问题」 |
| 结论与约束 | **规则必须有默认触发点，否则等于没有规则。** 违反的是推送与分支删除两条——两条都依赖"我记得"。处置：把「该不该推」变成必须回答的问题（`-NoPush` 必须配 `-NoPushReason`）；给分支删除加默认触发点。 |
| 关联 | `branch.ps1`、`sync-github.ps1` |

### D-70 删除功能要删两条接线（2026-12-15，T-289）

| 项 | 内容 |
|---|---|
| 原始指令 | 按 P0→P1→P2→P3 清理 T-288 遗留项。 |
| 结论与约束 | 查出真缺陷：命令通道 `quit` 回 `ok=true` 却不退出进程——`AppCore::quitRequested` 与 `AppShell::quitRequested` 同名不同义，T-288 删宠物时那条 `connect` 被当成重复一起删了。**教训：删带信号的类要按 `类名::信号名` 精确检索，不能只搜信号名；「功能删干净」不只是删文件，还要删干净它的接线——少一行 connect 编译器不会提醒，静默失效的接线只有行为测试能抓到。** 另：删目录时看 `git status` 会漏掉未跟踪文件，要另外 `find` 一遍。 |
| 关联 | `app/main.cpp` |

### D-71 推送纳入流程门禁：交付即推送（2026-12-15）

> 结论：交付即推送：branch.ps1 合并成功后自动调 sync-github.ps1
> 完整落地过程见 [D-71 归档](archive/directives/D-71.md)。

关联：`branch.ps1`、`sync-github.ps1`、`find-proxy.py`、`SCRIPTS.md`

### D-72 交付物口径：`build-ninja` 最新即可（2026-12-15）

| 项 | 内容 |
|---|---|
| 原始指令 | 「另外，不用每次打安装包啊，只需要每次将 F:/桌面宠物/build-ninja 产物变成最新的就行。」 |
| 结论与约束 | DoD 新增一条：**`build-ninja\bin\` 是最新的**（构建过、可运行即可）。安装包改为仅发版 / 用户明确要求时才打。**真正要守的风险不是"没打包"，而是"代码改了但 exe 还是旧的"**——用户点开看到上一版却以为改动没生效，这个风险跑一次 `build.ps1` 就消除。**不做成门禁**：这是否定式规则，硬拦会产生"这次该发版却被拦"的假阳性，而假阳性比漏报更消耗信任。 |
| 关联 | `WORKFLOW.md §5.1`、`build.ps1` |

### D-73 文档精简：只留「与后续迭代相关的」，过程只留结论（2026-12-15）

> 结论：三档处理原则（按信息性质，不按文件长度）：① 门禁 / 流程约束 / 排查得出的长期技术结论 → 一条不改，反而要补全执行点（"具体"不是"冗长"）；② 过程性内容（谁先猜了什么、试了几次、错在哪）→ 只留「关键节点 + 结果 + 一句硬约…
> 完整落地过程见 [D-73 归档](archive/directives/D-73.md)。

关联：`T-299`；三份台账与 `ROADMAP §4.1`

### D-74 入口文档收敛为一份：删总纲，判据迁入指南（2026-12-15）

> 结论：① 删 docs/handoff/AI-接手总纲.md，但门禁判据不下线——六个数字（任务数 / C++ 文件数 / QML 数 / Markdown 份数 / 交付条目 / 版本号）改由 AI_WORK_GUIDE.md 的「当前状态」表…
> 完整落地过程见 [D-74 归档](archive/directives/D-74.md)。

关联：`T-300`；`AI_WORK_GUIDE.md`、`check-doc-facts.py`、`check-doc-sync.py`、`README.md`、`ROADMAP`（REQ-225 状态）、`PROCESS-CHECKLIST`、`DIRECTIVES` D-26（补后续变更行）

### D-75 换形态后的流程与门禁体检：查「假保护」而非查「绿不绿」（2026-12-15）

> 结论：体检的判据不是"门禁全绿"，而是"每条判据是否还在守一个真实存在的对象"
> 完整落地过程见 [D-75 归档](archive/directives/D-75.md)。

关联：`T-915`（截图探针死代码）、`T-300`（文档收敛）

### D-76 图标走字体、不走 SVG/PNG；`IconGlyph` 是唯一渲染入口（2026-12-15，T-917）

> 结论：图标一律用图标字体 DeskMate Icons（ui/assets/fonts/deskmate-icons.ttf），唯一渲染入口是 ui/qml/IconGlyph.qml，码点表见 [docs/dev/ICONS.md](dev/I…
> 完整落地过程见 [D-76 归档](archive/directives/D-76.md)。

关联：`T-917`（本任务）、`T-915`（同批发现的死代码）、`docs/dev/ICONS.md`（码点表与待处理）

### D-77 意图识别不做统一路由中枢，走「单一事实源词表 + 长尾交模型」（2026-12-16，T-929）

> 结论：不上「统一意图路由中枢」，改做两件事：<br>A. 词表收敛为单一事实源：一张 IntentRule 表描述「能力 + 触发词 + 需要哪些槽 + 槽怎么填」，待办 / 飞书能力 / 状态查询三处都从这张表读
> 完整落地过程见 [D-77 归档](archive/directives/D-77.md)。

关联：`T-929`（本决策主体）、`T-927`、`T-928`（同批查出的两个"给错答案"缺陷）、`T-925`（同源正则漂移的实证）、`T-275`（词表准入标准）、D-32 / D-56

### D-78 架构整改开工：三项拍板 + 架构先行（2026-12-16）

> 结论：① 通知链路接通（T-934）：待办完成 / WorkBuddy 任务完成 → CapabilityBus::notify() → notificationPosted → 外壳订阅 → 抑制规则 → 系统通知
> 完整落地过程见 [D-78 归档](archive/directives/D-78.md)。

关联：T-934（通知）、T-935（死 QML+QML 增量）、T-936（门禁补强）、T-937（结构拆分）、D-57 / D-71 / D-44

### D-79 七项决策拍板：CI/留痕、T-207、发图、飞书日期、意图收表（2026-12-16）

> 结论：① T-939 CI + 留痕（T-944）：GitHub Actions 只跑 Python 静态门禁（check-deps / doc-sync / doc-facts / ui-spec / file-names），无需 Qt、用内置…
> 完整落地过程见 [D-79 归档](archive/directives/D-79.md)。

关联：T-941（发图）、T-942（意图收表）、T-943（飞书日期）、T-944（CI+留痕）、T-946（查任务候选）、T-207/T-253/T-927/T-928/T-929/T-932、D-77 / D-78

### D-80 欠账总攻：一并完成状态总表全部未完成项（2026-12-16）

> 结论：① 结构基建（T-947）：按层拆静态库（链接级强制依赖方向，P1-3）；待办适配抽 app/TodoAdapter、main.cpp 收敛 ≤150 行（P1-1 收尾）；纯 C++ 侧 pet 前缀清理（PET_SOURCES/petA…
> 完整落地过程见 [D-80 归档](archive/directives/D-80.md)。

关联：T-946~T-951、架构评审 P1-1/P1-3/P1-4/P1-6/P2-3/P2-4、四版汇总 R8/R13/R16/R18/R19/R20、D-78 / D-79

### D-81 T-923 拆号：三件产品决策独立登记 + 退出键用户原话（2026-12-16）

| 项 | 内容 |
|---|---|
| 原始指令 | 四版汇总 R16：T-923 原是「聊天无回复」缺陷，但 QML 注释把窗口尺寸/删页头/删退出键三件产品决策也挂在它名下，一码多义；「退出键根本不需要」用户原话只在代码注释里，未进台账 |
| 结论与约束 | **拆号**：T-952 主窗尺寸 980×680→1080×760（用户「右侧页面要填满区域」）；T-953 删四页重复页头（用户「右侧不需要重复左边什么」）；T-954 删导航底部退出键。三件均已实现，标已交付，来源指 D-81。<br>**退出键用户原话（登记备查）**：「窗口都需要保持右上角有最大化、最小化、关闭按钮，而不是一个退出键，**退出键根本不需要**」。背景：该按钮当初存在是因为窗口无标题栏（flags 缺 WindowTitleHint），关窗只能从托盘再点；标题栏修好后出口多余，故删。<br>**QML 注释改引**：MainWindow/ChatPage 里原引 T-923 的尺寸/页头/退出键注释改引 T-952/953/954（T-923 保留给「聊天无回复」缺陷本义）。 |
| 关联 | T-952/T-953/T-954、T-923、四版汇总 R16 |

### D-82 检查报告整改：C→B→A→D 一并完成（2026-12-16）

> 结论：C 回写遗漏（T-955）：T-946 去重；GUIDE/DELIVERY 的 allTasks「零调用方」过时叙述按 T-946 已接通回写；T-227/T-902 代码已修任务行回写已交付；TASKS 统计节分布收口；TESTING 耗…
> 完整落地过程见 [D-82 归档](archive/directives/D-82.md)。

关联：T-955/T-956/T-957/T-958、检查报告第四章、D-20 / D-80

### D-83 状态一致性根治：从「靠事后审查」改「提交时物理拦截」（2026-12-16）

> 结论：根因：唯一事实源原则只用在数字上，状态描述/能力叙述/派生表仍多处手抄靠人记得同步
> 完整落地过程见 [D-83 归档](archive/directives/D-83.md)。

关联：T-959~T-963、check-doc-sync / check-capability-sync / check-command-table / check-task-card / new-task、D-20 / D-46 / 铁律 17/18

### D-84 审查残留清零：P0-1 + P1 五项做掉（2026-12-16）

> 结论：P0-1（T-964）：GUIDE 操作指引指向已迁移文件——L298 断言区 main.cpp→selftest.cpp、L349 注入 main.cpp→Bootstrap.cpp、L421 QML加载失败 main.cpp→Boots…
> 完整落地过程见 [D-84 归档](archive/directives/D-84.md)。

关联：T-964/T-965/T-966、审查报告第二章、check-guide-anchors、D-83 / 铁律 17/18

### D-85 聊天列表交互四项（2026-12-16）

> 结论：① 发消息后停在底部：根因是 messages 每次 messagesChanged 都返回全新 QVariantList（ConversationExtension::messages() 逐项重建），ListView 把 model 整…
> 完整落地过程见 [D-85 归档](archive/directives/D-85.md)。

关联：T-967、ChatPage.qml / ConversationExtension、D-79（发图）、T-921（action-clear / action-jump-bottom 落点）、铁律 4/17

### D-86 豁免留痕改由提交信息承载，停写 DIRECTIVES（2026-12-16）

> 结论：① 死循环根因：T-944 让门禁在 commit-msg 阶段把豁免理由追加进 docs/DIRECTIVES.md
> 完整落地过程见 [D-86 归档](archive/directives/D-86.md)。

关联：T-968、`tools/dev/check-gate.py`（`extract_direct_main_reason`）、`tools/dev/push_gate.py`、`tools/test/test_trace_no_side_effect.py`、D-46（豁免留痕）、D-79（T-944 原始实现）、铁律 20

### D-87 界面入口必须以真实点击/滚动验证（T-967 返修教训）（2026-12-16）

> 结论：① 核心教训：断言全绿 ≠ 用户点得到
> 完整落地过程见 [D-87 归档](archive/directives/D-87.md)。

关联：T-969、T-967（返修对象）、`ui/qml/pages/ChatPage.qml`（`popupAt` / 滚轮意图）、`TodoPage.qml` / `FeaturesPage.qml`（`Item` 包 `ListView`）、`SettingsPage.qml`（`contentHeight`）、`tools/test/verify_ctxmenu_scroll.py`、`tools/test/verify_all_pages_scroll.py`、D-85（T-967 原交付）、T-280（同类环形绑定）、铁律 1（交付前自验）

### D-88 取消竞争，不要调和竞争（T-970 二次返修教训）（2026-12-16）

> 结论：① 两个功能抢同一个属性时，取消竞争，不要调和竞争
> 完整落地过程见 [D-88 归档](archive/directives/D-88.md)。

关联：T-970、T-969（返修对象）、T-967（原交付）、`ui/qml/pages/ChatPage.qml`（`followBottom` / `jumpToBottom` / 右键菜单两项）、`SettingsPage.qml`（`contentHeight` 增量补偿）、`TodoPage.qml` / `FeaturesPage.qml`（删滚轮兜底）、`TodoPage.qml`（delegate 选中态）、`features/todo/TodoExtension.cpp`（无期限）、`app/TodoAdapter.cpp`（`Ignore` 分支补解析）、`core/CommandChannel.cpp`（`open-todo` / `todo-add-text`）、`tools/test/shotdiff.py`（像素差分）、D-87（上一轮同类教训）、铁律 1（交付前自验）

### D-89 测试分层与提速：不删资产，删"每次全跑"制度（2026-12-16）

> 结论：最终范围 = 三项（①③④），第四分叉「交互层验收升为硬门禁」用户未选，不做
> 完整落地过程见 [D-89 归档](archive/directives/D-89.md)。

关联：T-971（本轮实现）、T-972（C 档合并/退役候选，待确认·无需告知）、`tools/dev/assertion_registry.py`（新增唯一事实源）、`app/selftest.cpp`/`selftest.h`（--only 真跳过）、`tools/dev/selftest.ps1`（分档/-Full）、`tools/dev/plan-tests.py`（改读注册表）、`tools/dev/check-gate.py`（envcheck/必跑集）、`tools/dev/check-doc-sync.py [1]`（连续性放宽）、`tools/dev/hooks/pre-commit`、`tools/dev/sync-github.ps1`（环境段读标记）、TESTING/WORKFLOW/GUIDE/README/PROCESS-CHECKLIST/IMPLICIT-CONTRACTS、D-53（指纹机制保留）、T-221（底线改写）、D-87（交互盲区，本轮不升硬门禁）

### D-90 滚动规则统一：共享 ScrollArea + 门禁强制（2026-12-17）

> 结论：根因（基于实际代码，非交接文档）：四页各用一套滚动容器，无共享组件——ChatPage 用 ListView+WheelHandler+16ms jumpSync 定时器+140ms wheelIntent+followBottom 自动跟…
> 完整落地过程见 [D-90 归档](archive/directives/D-90.md)。

关联：T-973、`ui/qml/ScrollArea.qml`/`AppScrollBar.qml`（新增）、四页 QML、`tools/dev/check-ui-spec.py`（R9）、UI-DESIGN-SPEC §9.5、IMPLICIT-CONTRACTS、D-88（取消竞争）、T-970（聊天置底菜单）、[PLAN-D-90](archive/plans/PLAN-D-90.md)

### D-91 研发流程可视化：脚本生成流程图（2026-12-17）

> 结论：脚本生成：tools/dev/gen-flowchart.py 为流程唯一事实源（节点/边/门禁/角色定义在脚本内），输出 SVG（总览 + 阶段子图）到 docs/design/flowchart/，并生成一个 HTML 索引页便于查看
> 完整落地过程见 [D-91 归档](archive/directives/D-91.md)。

关联：T-974、`tools/dev/gen-flowchart.py`（新增）、`docs/design/flowchart/`（产物）、WORKFLOW（七阶段事实源）、D-89（测试分层）、D-71（交付即推送）、铁律 17（派生只读）

### D-92 插件化收敛 + 工具注册表 + 去免费通道（2026-12-17）

> 结论：方案A（编译期插件化收敛）：①CapabilityBus 增工具注册表（ToolSpec：name/title/description/JSON-Schema 参数/localCallable/slashUsage + handler），为…
> 完整落地过程见 [D-92 归档](archive/directives/D-92.md)。

关联：T-975、PLAN-D-92、REQ-975、`core/CapabilityBus.*`（工具注册表）、`integration/ILlmClient.h`/`OpenAiLlmClient.*`（tools 协议）、`features/conversation/*`（工具循环+去免费）、`features/localfiles/*`（新增）、`features/manual/*`（本地技能分类）、`ui/qml/pages/ChatPage.qml`（/菜单+引导）、`ui/qml/pages/SettingsPage.qml`（删开关）、D-56（待办准入，选项①后对话侧由模型承担）、D-80（任务直呈原则保留）、D-89（测试准入）

### D-93 通用智能匹配策略 + 输入框复制粘贴规则（2026-12-17）

> 结论：根因：旧 runSlashCommand 把"命令识别+参数提取+自然语言理解"混在整串解析，且 pickSkill 把用法模板占位符 <文件绝对路径> 填进输入框 → 用户补路径后解析器把"占位符+路径+问句"整串当路径，必炸
> 完整落地过程见 [D-93 归档](archive/directives/D-93.md)。

关联：T-976、[PLAN-D-93](archive/plans/PLAN-D-93.md)、`core/CapabilityBus.*`（ToolSpec.aliases/params）、`features/conversation/*`（resolveCommand/extractArgs/问句路由）、`features/localfiles/*`+`core/AppCore.cpp`（aliases/params 声明+描述精炼）、`ui/qml/pages/ChatPage.qml`（pickSkill 去占位符）、`tools/dev/check-ui-spec.py`（R10）、D-92（工具注册表）、D-56（待办词表）

### D-94 对话稳定性反馈严谨化（2026-12-17）

> 结论：误报根因：onFinished 正常路径与 onToolCalls 续问不清 m_lastError，上一轮撞工具上限/空回复设的红条残留到后续正常回复
> 完整落地过程见 [D-94 归档](archive/directives/D-94.md)。

关联：T-977、[PLAN-D-94](archive/plans/PLAN-D-94.md)、`features/conversation/*`（清错误+测试钩子）、`integration/OpenAiLlmClient.*`（中途关闭区分+部分回复）、`interfaces/TextCatalog.*`（反馈文案）、app/selftest.cpp（E34）、D-80（直呈防编造）、D-92（工具循环）

### D-95 意图匹配架构 + 富 chip 结构化编辑 + 扩展强制门禁（2026-12-17）

> 结论：IntentResolver 意图层（core/）：①Normalize（全角/空白/标点归一）②SlashChannel（/前缀模糊：编辑距离≤2/前缀/同义）③RuleChannel（同义词表+字符 bigram 相似度，离线零依赖）④…
> 完整落地过程见 [D-95 归档](archive/directives/D-95.md)。

关联：T-978、[PLAN-D-95](archive/plans/PLAN-D-95.md)、`core/IntentResolver.*`（新增）、`core/CapabilityBus.*`（ToolSpec.synonyms/examples）、`features/conversation/*`、`ui/qml/pages/ChatPage.qml`（富 chip+菜单卡片）、`ui/qml/CommandChip.qml`（新增）、`tools/dev/check-capability-sync.py`（B6）、`tools/dev/check-ui-spec.py`（R11）、app/selftest.cpp（E35-E38）、tools/test/intent_corpus.json、D-93/D-56/D-58

### D-96 文档更新门禁：四规则逐项检查（2026-12-17）

> 结论：保留现有计数更新机制（任务总数/已交付数/Markdown·C++·QML 文件数/交付项数，由 check-doc-facts 守）
> 完整落地过程见 [D-96 归档](archive/directives/D-96.md)。

关联：T-979、`tools/dev/check-doc-rules.py`（新增）、`tools/dev/gen-flowchart.py`（STAGES 补文档门禁节点）、`tools/dev/gen-html-docs.py`（用户面文案结果性化 + 新能力条目）、README.md、`docs/todo/`、`docs/dev/PROCESS-CHECKLIST.md`（交付前四项检查）、`docs/dev/WORKFLOW.md`、D-16（HTML 同源生成）、D-91（流程图脚本化）

### D-97 飞书直连修复 + 能力工具化门禁（2026-12-17）

> 结论：事实：软件确实能直连飞书（FeishuOAuthBackend 真调 attendance/v1/user_tasks/query，user token + employee_no + user_ids:[]），但有四个真实缺陷：①飞书不在…
> 完整落地过程见 [D-97 归档](archive/directives/D-97.md)。

关联：T-980、`integration/FeishuDateRange.*`（clampAttendanceRange）、`features/feishu/FeishuExtension.cpp`、`core/AppCore.cpp`（query_feishu + 待办三工具）、`tools/dev/check-capability-sync.py`（B7）、app/selftest.cpp（E41-E43）、D-92（插件化）、D-80（直呈防编造）

### D-98 技能非必需入口 + 取数结果交 AI 加工（2026-12-17）

> 结论：事实（实测）：技能菜单不是必需入口——「我有哪些待办」「看看 <路径>」「查一下我这个月的打卡」三条纯自然语言均直接执行成功（飞书真拉到 12 月打卡）
> 完整落地过程见 [D-98 归档](archive/directives/D-98.md)。

关联：T-981、`features/conversation/ConversationExtension.cpp`（tool 正文）、`core/AppCore.cpp`（取数/动作分界）、`interfaces/TextCatalog.cpp`（kSystemPrompt）、`ui/qml/pages/ChatPage.qml`（菜单非必需文案）、`tools/dev/check-capability-sync.py`（B8）、app/selftest.cpp（E44）、D-80（防编造）、D-95（意图匹配）

### D-99 设置页紧凑布局 + 共享确认弹窗 + 开关裁切修复（2026-12-17）

> 结论：只改 UI 与交互呈现，不改任何处理逻辑/objectName 语义（setBaseUrl/setModel/setApiKey/setTaskNotification/setAutoStart/settingsScroll 等全部保留）
> 完整落地过程见 [D-99 归档](archive/directives/D-99.md)。

关联：T-982、`docs/dev/requirements/REQ-982-ui-compact-dialog.md`、`docs/dev/tasks/T-982.md`、`ui/qml/ConfirmDialog.qml`（新）、`ui/qml/pages/SettingsPage.qml`、`ui/qml/FeishuSetupCard.qml`、`ui/qml/ToggleSwitch.qml`、`ui/qml/pages/TodoPage.qml`、`ui/qml/pages/ChatPage.qml`、`ui/qml/qmldir` / `qml.qrc` / `CMakeLists.txt`（三处注册）、`docs/design/UI-DESIGN-SPEC.md`（确认弹窗节）、`docs/dev/IMPLICIT-CONTRACTS.md`（objectName 契约）、`docs/design/screenshots/T-286-shell-settings.png`

### D-100 功能页分类规则重构（2026-12-17）

> 结论：统一规则 = 按"用户要做什么"（用途/使用场景）分，固定四类且顺序固定：todo 待办提醒（create_todo / list_todos / complete_todo / remove_todo）、files 本地文件（read_f…
> 完整落地过程见 [D-100 归档](archive/directives/D-100.md)。

关联：T-983、REQ-983、`features/manual/FeatureManual.*`、`core/CapabilityBus.h`（ToolSpec.category）、`core/AppCore.cpp`（6 工具）、`features/localfiles/LocalFilesExtension.cpp`（2 工具）、`core/CommandChannel.cpp`、`ui/qml/pages/FeaturesPage.qml`、`docs/dev/ICONS.md`、`tools/dev/check-capability-sync.py`（B9+B3）、`app/selftest.cpp`（E45）、`tools/dev/assertion_registry.py`、`docs/test/DELIVERY.md`、`docs/test/TESTING.md`、`docs/dev/ROADMAP.md`、`docs/dev/IMPLICIT-CONTRACTS.md`、`docs/dev/ARCHITECTURE.md`、`docs/dev/requirements/REQ-983-feature-categories.md`、`docs/dev/tasks/T-983.md`

### D-101 直读网页 + 域名白名单 + 分流闸门（2026-12-17）

> 结论：不接任何搜索API——给URL直接GET抓正文是零成本的，搜索服务只在"没有URL要全网找"时才需要（本期不做）
> 完整落地过程见 [D-101 归档](archive/directives/D-101.md)。

关联：T-984、REQ-984、`integration/WebPolicy.*`、`integration/HtmlToText.*`、`features/webread/WebReadExtension.*`、`ui/qml/WebSetupCard.qml`、`core/SettingsStore.*`（web*键）、`interfaces/TextCatalog.*`（Web命名空间+kTimeCtx+分流提示词）、app/selftest.cpp（E46-E49）、D-98（结果流向，本条修其拒答副作用）、D-100（分类规则，本条扩为五类）

### D-102 站点无关 + 令牌读写分离（2026-12-17）

> 结论：产品站点无关：删除内置的某 wiki 产品专用适配（fetchConfluence），改为通用站点 API 模式——用户在设置页为域名配 API URL 模板（占位符 {scheme}/{host}/{path}/{query}/{seg:…
> 完整落地过程见 [D-102 归档](archive/directives/D-102.md)。

关联：T-985、`features/webread/WebReadExtension.*`（fetchSiteApi 通用模板）、`core/SettingsStore.*`（webTokenAccess/webApiTemplate）、`ui/qml/WebSetupCard.qml`、`tools/dev/check-capability-sync.py`（B11）、app/selftest.cpp（E50）、D-101（本条是其站点无关化修正）

### D-103 外部规则配置 + 本地文件读写（2026-12-17）

> 结论：业务规则外置：工时口径等不硬编码，从规则目录加载
> 完整落地过程见 [D-103 归档](archive/directives/D-103.md)。

关联：T-986、REQ-986、`features/rules/RuleMatch.*`+`RulesExtension.*`、`features/localfiles/LocalFilesExtension.*`（write_file）、`core/SettingsStore.*`（saveDir/ruleDir）、`ui/qml/LocalPathCard.qml`、`interfaces/TextCatalog.*`（Rules命名空间+write文案+规则流程提示）、app/selftest.cpp（E51-E54）、tools/test/unit_tests.cpp（RuleMatch单测）、tools/test/verify_rules_files.py、D-92（插件化）、D-98（结果流向）

### D-104 联网交互重构：去总开关 + 全网按钮 + 卡片拆分（2026-12-18）

> 结论：①去总开关：WebPolicy 删 enabled 字段与闸门——白名单是用户自己配的，配了就是允许，恒可访问；SettingsStore 删 webEnabled/setWebEnabled；WebReadExtension handle…
> 完整落地过程见 [D-104 归档](archive/directives/D-104.md)。

关联：T-987、REQ-987、`integration/WebPolicy.*`（去enabled）、`core/SettingsStore.*`（去webEnabled+webOpenNet Q_PROPERTY+查询方法Q_INVOKABLE）、`features/webread/WebReadExtension.cpp`、`core/CommandChannel.cpp`（web-config/state）、`ui/qml/pages/ChatPage.qml`（联网按钮）、`ui/qml/WebSetupCard.qml`（重做）、`ui/qml/SiteTokenCard.qml`（新建）、app/selftest.cpp（E46/E48）、tools/test/verify_web_read.py、D-101（本条是其交互重构）

### D-105 联网按钮进输入框 + 路径选择对话框（2026-12-18）

> 结论：①联网按钮挪进输入框：从信息行（modelHint 那行）移到输入区 Rectangle 内部、发送按钮左侧（anchors.right: sendBtn.left），底部对齐；输入框 rightMargin 96→130 让位（发送68+…
> 完整落地过程见 [D-105 归档](archive/directives/D-105.md)。

关联：T-988、REQ-988、`platform/NativeFolderDialog.*`（新建）、`app/Bootstrap.*`（m_folderDialog+systemDialog注入）、`ui/qml/pages/ChatPage.qml`（按钮挪位+rightMargin）、`ui/qml/LocalPathCard.qml`（选择按钮）、`ui/qml/WebSetupCard.qml`（文案）、CMakeLists（platform清单+ole32）、D-104（本条是其按钮位置调整）

### D-106 登录墙误判修复 + 站点API通用JSON解析（2026-12-18）

> 结论：①登录墙误判：looksLikeLoginWall 原用裸子串 log in/sso/sign in/login/auth，会命中正常页面（blog in、processor、assign in、author），GitHub 这类重 JS …
> 完整落地过程见 [D-106 归档](archive/directives/D-106.md)。

关联：T-989、`features/webread/WebReadExtension.cpp`（looksLikeLoginWall+fetchSiteApi）、D-101（站点API模式）、D-102（站点无关）、D-105（本条是其令牌实测触发的修复）

### D-107 GitHub 推送可靠性根治（2026-12-18）

> 结论：四根因四修：①find-proxy.py 单次探测撞代理间歇抖动窗口（实测同端口5次2成功）误报"无代理"→改 PROBE_ROUNDS=3 多轮探测 + listening_ports() 动态扫当前监听端口（不再只信滞后历史表）
> 完整落地过程见 [D-107 归档](archive/directives/D-107.md)。

关联：T-990、`tools/dev/find-proxy.py`（多轮+动态扫）、`tools/dev/git_push_history.py`（api故障转移+同步缓存）、`tools/dev/sync-github.ps1`（影子历史自动对齐）、`tools/dev/push_gate.py`（门禁同源不变）、D-71（交付即推送）、T-290（影子历史sha差异）、T-292（代理端口探测）

### D-108 隐私门禁 + 能力路由 + 通用站点检索（2026-12-18）

> 结论：①隐私零入库（B12/G-SECRET）：凭据形态串（已知令牌前缀+长随机串、token/apiKey/secret/password 赋值≥16位字母数字串、Bearer/Basic 后≥20位串）在代码/测试/文档/脚本零残留；豁免仅 …
> 完整落地过程见 [D-108 归档](archive/directives/D-108.md)。

关联：T-991、REQ-991、`tools/dev/check-capability-sync.py`（B12/B13）、`docs/dev/CAPABILITY-ROUTING.md`（新建）、`features/conversation/ConversationExtension.*`（kCapabilityCtx 注入）、`features/webread/WebReadExtension.*`（search_site+检索模板）、`core/SettingsStore.*`（webSearchTemplate）、`core/CommandChannel.cpp`（web-search-set）、`ui/qml/SiteTokenCard.qml`、`interfaces/TextCatalog.*`、app/selftest.cpp（E55~E57）、D-102（站点无关）、D-103（保存路径）、D-71（本次推送例外）

### D-109 网页放开 + 默认检索 + 免费搜索 + 对话置底（2026-12-18）

> 结论：①去白名单/限额/白名单卡片，保留全网开关（默认关）：WebPolicy 删 allowlist/dailyLimit/usedToday 判据，留 openNet+hostConfigured+http/https 协议校验+私有网段 I…
> 完整落地过程见 [D-109 归档](archive/directives/D-109.md)。

关联：T-992、REQ-992、`integration/WebPolicy.*`（去白名单/限额留开关）、`core/SettingsStore.*`（去 web 限制项留 webOpenNet+webSearchEndpoint）、`features/webread/WebReadExtension.*`（search_site 默认模板+web_search 须开关开）、`core/CommandChannel.cpp`（删 web-config+web-open-net/web-search-key-set/web-search-endpoint-set）、`ui/qml/pages/ChatPage.qml`（置底+netBtn 保留）、`ui/qml/pages/SettingsPage.qml`（删 webCardLoader+SearchServiceCard）、`ui/qml/WebSetupCard.qml`（删）、`interfaces/TextCatalog.*`、`docs/dev/CAPABILITY-ROUTING.md`（决策树+开关范围）、app/selftest.cpp（E46/E48/E56/E57/E58）、D-101/D-104/D-105（白名单被取代开关保留）、D-108（search_site 默认化）、D-88/D-90（滚动不抢）、D-71（本次推送例外）

### D-110 工具执行多线程化——查询不再冻结界面（2026-12-18）

> 结论：根因：工具 handler（fetch_url/search_site/web_search/query_feishu）经 IHttpClient 同步等网络（最长 15~25s/条），而 ConversationExtension.onT…
> 完整落地过程见 [D-110 归档](archive/directives/D-110.md)。

关联：T-993、REQ-993、`core/CapabilityBus.*`（worker+invokeToolAsync+注册表锁）、`features/conversation/ConversationExtension.*`（异步工具批/飞书桥/本地工具）、`core/CommandChannel.cpp`（tool-run 异步）、`integration/HttpClient.*`（请求队列）、`integration/Scheduler.cpp`（跨线程 marshal）、`core/SettingsStore.*`/`integration/WindowsCredentialStore.*`/`features/todo/TodoExtension.*`/`integration/FeishuConnector.*`/`integration/FeishuOAuthBackend.*`/`features/workbuddy/WorkBuddyLinkExtension.*`（加锁）、app/selftest.cpp（E59）、D-92（工具注册表）、D-98（结果流向不变）

### D-111 存储层收口——运行时文件一律进保存路径+外部目录门禁（2026-12-18）

> 结论：三层口径：①程序自身资源（代码/QML/图标）→项目路径（编译进 exe/qrc）；②运行时生成的内容与配置→用户设置页配的保存根（默认 %LOCALAPPDATA%/DeskMate，可改）；③凭据→Windows 凭据管理器（R7/D-…
> 完整落地过程见 [D-111 归档](archive/directives/D-111.md)。

关联：T-994、REQ-994、`platform/DataPaths.*`（唯一事实源+迁移）、`core/SettingsStore.*`（configPath/saveDir/ruleDir 联动引导文件）、`core/AppCore.cpp`（initialize 最早期迁移）、`features/conversation/ConversationExtension.*`/`features/todo/TodoExtension.*`/`features/feishu/FeishuExtension.cpp`（路径收口）、`app/Diagnostics.*`（日志/崩溃）、`integration/OpenAiLlmClient.*`+`app/Bootstrap.cpp`（回复图注入）、`features/workbuddy/*`（跨产品豁免）、`tools/dev/check-capability-sync.py` B14、app/selftest.cpp E60、D-108（凭据口径）、D-110（worker 并发读保存根）

### D-112 界面文案 key 化——translate.json 唯一事实源 + 硬门禁（2026-12-18）

> 结论：单一事实源：ui/assets/translate.json 扁平 {key: value}（UTF-8，#+6 位数字，当前 149 条：QML 116 条中文 + 5 条英文/占位串 #000454~#000458 + C++ 界面字 …
> 完整落地过程见 [D-112 归档](archive/directives/D-112.md)。

关联：T-995、REQ-995、`ui/assets/translate.json`、`ui/assets/assets.qrc`、`interfaces/TextBridge.h/.cpp`、`app/Bootstrap.h/.cpp`（tr 注入）、`tools/dev/check-text-id.py`、`tools/dev/check-ui-spec.py`（R1 排除文案 key）、`platform/DataPaths.*`+`app/main.cpp`（B14 收口）、`tools/dev/assertion_registry.py`（E63）、app/selftest.cpp（E63）、D-111（B14 存储收口）

### D-113 模型回复多格式渲染 + 技能菜单滚动固定高度（2026-12-18）

> 结论：数据结构：消息对象 {role, content, format, images?} 新增 format 字段——只认 markdown/plain；normalizeFormat(role, format)：md/markdown→mar…
> 完整落地过程见 [D-113 归档](archive/directives/D-113.md)。

关联：T-996、REQ-996、`integration/MarkdownRender.h/.cpp`、`features/conversation/ConversationExtension.h/.cpp`、`ui/qml/ThemeTokens.qml`、`ui/qml/pages/ChatPage.qml`、`ui/assets/translate.json`、`core/AppShell.h/.cpp`+`core/CommandChannel.cpp`（诊断接口）、`app/selftest.cpp`（E64）、`tools/test/unit_tests.cpp`、`tools/test/verify_markdown_render.py`、`tools/dev/assertion_registry.py`（E64）、`CMakeLists.txt`

### D-114 站点读搜能力增强：地址规范化 + 通用响应净化（2026-12-21）

> 结论：评估结论：支持，但当前配置形态下不通
> 完整落地过程见 [D-114 归档](archive/directives/D-114.md)。

关联：T-997、REQ-997、`integration/SiteSearchFormat.h/.cpp`（新）、`core/SettingsStore.h/.cpp`（normalizeWebHost/v3 迁移/webSiteSchemes/legacy 备忘）、`features/webread/WebReadExtension.h/.cpp`（readSiteToken/save/remove/initialize 迁移/search_site 净化/fetchSiteApi/fetch_url 提示）、`interfaces/TextCatalog.h/.cpp`、`ui/assets/translate.json`（#000064/#000065）、`CMakeLists.txt`、`tools/dev/assertion_registry.py`（E65）、`app/selftest.cpp`（E65）、`tools/test/unit_tests.cpp`（+10 slots）、`tools/test/verify_site_search.py`、`tools/dev/gen-flowchart.py`+`流程图/`、`tools/dev/gen-html-docs.py`+`功能介绍.html`/`需求路线图.html`、D-101/D-102/D-108/D-109（前序站点读搜能力）、D-110（worker 并发口径不变）

### D-115 站点模板配置迁入规则目录规则文档（界面只配令牌）（2026-12-21）

> 结论：站点模板只来自规则目录（SettingsStore::ruleDir()）下的规则文档 站点模板规则.md，每次启动读取；界面只配令牌；未配模板只配令牌读不了/搜只走内置默认模板，属预期
> 完整落地过程见 [D-115 归档](archive/directives/D-115.md)。

关联：T-998、REQ-998、`core/SiteTemplateDoc.h/.cpp`（新）、`core/SettingsStore.h/.cpp`（规则文档来源/v4 迁移/诊断态/删 setter）、`core/CommandChannel.cpp`（删 `web-api-set`/`web-search-set`、`web-state.siteTemplateDoc`）、`core/AppCore.cpp`、`features/webread/WebReadExtension.cpp`（启动加载/引导话术）、`features/rules/RulesExtension.cpp`（排除模板文档）、`interfaces/TextCatalog.cpp`、`integration/SiteSearchFormat.cpp`、`ui/qml/SiteTokenCard.qml`、`ui/qml/pages/SettingsPage.qml`、`ui/assets/translate.json`、`CMakeLists.txt`、`app/selftest.cpp`（E66）、`tools/dev/assertion_registry.py`（E66）、`tools/test/unit_tests.cpp`、`tools/test/verify_site_search.py`、`tools/test/verify_web_search.py`、D-102/D-108/D-109（前序站点令牌/模板能力）、D-114（前序读搜增强）

### D-116 对话列表性能与体验优化：分页加载/每次打开置底/滚动条/时间分隔/工具思考折叠（2026-12-21）

> 结论：对话列表从「全量渲染」改为「分页窗口 + 增量模型」；每次进入/打开对话页触发一轮首屏置底；滚动条始终可见；补 P0 日期/时间分隔 + 思考/工具折叠卡片；其余体验能力登记需求池，不在本轮实现
> 完整落地过程见 [D-116 归档](archive/directives/D-116.md)。

关联：T-999、REQ-999、`features/conversation/ConversationExtension.h/.cpp`、`features/conversation/ConversationMessageModel.h/.cpp`（新）、`integration/ILlmClient.h`、`integration/OpenAiLlmClient.h/.cpp`、`core/AppShell.h/.cpp`、`core/CommandChannel.cpp`、`ui/qml/pages/ChatPage.qml`、`ui/qml/ScrollArea.qml`、`ui/qml/AppScrollBar.qml`、`ui/assets/translate.json`、`CMakeLists.txt`、`app/selftest.cpp`（E67）、`tools/dev/assertion_registry.py`（E67）、`tools/dev/selftest.ps1`、`tools/dev/gen-flowchart.py`+`流程图/`、`tools/dev/gen-html-docs.py`+`功能介绍.html`/`需求路线图.html`、D-109/D-90（前序对话置底与滚动组件）、D-113（前序渲染/MarkdownRender）

### D-117 对话页体验修复与页内搜索 + 工具循环 20 轮（2026-12-22）

### D-118 多会话管理（新建/会话列表/切换/重命名/删除/搜索）（2026-12-22）

> 结论：①加载更早提示非常驻：ChatPage.olderHint 仅 Conv.loadingOlder 为真时可见（opacity 绑定 + visible 同判据，120ms 淡入），未触发/加载完/到最早一律不可见；ScrollArea.n…
> 完整落地过程见 [D-118 归档](archive/directives/D-118.md)。

关联：T-916、REQ-916、`features/conversation/ConversationExtension.h/.cpp`（searchMessages/revealMessage/20 轮上限/continue+stop）、`ui/qml/pages/ChatPage.qml`（olderHint 非常驻/更多菜单/搜索高亮/keepAlive 配合）、`ui/qml/ChatSearchDialog.qml`（新）、`ui/qml/MainWindow.qml`（Loader keepAlive）、`ui/qml/ScrollArea.qml`、`ui/qml/IconGlyph.qml`、`ui/assets/fonts/deskmate-icons.ttf`、`ui/assets/translate.json`、`core/AppShell.h/.cpp`（chatUxStateJson 图标/文案诊断）、`core/CommandChannel.cpp`（conv-search/conv-reveal/chat-search-*/conv-tool-limit-sim/chat-ux-state）、`app/main.cpp`（--only 上界 999）、`app/selftest.h/.cpp`（E68/E69 + FakeLlmClient）、`tools/dev/assertion_registry.py`（E68/E69）、`tools/dev/selftest.ps1`、`docs/dev/ICONS.md`、`docs/test/TESTING.md`、D-116（前序对话列表优化，页内搜索/多会话原列候选池）

### D-119 对话附件拖放与粘贴、图片上限 10 张、时间角标与 read_file 分段（2026-12-22）

> 结论：①时间角标：ConversationExtension 新增 timeBadgeLabel——今日 HH:mm；昨天 昨天 HH:mm；同年更早 M月d日 HH:mm；跨年 yyyy年M月d日 HH:mm；dateGroupLabel/da…
> 完整落地过程见 [D-119 归档](archive/directives/D-119.md)。

关联：T-1000、REQ-1000、T-1001（文本抽取延迟任务）、`features/localfiles/LocalFilesExtension.cpp`、`features/conversation/ConversationExtension.h/.cpp`、`features/conversation/ConversationMessageModel.h/.cpp`、`interfaces/TextCatalog.h/.cpp`、`ui/qml/pages/ChatPage.qml`、`ui/assets/translate.json`、`core/AppShell.h/.cpp`、`app/selftest.h/.cpp`、`tools/dev/assertion_registry.py`、`tools/dev/selftest.ps1`、`docs/dev/TASKS.md`、`docs/dev/IMPLICIT-CONTRACTS.md`、`docs/test/TESTING.md`、`docs/test/DELIVERY.md`、`tools/dev/gen-flowchart.py`、`tools/dev/gen-html-docs.py`、`docs/dev/ROADMAP.md`（R-196）、D-116（前序时间角标/日期分隔）、D-63/E33（`read_file` 既有语义）

### D-120 台账分片归档 + selftest 独立 exe + CI 构建冒烟（门禁固化，主流程不变）（2026-12-22）

> 结论（七要点）：①台账分片（T-1002）保骨架搬正文——主表留解析器依赖列结构（TASKS 9 列/DELIVERY ID+状态/DIRECTIVES D-xx 标题与现行速查节），历史正文迁任务卡与 `docs/archive/` 分类目录，主表留摘要+指针；②归档入库可追溯、门禁豁免、**内部按来源分类不平铺**；③selftest 独立（T-1003）成 deskmate-selftest.exe，产品 exe 移除测试代码，E1~E71 能力与 CLI 契约不变；④CI 加 windows runner 构建+单测冒烟（aqtinstall 缓存）；⑤**门禁固化**（check-ledger-shard.py S1~S6 + selftest 隔离判据，挂 pre-commit/preflight/CI），后期 AI 按此标准、内容不得散开；⑥**主流程逻辑不变**（七阶段卡点全保留、铁律/断言契约/指纹算法/推送规则一条不改）；⑦效率目标——减少上下文摄入（读骨架+按需聚合代替读大表），卡点不减。
> 完整落地过程见 [D-120 归档](archive/directives/D-120.md)。

关联：T-1002、T-1003、`docs/dev/TASKS.md`、`docs/test/DELIVERY.md`、`docs/DIRECTIVES.md`、`docs/dev/tasks/`、`docs/archive/`、`tools/dev/sp.py`、`tools/dev/check-ledger-shard.py`、`app/selftest.cpp`、`app/main.cpp`、`CMakeLists.txt`、`tools/dev/selftest.ps1`、`tools/dev/check-doc-sync.py`、`.github/workflows/`、D-50（脚本化下沉）、D-83（任务卡强制）、D-96（文档四规则）

### D-121 流程图文字层叠修复：总览短摘要+子图明细换行（2026-12-22）

> 结论：用户截图反馈总览图门禁明细单行超长、跨列叠字。修：STAGES 增 gate_summary 短摘要供总览（≤14 字按列宽换行），长明细移子图 wrap_detail 自动换行+画布高度自适应；rounded_rect/diamond/parallelogram 宽度自适应防溢出。流程定义（七阶段/门禁）不变，仅渲染布局优化（T-1006）。

关联：T-1006、`tools/dev/gen-flowchart.py`、`流程图/`、D-91（流程图脚本生成）、D-96（流程变更联动）

### D-122 安全+架构+流程优化批次（门禁固化，不过度设计）（2026-12-22）

> 结论：按评估报告落地六项。①T-1007 sp.py pending 兼容###/status 排除「知道」节、假迁移测试改真调 migrateSettingsJson、版本经 DESKMATE_VERSION 宏单源（check-doc-facts 守）；②T-1008 决策队列每项加登记日期+阻塞链，sp.py pending 输出积压天数，R4 门禁强制；③T-1009 HttpClient 手动重定向逐跳过闸门+QHostInfo 解析后私网复核+组合根注入 WebPolicy 钩子（E72）；④T-1011 命令通道注册表化（81 if 链→reg 表）+readonly 分类+生产写命令需 auth token+管道 DACL 限当前用户（E73）；⑤T-1012 TodoIntent 下沉 integration+ConversationFormat 纯函数层拆分+check-deps 拦 features 跨模块；⑥截图不入库（T-1010）。能加门禁的都加，主流程逻辑不变。
> 完整落地见各任务卡（docs/dev/tasks/ 与归档）。

关联：T-1007~T-1012、E72/E73、`tools/dev/sp.py`、`tools/dev/check-doc-facts.py`、`tools/dev/check-doc-rules.py`、`tools/dev/check-deps.py`、`tools/dev/check-command-table.py`、`integration/HttpClient`、`integration/WebPolicy`、`integration/ConversationFormat`、`integration/TodoIntent`、`core/CommandChannel`、`platform/SingleInstanceGuard`、`app/Bootstrap.cpp`

### D-123 设置页改版：左分类导航+行式设置+编辑子窗口（方案A，覆盖 D-99 布局）（2026-12-22）

> 结论：用户拍板按 REQ-1001 方案 A 开发，Q1~Q7 全按推荐（六分类/开关即点即存+值行子窗口保存才落盘/页内模态/搜索本期/最小窗图标栏/关于本期/飞书连接在子窗口内）。①左分类栏 176px（最小窗 44px 图标栏），组标题可折叠、折叠态持久化 settings.json；②右栏行式三型：开关行即点即存、值行摘要+「编辑」入口（密钥只显已配置/未配置）、列表行区（站点令牌每域一行+添加/移除）；③编辑进页内模态子窗口 SettingsEditDialog（草稿态，保存才调既有 setter，取消/Esc 丢弃；飞书 OAuth 连接按钮子窗口内即发起）；④搜索框纯 QML 过滤行标题/描述/分类名，命中高亮+自动展开；⑤声明式 section 文件扩展（新增项只改所属 section）；⑥**处理逻辑零变化**（凭据零入库/改路径后台迁移/OAuth 链路不变），objectName 契约全保留只换宿主；⑦门禁：E74 行为断言+check-ui-spec 禁一功能一卡栅格回潮+UI-DESIGN-SPEC §9.3.1 与 IMPLICIT-CONTRACTS §二 同步。**本指令覆盖 D-99 的「小卡片栅格」布局规则**（D-99 的失焦即存/ConfirmDialog 共享/开关裁切修复仍有效）。
> 完整方案与验收见 [REQ-1001](archive/requirements/REQ-1001-settings-ia-redesign.md)。

关联：T-1013、REQ-1001、E74、`ui/qml/pages/SettingsPage.qml`、`ui/qml/settings/`、`ui/qml/SettingsEditDialog.qml`、`docs/design/UI-DESIGN-SPEC.md`、`docs/dev/IMPLICIT-CONTRACTS.md`、D-99（布局规则被覆盖）

### D-124 ConversationExtension 拆四单元+滚动下沉+解析器接口化（P0-1，2026-12-22）

> 结论：按已验证「纯函数层/独立单元」模式拆 ConversationExtension 2486 行热点为七单元：SessionStore（多会话元数据+持久化）、AttachmentIntake（附件分类/转码/剪贴板图）、ToolLoopController（20 轮循环/取消代号/续问/异步批处理）、MessageFacade（消息行/渲染缓存/搜索/分页窗口模型）、ChatScrollController（首屏置底重试/稳定判定/加载锚点/高亮清除时序）、LocalSkillRouter（/技能+自然语言意图路由+学习表）、ConnProbe（连通自检+conn-state）。门面只做装配与状态协调，各单元≤1000 行（用户拍板 800→1000）。ChatPage 滚动/置底时序下沉 C++ 控制器（QML 只传 ScrollArea 几何桥+读状态）。TodoIntent 经 interfaces/ITextIntent 接口、integration/TodoIntentParser 实现、AppCore 组合根注入；conversation 不再 include TodoIntent（修 R5 残留）。门禁：check-deps 同层跨模块拦截+check-ledger-shard S10 行数≤1000。**外部行为/objectName 契约/E1~E74 断言全不变**（74 PASS+单测 68）。
> 完整验收见 T-1014 任务卡与 DELIVERY G48。

关联：T-1014、E1~E74、`features/conversation/`（SessionStore/AttachmentIntake/ToolLoopController/MessageFacade/ChatScrollController/LocalSkillRouter/ConnProbe）、`interfaces/ITextIntent.h`、`integration/TodoIntentParser.*`、`core/AppCore.cpp`、`ui/qml/pages/ChatPage.qml`、`tools/dev/check-deps.py`、`tools/dev/check-ledger-shard.py`（S10）

### D-125 意图匹配唯一维护文档 + 六方向增强（A/B/D/E/F/G，2026-12-22）

> 结论：用户指定 INTENT-MATCHING.md 为意图匹配唯一维护文档（常驻 docs/dev 永不归档，后期只维护它，其他规则不改）；拍板按方案做 A/B/D/E/F/G 六方向（C 结构化澄清本轮不做），顺序自定，学习表存储须在软件配置保存目录下，做好后自验，后期拓展必须遵循该文档规则。落地见 [D-125 归档](archive/directives/D-125.md)。

关联：T-1015、E75、`docs/dev/INTENT-MATCHING.md`、`core/IntentResolver.*`、`features/conversation/LocalSkillRouter.*`、`features/conversation/ConversationExtension.*`、`features/conversation/ToolLoopController.*`、`integration/LlmErrorText.*`、`tools/dev/check-capability-sync.py`（B6b）、D-95/D-111（前序意图层与存储口径）
### D-126 修复已配令牌内网站点被 SSRF 解析后拦截误杀（2026-12-23）

> 结论：用户截图实证内网站点（已配只读令牌、域名解析到私网）被 T-1009 的 resolvesToPrivate 无条件拦死，与 D-109/D-115「配令牌就能读内网站」承诺冲突。修：HttpClient 增 setTrustedHostPredicate（组合根注入已配令牌域谓词），解析后私网拦截对已信任域豁免；IP 字面量直连私网恒拒、未配域仍恒拒（安全底线不放松）；E72 补正向断言。落地见 [D-126 归档](archive/directives/D-126.md)。

关联：T-1016、E72、`integration/HttpClient.h/.cpp`、`app/Bootstrap.cpp`、`app/selftest.cpp`、D-109/D-115（配令牌读内网站承诺）、D-122/T-1009（引入回归的前序）

### D-127 意图交互修复（对话就能检索/技能只是查看）+ 设置页去折叠（2026-12-23）

> 结论：用户两张截图实证 T-1015 把整句式短表述误降候选、search_site 逼背域名（「查询下，客户端设计文档」摆菜单、「查看我们本地有哪些仓库」摆菜单）。拍板向前修不整体回退（回退丢误匹配治理与内网修复）：search_site 缺 host 自动搜已配令牌站点、B 句首豁免只给整句式触发、补≥2字无歧义词、动词+名词组合、list_dir 默认保存目录、slash-fuzzy 带参直执行、对话式澄清、forgetContext 不清学习表；另拍板设置页左栏去掉折叠（分类常显）。后期拓展遵循 INTENT-MATCHING.md 规则 9（便捷性不回归）。落地见 [D-127 归档](archive/directives/D-127.md)。

关联：T-1017、E76、`core/IntentResolver.*`、`core/CapabilityBus.*`（kind=host）、`features/webread/WebReadExtension.*`、`features/localfiles/LocalFilesExtension.*`、`features/conversation/LocalSkillRouter.*`、`interfaces/TextCatalog.*`、`ui/qml/pages/SettingsPage.qml`、`core/SettingsStore.*`、`core/AppShell.*`、`tools/test/e2e_test.py`（ipc_authed）、`docs/dev/INTENT-MATCHING.md`、D-125/T-1015（引入回归的前序）、D-123/T-1013（设置页前序）

### D-128 用户文件目录独立配置 + 按类别分组落盘（2026-12-23）

> 结论：用户要求设置页可配「用户文件保存目录」，与程序自己生成的文件区分；用户文件内部按类别文件夹分组不平铺。落地：DataPaths/SettingsStore 增 userFilesDir（默认 saveRoot/用户文件，可配空恢复默认）；write_file 纯文件名按扩展名路由六类子文件夹（文档/表格/图片/代码/数据/其他），带子目录相对路径尊重用户结构、绝对路径原样、.. 逃逸拒；list_dir 缺省列用户目录；设置页存储分类新增行+编辑子窗口；改目录只影响新文件不搬旧。落地见 [D-128 归档](archive/directives/D-128.md)。

关联：T-1018、E77、`platform/DataPaths.*`、`core/SettingsStore.*`、`features/localfiles/LocalFilesExtension.*`、`core/AppCore.cpp`、`ui/qml/settings/SectionStorage.qml`、`ui/qml/SettingsEditDialog.qml`、`ui/assets/translate.json`、D-103（写入前序）、D-123（设置页前序）

### D-129 门禁脚本共享库：工具自身单一事实源（2026-12-23）

> 结论：用户认可「元系统瘦身」并拍板修正版——只做共享库收口，撤销铁律封顶与流程任务限流（用户澄清：流程/铁律都是他遇到问题主动提出的解决过程，非 AI 自发膨胀，不该设限）。落地：tools/lib 三模块（repokit=ROOT/read/write、mdtable=split_md_row/parse_table_rows、report=fail/ok），26 个脚本改 import 删本地重复定义；read 各调用点显式保留原 strict/replace 编码、相对/绝对路径、split 行列表口径；不合并行为不一致的同名函数（git×5/staged_files×2/qml_files×2/strip_qml_comment×2 各有差异，合并会改门禁行为）。**行为零变化**：18 项静态门禁退出码+输出行集合=重构前基线，11 个无基线工具脚本=HEAD 原版 dry-run/只读输出。净减 123 行（11247→11124）；普查证实重复集中在小 helper，大头是各脚本互不相同的检查逻辑，3~5k 行初估不成立，核心价值是单一事实源而非行数，如实登记。

关联：T-1019、`tools/lib/repokit.py`、`tools/lib/mdtable.py`、`tools/lib/report.py`、tools/dev 26 脚本、D-50（脚本化下沉前序）、铁律 17（单一事实源）

### D-131 修复自建 Qwen3 模型对话报「System message must be at the beginning.」（2026-12-24）

> 结论：用户反馈公司自建 vLLM Qwen3（`http://192.168.69.22:8000/v1`，API Key 任意，模型名 `Qwen3`）在软件里配置后对话失败（界面显示「连接模型服务失败：{...}」），同一模型配到 WorkBuddy 正常、其他外部模型在软件里也能正常连接。排查实测：连接测试（探针仅一条 system 在最前）成功（`conn-state.json` 15:37:02 成功记录），失败发生在**对话发送路径**；根因是飞书桥命中后把一条 `role="system"` 上下文**追加在上下文末尾**（`ConversationExtension::startFeishuBridgeAsync`），而 vLLM Qwen3 只接受**恰好一条、位于最开头**的 system（末尾 → 400 `System message must be at the beginning.`；两条 system 即使都在开头也 400）。修：`integration/ConversationFormat` 新增纯函数 `normalizeOutgoingMessages`（全部 system 合并为一条置顶、空 system 丢弃），`OpenAiLlmClient::sendChat` 出站前统一归一化；`startFeishuBridgeAsync` 改为把飞书上下文并入首条 system 不再追加末尾；新增 E78 断言（B 档）+ 纯函数单测。落地见 [D-131 归档](archive/directives/D-131.md)。

关联：T-1021、E78、`integration/ConversationFormat.*`、`integration/OpenAiLlmClient.cpp`、`features/conversation/ConversationExtension.cpp`、`tools/test/unit_tests.cpp`、`app/selftest.cpp`、`tools/dev/sync-github.ps1`、D-92（工具循环/OpenAI 兼容协议）

### D-132 思考过程铺满页面且无法滚动（思考归位 + 限高可滚 + 结束折叠）（2026-12-24）

> 结论：用户两张截图实证自建 Qwen3 输出思维链时「思考过程中，页面铺满了，而且没办法滚动」。根因两层：①vLLM 侧 Qwen3 未启用 reasoning 解析时思维链落在 `content` 里（带 `<think>`/`</think>` 包裹，历史会话已出现 `content` 以整段思考结尾仍带 `</think>` 的消息），现有解析只认 `reasoning`/`reasoning_content` 字段；②流式区 `streamRow` 位于 `ColumnLayout` 内、按 `streamText.implicitHeight` 无限增高且在 `ScrollArea` 之外，思考几千字时把消息区压成 0、把输入框挤出窗口，用户无法滚动。用户拍板方案 A：`splitThinkOut` 纯函数识别 `<think>…</think>`（含只有闭合标签的兜底）把思考与正文分离；流式期间思考进限高可滚「思考中」面板、正文单独流式显示，流式区整体限高可滚；回复结束后思考进 `reasoning` 折叠卡片、`content` 只留正文；历史脏消息渲染时同样剥离（不改文件）。落地见 [D-132 归档](archive/directives/D-132.md)。

关联：T-1022、E79、`integration/ConversationFormat.*`、`features/conversation/ConversationExtension.*`、`features/conversation/MessageFacade.cpp`、`features/conversation/ToolLoopController.*`、`ui/qml/pages/ChatPage.qml`、`ui/assets/translate.json`、`tools/test/unit_tests.cpp`、`app/selftest.cpp`、D-116/D-117（流式与折叠卡片前序）、D-131（同模型 system 校验前序）

### D-133 构建输出分层：产品运行目录与测试工具目录分离（2026-12-24）

> 结论：用户发现 `build-ninja\bin` 同时堆着产品 exe、自测 exe 与 `bin\tools` 工具，质疑该不该单独开一个测试产物目录。用户拍板方案一：**保留 `build-ninja` 为唯一构建目录，不另起构建根**（静态库/moc/qrc 只编一遍，selftest 与产品链接同一份编译产物保证指纹同源，约 20 个脚本硬编码 `bin`），只在同目录内分层——`bin\` 只放产品运行所需（`DeskMate.exe` + Qt 运行库/插件），测试/工具 exe（`deskmate-selftest`、`unit-tests`、`todo-intent-test`、`mock-progress`）全部收进 `bin\tools\`；`build.ps1` 产物检查按目标映射（产品→`bin\`、其余→`bin\tools\`）并透传 cmake/ninja 真实错误，`selftest.ps1` 从 `bin\tools\deskmate-selftest.exe` 启动并把 `bin\` 加入运行路径（Qt 插件/库可找到），安装包暂存天然不含测试程序。

关联：T-1023、`CMakeLists.txt`、`tools/dev/build.ps1`、`tools/dev/selftest.ps1`、`tools/dev/build-installer.ps1`、`docs/test/TESTING.md`、`.github/workflows/ci.yml`、D-120（selftest 独立 exe 前序）、D-72（构建产物口径）

### D-134 思考步骤时间线：流式与历史同一套折叠步骤（2026-12-24）

> 结论：用户反馈思考模式下模型「内容变多后突然变少、又继续输出」，怀疑上一次思考被丢；核实是 bug——`ToolLoopController::onToolCalls` 每次工具调用触发 `m_streamClear()` 清空 `m_streamingText`，上一轮思考被悄悄并入 `pendingReasoning` 不再显示，流式面板归零重新累积。用户拍板：**走全量**（流式区与历史折叠卡片共用同一套步骤时间线）、**思考步骤保留用时（秒）**、**默认折叠可手动展开**。落地：`ToolLoopController` 增有序步骤数组 `m_pendingSteps`（`{kind:"think", text, ms}` / `{kind:"tool", name, args, result, ok, ms}`），保留 `m_pendingReasoning`/`m_pendingToolSteps` 兼容；`ConversationExtension` 新增只读属性 `streamingSteps`，思考步从首个思考增量计时到封口（`</think>` 出现 / 工具调用 / 结束），工具步从发起到回调计时；回复结束/工具轮次落盘 `steps` 字段（旧消息无 `steps` 时由 `MessageFacade` 用 `reasoning`+`tools` 兜底，不改历史文件）；`ChatPage` 流式区改为步骤时间线（进行中步骤自动展开限高 120 贴底、完成即折一行、正文出现整组收起为「思考过程 · N 步」、用户手点本轮内尊重），历史 `metaCard` 复用同一时间线（默认整卡折叠、单步可展开）；新增文案 key `#000563` 起；新增单测与 E80 断言。

关联：T-1024、E80、`features/conversation/ToolLoopController.*`、`features/conversation/ConversationExtension.*`、`features/conversation/MessageFacade.cpp`、`ui/qml/pages/ChatPage.qml`、`ui/assets/translate.json`、`tools/test/unit_tests.cpp`、`app/selftest.cpp`、D-132（思考归位前序）、D-117（折叠卡片前序）

### D-135 开发与脚本能力（像 WorkBuddy 一样开发代码、写脚本并运行）：需求单（2026-12-24）

> 结论：用户要求一份需求单——DeskMate 要像 WorkBuddy 一样能开发代码、自己写脚本，需要支持哪些能力。本轮只落需求单与登记，不开发。只读调研核实：现有 13 个工具（read_file/list_dir/write_file/match_rule/fetch_url/search_site/web_search/query_feishu/create_todo/list_todos/complete_todo/remove_todo/list_tasks），`features/ integration/ core/ platform/ interfaces/ app/` 全仓无任何进程执行（QProcess 零命中），无工作区概念（read_file/list_dir 只收绝对路径）、无编辑/检索工具、无统一输出截断、无环境探测、无命令确认与危险命令模型、无路径边界、无能力路由配套。需求单 REQ-1025：目标=用户授权的工作区目录内读写搜改代码文件 + 受控命令执行（确认/取消/超时杀进程树/输出截断可续读）并看退出码后迭代，越界默认拒绝；12 条可自动化验收；架构四问=新 `features/devworkspace/`（纯函数放 `integration/DevFormat`，进程封装 `integration/ProcessRunner`，确认复用 `ConfirmDialog`，仅 QtCore，可整体删除）；范围外=不做 IDE/调试器/第三方 agent 框架（D-51）/托管平台集成/容器远程/语义索引。待评审拍板：定位是否扩展（ROADMAP §一 现为「办公助手」）、新工具分类归入 `files` 或新增 `dev`。

关联：T-1025、REQ-1025、`docs/dev/requirements/REQ-1025-code-dev-script.md`、`docs/dev/tasks/T-1025.md`、D-51（不接第三方框架）、D-110/E59（工具异步执行）、D-117/E69（工具循环 20 轮）、D-33（本机环境≠产品能力）、D-111/B14（存储收口）

### D-136 开发与脚本能力：六项能力逐项拆成独立需求单（2026-12-24）

> 结论：用户认为 REQ-1025 里列的 6 项能力**每一项都值得单独一份需求单**，要求按项拆开、写完放仓库本地（不提交）。拆为 6 份独立子需求单（均 9 节模板、可自动化验收、回链母单 REQ-1025，任务号 T-1026~T-1031，状态提出待评审）：REQ-1026 工作区（设置页指定授权目录；未配置时开发类工具不注册或拒绝并引导；越界 `..`/绝对路径越界/符号链接逃逸一律拒）；REQ-1027 文件编辑与检索（工作区内写入、按文本或行区间替换、删除、移动、建目录、按内容搜索返回文件+行号、按文件名 glob）；REQ-1028 受控命令执行（真实子进程+退出码与 stdout/stderr 非 0 如实报、超时或停止杀进程树可取消、危险命令黑名单直接拒、确认三态「本次允许/本轮总是允许/拒绝」、输出统一截断可续读+完整输出落保存根日志）；REQ-1029 运行环境探测（pwsh/python/node/git 可用性如实报、缺了给引导，依 D-33「本机环境≠产品能力」）；REQ-1030 输出上限（防构建/测试几万行输出撑爆上下文、统一预算+续读）；REQ-1031 门禁配套（路由表、提示词、工具分类、同义词与示例、新断言登记）。母单 REQ-1025 保留为总纲并加拆分索引；台账同步登记（ROADMAP 6 行、TASKS 6 行、GUIDE 计数、HTML 重生成）均只写本地不提交。子单间的依赖：REQ-1027/1028/1029/1030 依赖 REQ-1026 的路径边界；REQ-1026~1030 需 REQ-1031 的配套才能进路由与门禁。

关联：T-1026~T-1031、REQ-1026~REQ-1031、`docs/dev/requirements/REQ-1026-dev-workspace.md`~`REQ-1031-gate-support.md`、REQ-1025（母单）、D-135（母指令）、D-51、D-33、D-110/E59、D-117/E69、D-111/B14

### D-137 用户文件目录固定为保存根/用户文件（取消可配置项）（2026-12-24）

> 结论：用户要求去掉「用户文件目录」配置项，统一固定为 `保存根/用户文件`（用户另表示「工作区是否默认保存根/工作区」还要再想想，本轮不动 REQ-1026 的工作区默认方案）。落地：`DataPaths::defaultUserFilesDir()` 保留为唯一事实源（= saveRoot() + "/用户文件"，不可配置）；`SettingsStore` 删 userFilesDir Q_PROPERTY/getter/setter/defaultUserFilesDir 与对应 Q_PROPERTY 暴露，schema 升 v5，迁移 `if (ver < 5)` 删除旧 `userFilesDir` 键（不再被任何代码读取；不搬已落盘文件，新文件走固定目录）；`LocalFilesExtension` 解除对 SettingsStore 依赖，write_file/list_dir 缺省路径用 `DataPaths::defaultUserFilesDir()`，能力上下文（AppCore）改「用户文件目录：固定位于保存目录下，不是可配置项；write_file 纯文件名落此并按类别分子文件夹：文档/表格/图片/代码/数据/其他」；QML 存储分类删「用户文件目录」第三行（rowCount 由 3 改 2）与 `SettingsEditDialog` 的 userFilesDir 场景、草稿/保存分支、translate.json 删 #000559~#000561；类别子文件夹（文档/表格/图片/代码/数据/其他）、子目录相对路径尊重结构、绝对路径原样、`..` 逃逸拒绝、list_dir 缺省列该目录等行为不变。测试改判：E53/E77 走固定目录并清理自测探针；E65 断言 v2→v5 删 userFilesDir；E74 场景列表去 userFilesDir；unit_tests settingsUserFilesDir 改为「固定目录唯一事实源 + 无 Q_PROPERTY + v5 迁移清键」。

关联：T-1032、REQ-1032、E53/E65/E74/E77、`core/SettingsStore.*`、`platform/DataPaths.*`、`features/localfiles/LocalFilesExtension.*`、`core/AppCore.cpp`、`ui/qml/settings/SectionStorage.qml`、`ui/qml/SettingsEditDialog.qml`、`ui/assets/translate.json`、`tools/test/unit_tests.cpp`、`app/selftest.cpp`、D-128（用户文件独立目录前序）、D-103/D-108（写入与落盘口径）

### D-138 对话防死循环：流式复读熔断 + 伪工具调用识别与纠偏 + 请求体护栏 + 原生函数调用两步探针 + 同签名熔断（2026-12-25）

> 结论：用户发来截图与长文本——模型正文反复输出「（执行）list_dir (path: \"F:/DeskMateCache/Data\") …（等待）」无限循环，另一轮反复 `(执行) list_dir (path: \"\\\\192.168.69.223\\Develop\\Software\\Public\") … (等待)`。要求「1，2，3 一起做」，并强调「修改完验证下，不会出现类似问题就行，我们是修复问题，不要引入新的问题」。三档落地：① `integration/ConversationFormat` 新增纯函数 `detectRepeatTail`（块级/行级重复：重复块实义字符 + 重复次数 + 跨距三重判据，n<60 直接 false），`ConversationExtension::onDelta` 节流（每 256 字一检）命中即中止本次回复：作废活动请求、取消底层请求、停流式定时器、清流式区/pending、取消工具循环、`setBusy(false)`、`setError(kRepeatAborted)`，不落盘垃圾（`features/conversation/ConversationLoopGuard.cpp` 新建，守 S10 行数门禁）；② `looksLikePseudoToolCall`（`<tool_call>`/`"tool_calls"`/JSON 形含 name+arguments|parameters 且 name 在工具表/`（执行|等待|调用|下一步）名字`/`名字 (参数:`；讲解文字与未知工具名不命中）——`onFinished` 识别伪工具调用后首次自动纠偏重试一次（上下文追加 assistant 原文 + `kPseudoRetryHint`，不重复保存用户消息），再犯即终止并报 `kPseudoToolCallUnsupported`（含 vLLM `--enable-auto-tool-choice --tool-call-parser hermes` 引导）；`ToolLoopController` 新增 `kMaxSameCallRepeats=3` + `m_sigCounts`（`toolCallSignature = name + 规范化 JSON 参数`，键序/空白归一），同签名第 3 次不执行该批直接暂停 `toolLimitReason="repeat"`，`continueToolLoop` 清计数重置预算，20 轮上限与 `rounds` 原因不变；UI 提示条按 `toolLimitReason === "repeat"` 切 `#000570`「检测到反复调用同一个工具，已暂停。是否继续？」；③ `OpenAiLlmClient` 请求体护栏 `max_tokens=4096`、`frequency_penalty=0.3`、`presence_penalty=0.2`，服务端 400 明确不支持三键之一时自动去三键同 id 重发一次并记 `m_guardParamsAllowed=false`（之后不再带）；④ `ConnProbe` 两步探针（第一步文本、第二步带 `__desk_probe__` 工具），结果 `toolCallsSupported` -1/0/1 并持久化 `conn-state.json` 的 `toolCallsSupported`（仅已知时写 bool，旧文件缺键读 -1），文案按支持结果追加 `已支持原生函数调用` / 不支持提示（含 vLLM 启动参数） / 未知无后缀，第二步失败只记未知不判连通失败；⑤ `CommandChannel` 透出 `conv-tool-state.toolLimitReason`、`conn-check-state.toolCallsSupported`；⑥ 断言 **E81**（纯函数 + 真实扩展流式复读熔断/正常流式不误伤/伪调用一次纠偏/持续伪调用终止/误报防护/真实主窗同签名熔断+继续+不同参数 20 轮/本地假服务请求体护栏与降级一次）与 **E82**（两步探针支持/不支持/未知/草稿与持久化跨重启），E69 改不同参数并增 `rounds` 断言、E74 ④c 探针计数改 +2/+3；单测 85 passed。

关联：T-1033、REQ-1033、E81/E82、E69/E74、`features/conversation/ConversationLoopGuard.cpp`、`features/conversation/ConversationExtension.*`、`features/conversation/ToolLoopController.*`、`features/conversation/ConnProbe.*`、`integration/ConversationFormat.*`、`integration/OpenAiLlmClient.*`、`interfaces/TextCatalog.*`、`core/CommandChannel.cpp`、`ui/qml/pages/ChatPage.qml`、`ui/assets/translate.json`、`tools/test/unit_tests.cpp`、`app/selftest.cpp`、`CMakeLists.txt`、`tools/dev/assertion_registry.py`、D-117（工具循环上限前序）、D-131（system 归一化前序）、D-134（步骤时间线前序）


### D-139 空闲超时误报修复：请求完成后残留计时器假失败 + 中途停住字数错误 + id<=0 守卫 + 探针被打断卡死（2026-12-25）

> 结论：用户截图实证——对话页顶部 Qwen3 下方出现粉色错误条「模型回答中途停住了（已输出 462 字后 30 秒无新内容）。请重试。」，而当时并没有任何回复在输出（462 字是上一条已完成回复的残留）。要求先确认根因、再按方案修复且「不要引入新的问题」。根因四层（自 T-243 三段超时起就存在，非 T-1033 引入）：① `OpenAiLlmClient::onFinished()` 先停计时器再调 `onReadyRead()` 收尾解析残留行，而 `onReadyRead()` 无条件 `m_idleTimer->setInterval(kIdleMs); start();` → **每个正常结束的请求都残留一个 30 秒空闲计时器**；到点后 `m_activeId=0`、`m_reply=nullptr`，`cancel()` 因 `m_reply` 为空直接 `return`（不停表、不清 `m_fullText`），随后用残留 `m_fullText` 发 `failed(0, "中途停住（已输出 462 字…）")`；② 超时 lambda 先 `cancel()` 再判 `m_fullText.isEmpty()`：真实中途卡住时 `cancel()` 清空 `m_fullText` → 永远报「迟迟没有开始回答（等待 90 秒无响应）」，「中途停住（已输出 N 字）」只在残留状态偶然出现；另有隐患：收尾 `onReadyRead()` 再 emit `deltaReceived` 时上层（复读熔断）同步 `cancel()` 会把 `m_reply` 置空，返回 `onFinished` 后解引用崩溃；③ `requestId==0` 守卫漏洞：对话层 `onFailed` 先比探针号（默认 0）再比 active 号（默认 0），假事件 `id=0` 同时命中——探针号非 0 时漏进对话页显示粉条（即截图），探针号 0 时送进 `ConnProbe::onFailed(0,…)`（守卫 `0==0` 通过）写坏 `conn-state.json`（现场 14:55「已输出 1604 字…」、无 `toolCallsSupported` 键）；④ 启动自动探针被 `sendMessage → sendChat → cancel()` 掐断（`cancel()` disconnect reply 且 abort，不触发 finished/failed），`ConnProbe` 的 `m_connChecking/m_connCheckRequestId/m_probeStep` 永不清零（`clearRequest()` 全仓无调用）→ 卡「正在检查…」、请求号停在旧值，此后假事件全部漏进对话层。修复：① `integration/OpenAiLlmClient` 拆 `parseReadyRead(bool armIdle)`（`onReadyRead` → `parseReadyRead(true)`，`onFinished` 收尾 → `parseReadyRead(false)` 不重启空闲计时器），`onFinished` 收尾后 `if (!m_reply) return;`；超时 lambda 先快照 `id = m_activeId` 与 `produced = m_fullText.size()`、`id<=0` 直接 return，再 `cancel()` 后按快照分支（`produced==0` 首字文案 / 否则「中途停住（已输出 N 字后 M 秒无新内容）」），连接超时 lambda 同样 `id<=0` 直接 return；`cancel()` 改为**无论 `m_reply` 是否为空**先停 `m_connectTimer/m_idleTimer` 并 `resetRequestState()/m_activeId=0`，仅在有 reply 时 disconnect/abort/deleteLater；新增运行时阈值 `m_firstTokenMs/m_idleMs`（默认 `kFirstTokenMs/kIdleMs` 不变）与测试注入 `setIdleTimeoutsForTest(firstTokenMs, idleMs)`，`sendChat` 与降级重发用运行时阈值；② `ConversationLoopGuard.cpp` 的 `onDelta/onFinished` 首行加 `if (requestId <= 0) return;`，新增 `ConversationExtension::abortActiveProbe()`（转发 `m_probe->abortCheck()`）；③ `ConversationExtension.cpp` 的 `onToolCalls/onReasoning/onFailed` 首行加 `if (requestId <= 0) return;`，`dispatchChat()` 开头调 `abortActiveProbe()`，头内加测试方法 `injectFailedEventForTest(int, const QString&)`；④ `ConnProbe` 新增 `abortCheck()`（清请求号/checking/step/okAt，草稿模式回未测，不写失败不写 `conn-state.json`，emit `connCheckChanged`），`onFinished/onFailed/onToolCalls` 守卫改 `requestId <= 0 || requestId != m_connCheckRequestId`；⑤ 断言 **E83**（B 档：正常完成静置无幽灵失败、真中途卡住报「已输出 2 字」且非首字文案、首字不来报「迟迟没有开始回答」、`id=0` 注入被拒绝且不污染 `conn-state.json`、探针被打断复位且再次「测试连接」正常完成），顶部注释与日志 `E1~E83`；`tools/dev/assertion_registry.py` TRIGGERS 增 83；全范围 E1~E83 同步 README/WORKFLOW/GUIDE/PROCESS-CHECKLIST/TESTING/DELIVERY 非历史行/selftest.ps1 注释/gen-flowchart.py；单测保持 85 passed；`selftest.ps1 -Full` E1~E83 全 PASS scope=FULL。

关联：T-1034、REQ-1034、E83、`integration/OpenAiLlmClient.*`、`features/conversation/ConversationLoopGuard.cpp`、`features/conversation/ConversationExtension.*`、`features/conversation/ConnProbe.*`、`app/selftest.cpp`、`tools/dev/assertion_registry.py`、`tools/dev/gen-flowchart.py`、`tools/dev/selftest.ps1`、T-243（三段超时前序）、T-1033/D-138（两步探针与 onDelta/onFinished 拆分的紧邻前序）、D-132/D-134（对话链路相关前序）

### D-140 文档正文抽取（docx/xlsx/pptx/pdf）+ 飞书云文档/知识库正文搜索（2026-12-25）

> 结论：用户指令「文本抽取：docx、xlsx、pptx、pdf 读取正文（目前遇到这些格式只能当路径引用、无法读取正文；已单立任务排后）；云文档/知识库搜索，如果飞书有接口，看下是否能够直接匹配正文，使用正文搜索。这两一起做吧」。两件一起落地到 T-1035：**① 文档抽取**——新增 `integration/DocumentText.*`（纯 QtCore、零第三方依赖：自实现 raw-deflate inflate + ZIP EOCD/中央目录解析），docx 读 `word/document.xml`（`w:t`/`w:tab`/`w:br`/`w:cr`/`w:p`→换行/`w:tc`→制表，连续空行压缩）；xlsx 读共享字符串表 + 按 `workbook.xml.rels` 映射的各工作表（`sheetN.xml` 兜底数字排序，单元格 `t=s/inlineStr/b/默认` 四型，行换行列制表，每表前加 `【工作表：名】`）；pptx 按 `slideN.xml` 数字顺序抽文本（页间换行、每页 `【第 N 页幻灯片】`）；PDF 扫对象（`FlateDecode` 支持 zlib 头与裸流、跳过不支持的滤镜、`/Encrypt` 判加密、`ToUnicode` CMap `bfchar/bfrange` 映射、`/Font` 字典绑定、`BT/ET` 内 `Tj/TJ/Td/TD/T*/Tm/Tf` 文本提取、TJ 负字距补空格），无文本流且无字体判「无文字层（扫描件）」；错误分类如实：加密 / 扫描件无文字层 / 损坏（非 ZIP、缺关键部件、非 `%PDF`）/ ZIP64 或不支持压缩 / 旧版 `.doc/.xls/.ppt` 不支持 / 超 `maxBytes` 截断；`LocalFilesExtension::read_file` 文档分支改为真抽取（按**字符**分段 `offset/limit`，前后提示 + 越界报错 + 截断提示；参数说明改为「文本按字节，文档按字符」），`Text::Local::kDoc*` 新增 14 条文案，`kAttachDoc` 改为「正文未自动嵌入，需要内容请调用 read_file」。**② 飞书云文档/知识库正文搜索**——调研确认飞书开放平台提供 `POST /open-apis/search/v2/doc_wiki/search`（scope `search:docs:read`），`doc_filter`/`wiki_filter` 的 `only_title:false` 即按正文全文检索（返回 `res_units` 含标题/摘要/类型/链接）；新增 `integration/FeishuDocSearch.*`（纯函数：关键词抽取去触发词/引号/语气词、请求体构造、响应格式化与 `code≠0` 中文原因、高亮 `<h>/<hb>` 与 HTML 实体清洗）、`FeishuCapabilities` 增 `docsearch` 能力（scope `search:docs:read`、keywords 云文档/知识库/飞书文档、只读、无需日期区间）、`FeishuOAuthBackend` 发真实 POST（Bearer token + JSON、25s 超时），`99991672/99991679` 映射「缺权限」并给 `authHint`（在飞书开放平台开通 `search:docs:read` 并发布版本后，到设置页点「连接飞书」重新授权一次——旧令牌无此权限）；`FeishuExtension` 增 `queryCapability(..., query)` 与 `runIntent("docsearch", ...)`（缺关键词反问、失败含权限时附指引）；`ConversationExtension` 对反问文案直接回复不调模型、结果并入系统上下文；`AppCore` 飞书桥与 `CommandChannel` `feishu-query` 透传 query；`FeatureManual`/`translate.json` 同步。**验证**：E84、E85 断言通过（`selftest.ps1 -Only E84,E85` → 20 PASS / 0 FAIL），单测 98 passed，E1~E85 全量门禁绿；诚实边界：旧版 .doc/.xls/.ppt 不支持（提示另存新格式）、加密文档/扫描件无文字层/损坏如实报不猜、PDF 仅覆盖常见文本流与 ToUnicode 子集（不规范嵌入字体的 PDF 可能抽不出字）、飞书搜索需应用具备 `search:docs:read` 且重新授权。

关联：T-1035、REQ-1035、T-1001（原文本抽取延迟任务，已并入本轮并撤销）、E84/E85、E71、`integration/DocumentText.*`、`integration/FeishuDocSearch.*`、`integration/FeishuCapabilities.*`、`integration/FeishuOAuthBackend.*`、`integration/FeishuConnector.*`、`features/feishu/*`、`features/localfiles/LocalFilesExtension.cpp`、`features/conversation/ConversationExtension.*`、`features/manual/FeatureManual.*`、`core/AppCore.cpp`、`core/CommandChannel.cpp`、`interfaces/TextCatalog.*`、`ui/assets/translate.json`、`tools/test/unit_tests.cpp`、`app/selftest.cpp`、`CMakeLists.txt`、`tools/dev/assertion_registry.py`、D-119（附件与 read_file 分段）、D-92/D-97（工具与飞书能力表）、D-30（飞书消息能力推迟）


### D-141 推理型模型长任务被单轮输出上限截断修复（请求体去 max_tokens + finish_reason=length 分流 + 残缺工具调用不执行）（2026-12-25）

> 结论：用户反馈「我们做任务量比较大的任务时，会进行多次思考，中间会异常中断，我推测是模型还需要思考，但是软件自己就结束了，没有正文输出，其实对于模型来说一般都是正常的，只有在我们软件上会出现这个问题」，并附截图：对话错误条「这条通道的模型只返回了思考过程、没有返回正文，请换个模型后重试」（`Text::Llm::kReasoningOnly`）。要求详细排查原因后修复，且「不会出现类似问题就行，我们是修复问题，不要引入新的问题」。**根因（已闭环）**：① T-1033（D-138，15:15 提交 `218f1cd`）在 `OpenAiLlmClient::sendChat` 请求体加了 `max_tokens=4096`；对推理型模型（现场配置 `token-plan.cn-beijing.maas.aliyuncs.com/compatible-mode/v1` 的 `deepseek-v4.1-flash`），该参数同时限制「思考 + 正文」总输出，长任务多轮思考很容易撞到 4096 → 服务端返回 `finish_reason="length"` 并把流截断；② 全仓没有任何代码读 `finish_reason`，客户端把「被截断」当「正常结束」处理：reasoning 有增量、正文为空 → `onFinished` 的空正文分支命中 `m_sawReasoningOnly` → 抛 `kReasoningOnly`「请换个模型后重试」（与截图一致）；半截思考或正文则被当完整回复落盘；残缺的 `tool_calls` 参数还会照常被执行；③ 现场证据：`F:/DeskMateCache/Cache/conversations/sessions/a3e7f83a-….json` —— T-1033 前 message 42（14:46）`reasoning=18183` 正常返回正文，T-1033 后 message 54/59 只吐长思考或思考混入正文，message 74（16:14「了解下这个仓库内容，看有没有什么bug」）之后无 assistant 消息，message 67 用户追问「为啥没返回正文」，与 D-138 上线时间高度吻合；「只有本软件出现」因为别家客户端不强制灌 `max_tokens=4096`，模型与推理本身正常。**修复**：① 请求体移除 `max_tokens`（删 `kMaxTokens`），保留 `frequency_penalty=0.3`/`presence_penalty=0.2` 与「服务端 400 明确不支持 → 去两参数同 id 重发一次并记住」降级（`looksLikeUnsupportedGuardParam` 只认两惩罚键）；② `OpenAiLlmClient` 新增 `m_finishReason`（每轮 `resetRequestState` 清空，`parseReadyRead` 取最后一次非空值）；③ `onFinished` 判 `truncated = (m_finishReason == "length")` 并四类分流——工具调用轮且截断 → `failed(kToolCallTruncated)` 且不 emit `toolCallsReceived`（残缺参数不执行）；空正文且截断 → `kReasoningTruncated`（有思考）/ `kTruncatedEmpty`（无思考），不再叫用户「换模型」；有正文且截断 → `finished(m_fullText + "\n\n" + kTruncatedPartial)` 如实说明可能不完整；非截断空正文维持原 `kReasoningOnly`/`kNoContent`；截断时打 `qWarning` 记 reasoning/正文/工具数；④ `TextCatalog` 新增 4 条文案（`kReasoningTruncated`/`kTruncatedEmpty`/`kTruncatedPartial`/`kToolCallTruncated`）；⑤ 断言：E81 ⑦ 改判（请求体不含 `max_tokens`、两惩罚保留、降级包两者都不含）、新增 **E86**（本地假服务 7 场景：去 `max_tokens` 且带两惩罚正常回复无附加说明 / 思考被 `length` 截断报上限文案且不含「换个模型」 / 思考+`stop` 仍报 `kReasoningOnly` / 空正文+`length` 报 `kTruncatedEmpty` / 半截正文+`length` 附说明 / 残缺 `tool_calls` 不执行 / 正常 `tool_calls` 仍正常发起）；`assertion_registry.py` TRIGGERS 增 86；E1~E86 全范围同步。诚实边界：若服务端仍返回 `length`（例如模型侧另有输出上限），界面现在会如实说明「达到单轮输出上限，请把任务拆小一些再试」而不是误让用户换模型，并提示可发送「继续」。

关联：T-1036、REQ-1036、D-138（T-1033 引入 `max_tokens` 的紧邻前序）、D-139（T-1034 同文件 `onFinished` 改造前序）、E86、E81、`integration/OpenAiLlmClient.*`、`interfaces/TextCatalog.*`、`app/selftest.cpp`、`tools/dev/assertion_registry.py`、`tools/dev/selftest.ps1`、`tools/dev/gen-flowchart.py`、`docs/test/TESTING.md`、`docs/test/DELIVERY.md`、`docs/dev/IMPLICIT-CONTRACTS.md`

### D-142 本地命令与文件读取五处缺陷修复（待办提参 id / 写入文件裸文件名 / 空文件读取 / 大文档续读 / 工具压制不残留）（2026-12-28）

> 结论：用户转来其他 AI 检查出的 5 条缺陷并要求「你可以判断一下，不一定是问题，如果是问题你就按照它的描述去修复吧」。逐条核实**5 条全部是真实缺陷**并已修复。① `core/AppCore.cpp`：`complete_todo`/`remove_todo` 共用本地提参 `ctParam`，`name` 误写为字面量 `"nl"` 而 handler 读 `args["id"]`（AI 走 `paramsJson` 声明的 `id` 所以正常，本地 `/完成待办 3` 永远回「要哪一条？请先用 /查待办 看 id」）——改 `name="id"`。② `core/CapabilityBus.*`：`extractArgs` 的 `path` 只认盘符/UNC/引号，`write_file` 支持的纯文件名/相对路径提取不到 → `/写入文件 报告.txt 你好` 回「请给出文件名……」——新增 `kind="file"`（先 `pathRe` 优先；未命中时扫空白分隔 token 取第一个「含 `/`/`\` 或 主名.扩展名(扩展名首字符字母、≤12 位)」的 token，摘掉该 token 其余文本原样留给 `nl`，`1.2` 这类小数不误当文件名；`kind="path"` 的 `read_file`/`list_dir` 行为不变），`write_file` 的 `path` 改 `kind="file"`，`localToolList()` 参数提示同步区分 path/file/nl。③ `features/localfiles/LocalFilesExtension.cpp`：文本分支 `total==0 && offset==0` 时直接返回 `ok=true, result=""`（非空文件 `offset==total` 仍按越界拒绝，`offset>0` 对空文件仍 `kOffsetBeyond`）。④ 同文件文档分支：`extractDocumentText(path, suffix, 0)` 不截断（内部先构完整正文再按 `maxBytes` 裁剪，写死 256KB 只会让 `totalChars` 是截断后的长度，大文档续读永远越界；内存上限仍由 DocumentText 内部约束），`totalChars` 为完整字符数，按字符 `offset/limit` 切片（默认首段 262144 字符、`kMaxReadChunkBytes` 1M 封顶；`kDocTruncatedNote` 因 `maxBytes=0` 成死代码，常量保留未删）。⑤ `features/conversation/ConversationExtension.*`：`m_suppressTools`/`m_lastUserText`/`m_pseudoRetry` 从「纯文本+无图无附件」分支移到公共路径，在 `validateImages`/`validateAttachments`/AI 配置检查通过后按本轮 `trimmed` 重算（空文本=纯图片/附件→不压制；`isNegationOrQuery(trimmed)`），不再跨消息残留。**验证**：单测新增 3 槽（`extractArgsFileKind`/`extractArgsTodoIdKind`/`docExtractTruncateAndHeaders` 的 `maxBytes=0` 不截断）→ `unit-tests` **100 passed**；断言 **E87** 五组（待办 `/完成待办 <id>` `/删待办 <id>` 真链路、`/写入文件 e87_probe.txt 你好` 真落 `用户文件/文档/`、0 字节文件读 `ok` 与 `offset=1` 越界、300014 字符 docx 默认读 262144 字符 + `offset=262144` 续读到 `E87_TAIL_MARKER`、隔离实例询问句→带附件/纯附件/普通文本 tools 均含 `list_dir`）；`assertion_registry.py` TRIGGERS 增 87；E1~E87 全范围同步；门槛 `selftest.ps1 -Full` E1~E87 全 PASS、`sp.py preflight` 全绿。诚实边界：文档仍整体读入内存后切片（受 DocumentText 64MB 读盘/ZIP 解压上限约束），超大文档（数百 MB）不做流式抽取；`kind="file"` 按空白分词，文件名内含空格须用引号包裹（`"带 空格.txt" 内容` 走 `pathRe`）。

关联：T-1037、REQ-1037、E87、`core/AppCore.cpp`、`core/CapabilityBus.*`、`features/localfiles/LocalFilesExtension.cpp`、`features/conversation/ConversationExtension.*`、`tools/test/unit_tests.cpp`、`app/selftest.cpp`、`tools/dev/assertion_registry.py`、D-140（T-1035 文档抽取分段续读的紧邻前序，本轮修其 256KB 上限缺陷）、D-141（T-1036 同批登记）

### D-143 上下文治理／错误分型／工具循环哨兵／每日工作简报四项立项（2026-12-30）

> 结论：用户拍板四项一起做——原话「上下文治理 + 错误分型，这两个进行开发吧，错误分型你需要先给我需求，我确认清单 ok 的话你再进行开发」，随后追加「工具循环哨兵…每日工作简报…这两个也添加一下」。**① 上下文治理（T-1038，用户已授权直接开发）**：新增纯函数单元 `integration/ContextBudget.*`（零 I/O、只依赖 `ChatMessage` 与文案 key），默认预算历史 20 条 / 总字符 12000 / 单条上限 3000 字符 / 摘要 1200 字符（每条 ≤120 字符），**最近一条消息硬性豁免**（保住 E71 的附件 64KB 注入），被丢弃的较早消息压成本地规则摘要（`用户: …` / `助手: …` 单行前缀，从最近被丢弃者往回取），以「更早对话已省略 N 条」说明并入首条系统消息，出站仍恰好一条系统消息置顶；`ConversationExtension::buildContext()` 只改调用点（文件距 1000 行上限仅余 29 行）；不调模型生成摘要、不落盘缓存；新增新断言 与单测 8 槽，E69/E71 不回归。**② 错误分型（T-1039，先出需求清单待确认再开发）**：需求单 §4 已列 16 类分类清单（类别枚举 / 判据 / 主提示 / 可操作建议）——域名解析失败（HostNotFound）、连接被拒（ConnectionRefused）、连接中断（RemoteHostClosed/TemporaryNetworkFailure）、SSL 握手失败、连接超时、首字无响应（文案迁 key）、中途停住（文案迁 key）、鉴权 401/403、地址或模型名 404、上下文过长（400 + context_length_exceeded/maximum context length/too many tokens/prompt is too long/reduce the length 等）、请求过频 429、额度或限流 402/FREE_LIMIT/AccountQuotaExceeded（保留等待秒数冷却）、服务端 5xx、其它 4xx、输出截断四类、空回复与工具调用异常；`OpenAiLlmClient` 把 `QNetworkReply::NetworkError` 传入分类函数；限流冷却解除对「频率限制」字符串匹配的耦合；`lastError` 纯文本契约保留、错误条增一行建议文本不增按钮；既有单测 `llmErrorCodes`/`llmErrorFreeLimit`/`llmRetryAfterParse` 与断言 E83/E86/E75 的文案关键词保持兼容。**③ 工具循环哨兵（T-1040）**：把 T-1033~T-1037 修过的五类模型异常固化成九行回归矩阵（流式复读/伪工具调用/同签名重复/工具轮次上限/请求体参数降级/原生函数调用探针/空闲超时误报三态/推理截断四类/工具压制残留，逐行给触发条件、守卫点、已有断言 E69/E81/E82/E83/E86/E87，列出缺口）并新增一条聚合自检断言一次跑完最小复现，不改任何产品行为；载体拟 `docs/test/` 独立文档。**④ 每日工作简报（T-1041）**：候选 R-140 + R-154 + R-141，新 `features/briefing/` + 合成纯函数，调度器每天默认 09:00（可开关可设时间），四块：昨日完成（本地待办完成 + 昨日对话统计）、今日待办（本地 + 飞书待办）、今日日程（飞书日历）、未读飞书消息摘要——**该块当前无数据源**（飞书能力表仅考勤/待办/日历/云文档搜索四项，未读消息需消息读取权限，见待您处理 #11），首版如实显示「未接入（需开通飞书消息读取权限）」；气泡 + 一页卡片，同日去重落保存根；默认时间/补发策略/卡片落点/未读权限四项待拍板。**本轮只落需求单与任务卡（提出），未改任何产品代码**；`docs/todo/待您处理.md` 余量仅 1 行，本次不动。

关联：T-1038、T-1039、T-1040、T-1041、REQ-1038、REQ-1039、REQ-1040、REQ-1041、REQ-1030（工具输出预算，衔接不阻塞）、`integration/ContextBudget.*`、`integration/ConversationFormat.*`、`integration/LlmErrorText.*`、`integration/OpenAiLlmClient.*`、`features/conversation/ConversationExtension.*`、`features/conversation/ToolLoopController.cpp`、`interfaces/TextCatalog.*`、`features/briefing/*`、`integration/IScheduler.h`、`docs/test/TESTING.md`、`docs/test/DELIVERY.md`、`tools/dev/assertion_registry.py`、D-138/D-139/D-141（T-1033/T-1034/T-1036 模型异常守卫前序）、D-140（T-1035 前序）、D-142（T-1037 前序）、D-136（REQ-1030 输出预算来源）
