#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""从项目数据源生成两份面向用户的 HTML 文档（D-16）。

  功能介绍.html   ← docs/test/DELIVERY.md（交付项与状态）+ 本文件的功能说明映射表
  需求路线图.html ← docs/dev/TASKS.md（任务与状态）+ docs/dev/ROADMAP.md（里程碑）

为什么是"生成"而不是手写 HTML：
  用户要求这两份文档"有新增需要实时维护"。手写的静态文件靠记忆更新必然遗漏（D-15 教训），
  因此改为从单一事实源生成——数据源一变，重跑脚本即可；selftest.ps1 与提交门禁会检查
  "数据源变了但 HTML 没重新生成"的情况并拒绝提交。

用法：python tools/dev/gen-html-docs.py [--check]
  无参数：生成并写入两份 HTML
  --check：只比对，若 HTML 与数据源不一致则退出码 1（供提交门禁调用）
"""
import html
import os
import re
import sys

# 同目录工具：未知参数直接报错，不再静默忽略（T-266 / D-48）
import _cliargs

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "lib"))
from repokit import ROOT
DELIVERY = os.path.join(ROOT, "docs", "test", "DELIVERY.md")
TASKS = os.path.join(ROOT, "docs", "dev", "TASKS.md")
ROADMAP = os.path.join(ROOT, "docs", "dev", "ROADMAP.md")
FEATURES_HTML = os.path.join(ROOT, "功能介绍.html")
ROADMAP_HTML = os.path.join(ROOT, "需求路线图.html")

# ---- 用户视角的功能说明（展示层文案；状态从 DELIVERY.md 实时读取，不在这里写死）----
# key = DELIVERY.md 中的功能 ID；value = (分组, 一句话说明, 怎么用)
#
# ⚠ **ID 必须与 DELIVERY.md 的真实行对应**（T-291）。
# 这里曾经是整块宠物时代的文案，而 DELIVERY.md 在 T-288 已经重写成了主窗形态，
# 于是同一个 ID 在两边指的不是一件事，页面上会出现"安上了别人名字的绿勾"。
# `--check` 只比对"HTML 是否由脚本现算得到"，文案错了它照样算"一致"——
# **门禁能保证产物同源，不能保证源头写的是实话**，所以每条都标注所属 DELIVERY 节。
#
# ⚠ **只写结果性与当前状态**（D-96 规则2，check-doc-rules R2 门禁强制）：
# 不写"删除了什么/尚未迁入/原来是怎样/免费通道"等历史与变更过程内容——
# 读者要的是"现在能做什么、怎么用"，变更过程属于 TASKS/DIRECTIVES 的职责。
# 已下线能力**整条不列**（不是标灰划线），避免读者在路线图上等一个不会来的功能。
FEATURE_GROUPS = [
    ("主窗", "一个常驻窗口的桌面办公助手", [
        ("A1", "默认 980×680", "打开就是 980×680，占屏幕不大不小；最小 760×520 仍能完整显示左侧导航和内容区", "—"), ("A2", "统一的视觉基调", "背景、字号、圆角走同一套设计令牌，改一处全局生效", "—"), ("A3", "四页内容区完整", "对话 / 待办 / 功能 / 设置四页切换后内容完整，没有空白和裁切", "点左侧导航切换"), ("A4", "提醒横幅不被裁切", "到点提醒的横幅贴在内容区顶部，标题、按钮完整，也不压住左边导航", "有待办到点时自动出现"), ("A5", "关闭只是收起来", "点右上角关闭，窗口收进托盘、程序还在；点托盘图标唤回", "点关闭 → 点托盘图标"), ]), ("托盘驻留", "收起来之后它还在，随时能叫回来", [
        ("B1", "托盘里有它", "启动后系统托盘出现 DeskMate 图标，任务栏里不占位置", "看屏幕右下角"), ("B2", "悬停显示名字", "鼠标停在托盘图标上，提示文字就是 DeskMate", "鼠标悬停托盘图标"), ("B3", "图标不是白板", "exe 内嵌品牌图标，不显示成 Windows 默认空白方块", "—"), ("B4", "收放自如", "收进托盘再点回来，窗口位置和当前页都还在", "点托盘图标"), ("B5", "开机自启", "可选开关；打开后开机自动出现，关掉即移除自启项，始终只有一份", "设置页 → 开机自启"), ]), ("窗口交互", "它怎么响应你", [
        ("C1", "左侧四项导航", "对话 / 待办 / 功能 / 设置，点哪项切哪页；默认停在对话", "点左侧导航"), ("C2", "切页真的生效", "切到待办、功能、设置后，内容区确实换成对应页面，不是只高亮导航", "点左侧导航"), ("C3", "乱传页名不会白屏", "程序内部传了不存在的页名时，保持当前页并记一条告警，内容区不会变空白", "—"), ("C4", "不认识就说不认识", "收到不认识的命令时如实回「失败」并带上命令名，不假装成功", "—"), ("C5", "退出就真的退出", "托盘菜单点退出，进程完全结束、退出码 0，无后台残留", "托盘右键 → 退出"), ]), ("设置页", "偏好集中在一页里", [
        ("D1", "设置是主窗的一页", "左侧导航第四项，所有偏好在这一页集中管理", "点左侧导航「设置」"), ("D2", "两个行为开关", "任务完成系统通知 / 开机自启，各自独立、改完即存", "设置页 → 行为"), ("D3", "一键恢复默认", "把所有设置重置回初始状态，磁盘上不留旧值", "设置页 → 恢复默认"), ("D4", "AI 接口配置", "设置页「AI 模型」分类点「编辑」开子窗口：地址 / 模型 / 密钥填齐点保存才生效；「测试连接」真发一次最小请求并显示结果与时间；密钥只存凭据管理器", "设置页 → AI 模型 → 编辑"), ("D5", "飞书接入", "填 App ID / Secret → 连接 → 浏览器完成授权。查不到时区分「没填凭证」「没授权」「网络问题」；查考勤没说日期会先问「查哪几天？」，「上周五」这类说法也认得", "设置页 → 飞书连接"), ("D6", "本地路径可配", "保存路径与规则目录在设置页「存储与路径」分类改，点「更改」在子窗口里编辑、保存才生效、可恢复默认；改保存路径后已有内容后台自动迁移；默认在用户 AppData 下的 DeskMate 与 DeskMateRule", "设置页 → 存储与路径 → 更改"), ("D7", "设置页左分类+行式", "设置页左侧分类导航（通用/AI 模型/飞书/联网与搜索/存储与路径/关于），分组标签常显不折叠、分类一眼全见；每次打开回到第一个分类（通用）；右侧行式设置项，一屏看清一类，不再一功能一张大卡", "设置页 → 左栏分类"), ("D8", "编辑进子窗口", "AI 接口/飞书/搜索服务/站点令牌/路径的编辑在居中子窗口里进行：草稿不即时落盘，点保存才生效，取消/Esc 丢弃；测试连接与必填校验在子窗口内；开关行仍即点即存", "设置页 → 值行「编辑/更改/配置」"), ("D9", "设置项搜得到", "设置页左栏顶部搜索框，按标题/描述/分类名过滤，命中高亮，无命中给空态；清空恢复", "设置页 → 搜索设置项"), ("D10", "用户文件与程序数据分开存", "你让助手写的文件固定落在保存路径下的「用户文件」文件夹里，与程序自己的会话/设置/日志分开；该文件夹内按类别自动分文件夹（文档/表格/图片/代码/数据/其他），不平铺", "对话页说「把总结写成 报告.md」"), ]), ("AI 对话", "点开就能直接问它", [
        ("J1", "流式回复", "回复一个字一个字地出现，不用等整段生成完；生成中可随时停", "对话页输入 → Enter"), ("J2", "用你自己的 AI 接口", "设置页填地址 / 模型 / 密钥三项即可对话（OpenAI 兼容）。密钥只存 Windows 凭据管理器，不落明文", "设置页 → AI 对话接口 → 填三项"), ("J3", "对话页交互齐全", "消息列表 + 多行输入（Enter 发送 / Shift+Enter 换行）+ 发送/停止 + Ctrl+V 贴图或把本地文件/文件夹拖进对话页（最多 10 张图片、20 个附件，待发区可单个移除）+ 一键回到最新 + 右键清空/复制 + 消息可拖选复制 + 消息时间角标（今日 HH:mm，昨天「昨天 HH:mm」，更早「M月d日 HH:mm」，跨年「yyyy年M月d日 HH:mm」）", "左侧导航「对话」"), ("J5", "对话历史留得住", "最近 500 条消息存本地，重启后对话页恢复历史；打开对话页只渲染最近 30 条，上滑到顶自动加载更早的 25 条（带加载提示），长历史也流畅", "—"), ("J15", "听得懂相似说法", "「读一下 / 打开 / 看看 / 瞧一眼 这个文件」都能命中同一个能力；说「我不想读文件」「读取文件是什么意思」不会被当成执行指令", "对话页直接说"), ("J16", "接上下文", "「再读一遍」「换另一个文件」承接上一轮的能力与参数，不用重复说全", "对话页接着说"), ("J17", "越用越准", "确认过的说法记在本机学习表里，下次同表述直接命中；说「不对」即纠正。学习表只存本地", "对话页正常用即可"), ("J18", "不确定就给候选", "没听懂时列出最接近的技能与真实示例，而不是瞎执行；输入 / 可看全部技能", "对话页输入 /"), ("J46", "通用词不乱触发", "「我今天的任务好多」「看看这天气」「帮我写一首诗」这类闲聊不会被当成执行指令；「别/不要/不用」后接动作才拦，「别人发的文件」「不用谢」不误拦；命令打错一两个字（如 /读一下文件）会问「你是想 /读取文件 吗」而不是直接报错", "对话页直接说"), ("J47", "换个说法也认得", "确认过的说法记在本机学习表（存你配置的保存路径），换个路径/数字的同模式新句也直接命中；有 AI 时「再查一遍」同样承接上一轮，不用重复说全；接口限流冷却时新消息先给提示不空等；切换会话不丢学习记录", "对话页正常用即可"), ("J48", "对话就能检索，不用背命令", "「查询下，客户端设计文档」直接搜你配了令牌的站点（配了多个就逐站搜、按站标注合并），不用给域名；「我有什么任务」「待办」「搜索 夸克」直接执行不摆菜单；「查看我们本地有哪些仓库」直接列目录，没给路径就列用户文件目录；命令打错字但带了参数也按纠正后的命令执行；拿不准时给你一句可直接回复的话，输入 / 只是查看能力清单", "对话页直接说"), ("J49", "写的文件自动归类", "让助手写文件时只给文件名，它存到保存路径下的用户文件目录并按类别分文件夹：报告.md 进文档、清单.csv 进表格、配置.json 进数据……与程序数据分开存放、也不平铺；你自己带子目录的路径它尊重你的结构", "对话页说「把总结写成 报告.md」"), ]), ("本地技能（无需配置 AI）", "没配 AI 也能用的确定性能力", [
        ("J19", "读取本地文件", "读取文本文件内容（单次 256KB 软上限，可用 offset/limit 分段续读、单次最大 1MB，带偏移与剩余提示），以及 docx / xlsx / pptx / pdf 的正文（Word 段落与制表、Excel 按工作表行列、PPT 按页、PDF 文字层；按字符 offset/limit 续读）；路径不存在、是二进制都如实报错，不编造内容；旧格式 .doc/.xls/.ppt、加密文档、扫描件 PDF、损坏文件都直接说明原因", "输入 /读取文件 + 路径"), ("J20", "列出目录", "列出目录下的文件与子目录（最多 200 条）", "输入 /列出目录 + 路径"), ("J21", "设提醒", "按自然语言建待办提醒（如「明天九点 交周报」）；缺时间会先问，不自己假设", "输入 /设提醒 + 事由时间"), ("J22", "查任务", "列出当前跟踪的任务与进度，程序直接列、不经模型转述", "输入 /查任务"), ("J23", "/命令是独立标签", "选中技能后命令词变成一枚橙色标签：整体删除、参数区有占位提示、缺必填参数会标黄提示；菜单里每条技能带说明与真实示例", "对话页输入 / → 选一条"), ("J31", "写入本地文件", "把文本写入文件：给文件名就存到保存路径下的用户文件目录并按类别分文件夹（目录不存在自动创建），带子目录的相对路径存到用户文件目录下对应子目录，给绝对路径就存到指定位置；写没写成直接回执", "输入 /写入文件 + 文件名"), ("J32", "按文件名找规则文件", "工时口径等业务规则放在规则目录里，说「按规则算工时」它先按文件名匹配规则文件、再读取解析，不凭记忆假设口径；没匹配到如实告诉你", "对话页说「按规则算工时」"), ]), ("办公助手", "它不只是聊天", [
        ("J25", "待办能查能完成能删", "对话里可以查全部待办、把某条标完成、删掉某条，也可用 /查待办、/完成待办、/删待办", "对话页说「我有哪些待办」"), ("F1", "问它任务进度", "对话里问「我有什么任务」可查真实任务，程序直接列出、不经模型转述", "对话页问「我有什么任务」"), ("F2", "两次刷新之内跟上", "进度文件一变，2 秒内反映到界面", "—"), ("F3", "任务完成通知", "待办完成 / WorkBuddy 任务完成时弹系统通知；设置页「任务通知」开关可关闭", "设置页 → 任务通知"), ("F5", "读不到进度就查数据库", "没有进度文件时退回读 SQLite 快照，尽量不给空界面", "—"), ("I8", "到点提醒你", "待办到点弹提醒；重启后未到期的待办不丢", "待办页新增，或直接对它说"), ("I11", "说不清楚它会问", "「提醒我喝水」这种缺时间的会反问「什么时候」，不自己猜一个时间去建", "对话页说「提醒我…」"), ("J33", "业务规则不硬编码", "工时口径等规则放在规则目录的文件里，它按文件名找到规则、读取后严格按规则算，不凭记忆假设一套口径；规则文件由你放入目录", "规则目录放规则文件 → 对话页说「按规则算工时」"), ]), ("飞书与查询", "把飞书上的事拿到这里问", [
        ("I9", "连上飞书并查询", "连上后可直接问考勤、待办、日程，也能按正文关键词搜索云文档和知识库（返回标题、类型、链接与摘要）；没连上时明确拒绝，而不是回「没查到数据」让你以为真没有。查考勤缺日期会先反问，单日优先于整周", "设置页 → 飞书连接"), ("I10", "不乱猜你的意思", "说「连接」不会被当成要连飞书，说「我今天的任务好多」也不会被拽去查飞书——必须真的提到飞书", "—"), ("J28", "给链接就能读网页", "把 http/https 网页链接发给它，直接抓正文交给 AI 分析。全网开关开→任意公网可读；关→只读你配了令牌的站点；登录墙/空壳页/断网如实报，不编内容；内网/本机 IP 拒绝防 SSRF", "对话页发链接（开全网开关读任意公网）"), ("J29", "全网开关决定查询范围", "对话页输入框内联网按钮（默认关）：关→只在你配置的地方查（已配令牌站点/规则目录/飞书/本地文件）；开→按路由规则走全网搜/任意网页。不需要白名单/每日限额", "对话页输入框内联网按钮"), ("J30", "配个令牌就能读内网站", "需登录的站点，按域名配一个令牌即可读取；令牌分只读/只写，只存 Windows 凭据管理器，不落明文；特殊站点的读取 API 模板/检索模板/站点协议写在规则目录的「站点模板规则.md」里（每次启动读取），界面只配令牌，产品不绑定任何具体站点", "设置页 → 站点访问令牌"), ("J34", "按关键词搜站点文档", "给站点配好只读令牌后，直接说「在某站点找某文档」，它先按关键词搜出候选页面、再读最相关那篇的正文，不用你每次贴链接（默认就能搜，特殊站点在规则目录「站点模板规则.md」里配检索模板覆盖）；任意支持搜索接口的站点同法适配", "设置页 → 站点令牌配只读令牌 → 对话页说「在 wiki.example.com 找客户配置」"), ("J35", "它知道你配了什么", "对话时程序把你已配的站点令牌、规则目录、飞书状态实时告诉 AI，它据此选能力，不会再说「你没有配置/没有权限」；只告诉元数据，绝不泄露令牌值", "—"), ("J36", "不给链接也能全网搜", "开启全网开关后，接入免费搜索服务（每月 1500 次免费额度），直接说「搜一下某事」就能查全网实时信息，返回标题+链接再读正文；搜索 Key 在设置页填一次，只存 Windows 凭据管理器。会分清全网搜/站内搜/先站内后站外/查AI，内部资料不拿全网搜冒充", "设置页 → 搜索服务 → 填 Key → 开全网开关 → 对话页说「搜一下…」"), ("J27", "直接说需求就行", "不用先选技能。把要做的事说清楚，它自己选对应能力并执行；输入 / 只是浏览有哪些能力、看真实示例", "对话页直接描述需求"), ("J24", "飞书数据直查", "授权一次后，对话里直接问考勤打卡 / 待办 / 日程，或输入 /查飞书。数据由程序直接列出，不经模型转述；未授权时给设置页引导，不编数据", "设置页授权 → 对话页问「本月考勤」"), ("J26", "取不到的天会明说", "飞书考勤接口当天数据尚未同步，只能查到昨天。查「本月」时它会把区间收到可查范围，并明确告诉你哪几天取不到、请当缺失区间，不会默默少算", "—"), ("J37", "查询时界面不卡", "抓网页、搜站点、全网搜、查飞书这些联网操作都在后台线程跑，发消息查询时界面照样流畅——能滚动、能点停止、能切页，不会像之前那样卡住几十秒动不了", "对话页直接问即可"), ("J38", "数据全在自己地盘", "设置、对话、待办、学习表、连接状态、日志、贴图、缓存全存在你设置页配的保存路径里（默认在系统应用数据目录的 DeskMate 文件夹），不再和 WorkBuddy 共用目录、不再用宠物旧文件名；旧数据第一次启动在后台自动搬过去（不卡界面），搬完旧路径内容清理、成功给提示；改了保存路径后已有内容后台自动迁到新目录、迁完旧路径清理，之后的新内容也存新目录", "设置页 → 保存路径"), ("J14", "功能手册", "按用途分五类列出每条能力能怎么说（待办提醒 / 本地文件 / 飞书办公 / 任务进度 / 网页读取），新增能力自动归入对应分类。示例与程序认的说法同源，教的就能用", "左侧导航 → 功能"),
        ("J39", "模型回复按 Markdown 排版", "对话里模型回复的标题、列表、表格、代码块、引用和链接都按排版样式显示，链接可点开；代码与原始 HTML 只按文字显示、不执行，图片以占位提示呈现；复制或继续发给模型仍是原文", "对话页直接问即可"),
        ("J40", "站点令牌识别更省心、搜索更干净", "站点配令牌时填成完整网址（带 http/https 与尾部斜杠）也能识别；已有的站点配置与令牌自动迁到规范域名，不用重新配置。站内搜索直接返回干净的标题、链接、摘要候选清单；读正文支持按页面链接里的查询参数（如 `{param:pageId}`）套规则目录「站点模板规则.md」里为该域名配置的「读取 API 模板」；配了令牌但网页本身仍要求登录时，会提示你在规则目录「站点模板规则.md」里配置「读取 API 模板」走接口读正文", "设置页 → 站点访问令牌配令牌 + 规则目录「站点模板规则.md」配模板"), ("J41", "模板写在规则目录，界面只配令牌", "新站点接入只需在设置页「站点令牌」配令牌；读取 API 模板、检索模板、站点协议统一写在规则目录的「站点模板规则.md」里（文件头部注释说明作用，配置为 JSON，支持注释与 json 围栏），程序每次启动读取、改完文件自动生效。规则目录配了对应模板就能读正文、按检索模板搜；没配模板只配了令牌时，读网页撞登录墙如实提示并引导，站内检索走内置默认模板", "规则目录 → 站点模板规则.md"), ("J42", "对话页长历史不卡、消息按天分隔", "对话页每次打开/切回都在最新消息（底部），右侧滚动条始终可见；历史很长也只渲染最近 30 条，上滑到顶自动加载更早的 25 条并给提示，滚动位置不跳；消息按天分隔（今天/昨天/日期）、每条显示时间 HH:mm；模型这一轮的思考过程和工具调用步骤以折叠卡片显示在回复下方（成功/失败标记）", "对话页正常用即可"), ("J43", "对话页搜得到、加载提示不碍眼、切页不卡", "对话页右上角「更多」（三点）→「搜索」打开独立搜索窗口：输入关键词和/或起止日期就能搜全部历史，每条结果带摘要与时间，点一条就关掉窗口并定位高亮那条消息；「上滑加载更早消息」的提示只在真正加载时才出现，加载完就消失；从别的页切回对话页不再卡一下，输入框里的草稿还在；AI 一次任务可连续调用工具 20 轮，到上限会停下来问您是否继续（继续就接着用已查到的结果，停止就把已经查到的直接给您）", "对话页右上角「更多」→「搜索」；对话页直接问即可"), ("J44", "多个会话分开聊，互不串味", "对话页右上角「更多」（三点）→「会话列表」，左侧滑出会话面板，不占常驻空间：顶部「新建会话」+ 搜索框 + 会话列表（标题、最近时间、条数，当前会话高亮并标「当前」）；每个会话可重命名、可删除（删除前确认，提示消息条数不可恢复）；点一条就切过去并收起面板；搜索同时匹配标题和消息内容（不分大小写），结果带命中数与摘要，点结果切到那个会话并定位到命中的那条消息；旧版单个会话的历史首次启动自动变成「默认会话」，一条不丢；只常驻会话目录，消息正文按会话分开存、用到才读，切换/搜索不会把别的会话正文都占在内存里；各会话上下文、分页窗口、搜索高亮与工具上限提示互不影响，正在生成时切走会保留已生成的部分并停下", "对话页右上角「更多」→「会话列表」"), ("J45", "拖文件进对话就能聊、图片最多 10 张", "把本地文件或文件夹拖进对话页，或粘贴图片，都会进待发区：图片最多 10 张直接发给 AI；文本/代码类文件发送时内容随消息带给 AI（单文件 64KB 上限，超出会标已截断并提示续读）；文件夹只作路径引用（提示用列出目录看第一层，不自动展开）；docx/xlsx/pptx/pdf 等只把路径引用显示在消息气泡上，模型想读时如实说这类格式读不了；带附件的消息不会走本地意图匹配，直接发给模型。气泡时间角标：今日只显 HH:mm，昨天显「昨天 HH:mm」，同年更早「M月d日 HH:mm」，跨年「yyyy年M月d日 HH:mm」", "把文件或文件夹拖到对话页 / 对话页粘贴图片")]), ("工程", "看不见但重要的部分", [
        ("G1", "两套构建都能用", "Ninja 和 VS2019 的 sln 都能构建，换台机器不至于卡在环境上", "—"), ("G2", "逻辑在 C++、界面在 QML", "QML 只负责画和绑定，不藏业务规则，界面改版不会顺手改坏逻辑", "—"), ("G3", "不会开出第二个", "已在跑时再启动一次，新进程把旧窗口叫到前面然后自己退出", "重复双击图标"), ("G4", "第一次打开有引导", "首次启动给一段引导，告诉你从哪开始", "—"), ("F6", "任务联动可拆卸", "WorkBuddy 联动是独立模块，拿掉它本体照常工作", "—"), ("G28", "产品不绑定任何站点", "工程里没有任何具体站点名；站点 API 映射只在规则目录的「站点模板规则.md」里由你配置，令牌分只读/只写，抓取只用只读令牌", "—"), ("G27", "网络出口有门禁", "新增联网能力必须经过安全闸门（http/https 协议校验+内网/本机 IP 拒绝防 SSRF），绕过闸门的代码提交时直接被拦", "—"), ("G25", "取数结果不糊你一脸", "读文件、查飞书这类取数操作，原始数据是给 AI 分析的素材，不会把 JSON 或整张原始表贴给你；建/完成/删这类动作则直接回执确定结果。这条分界由提交门禁强制", "—"), ("G24", "新功能必须让 AI 看得见", "新增能力必须注册成可调用工具，否则提交时门禁直接拦下——避免出现「功能做了但 AI 说没有这个工具」", "—"), ("G22", "新增能力有门禁", "新增技能必须声明同义说法与真实示例、必须走命令标签，门禁在提交时机械拦截，保证扩展不走样", "—"), ("G29", "隐私信息零入库", "token、密钥这类凭据只存 Windows 凭据管理器；代码、测试、文档里出现凭据形态串，提交门禁直接拦下", "—"), ("G30", "能力路由有规则有门禁", "用户一句话该走哪个能力按固定优先级（你自己配的规则/令牌优先）；新增能力必须补路由表，否则提交被拒", "—"), ("G31", "全网开关+安全闸门", "全网开关（默认关）决定查询范围：关→只在配置的地方查，开→任意公网/全网搜；去白名单/每日限额；http/https 协议校验+内网/本机 IP 拒绝防 SSRF 恒在，新联网出口仍须经安全闸门门禁", "—"), ("G32", "查询在后台线程跑", "联网工具一律在后台 worker 线程执行，界面线程只负责发起和收结果，查询期间窗口不冻结；配置/凭据/待办等共享数据有锁保护，多线程访问不打架", "—"), ("G33", "存储收口有门禁", "运行时文件一律进你配置的保存路径，代码里再想往外部目录（WorkBuddy 目录/系统临时目录）写，提交门禁直接拦下；密钥/token 仍只存 Windows 凭据管理器加密保存", "—"), ("G34", "界面文案统一走文案表", "界面上的按钮、提示、占位等文字统一从文案表按编号读取，改文案只改一处；界面代码里再写死中文文案，提交门禁直接拦下——新增文案也必须走编号", "—"),
        ("G35", "技能菜单固定高度可滚动", "/ 技能菜单最多显示 6 行，其余条目在菜单内滚动查看，键盘上下选择自动滚到可见条目；技能不足 6 条时不出现滚动条", "—"), ("G49", "意图匹配规则有门禁", "意图匹配的唯一维护文档常驻开发目录（永不归档）；新增技能同义词必须 ≥2 字（单字通用词误匹配面大），违反在提交时直接被拦；后期拓展意图能力都按这份文档的规则做", "—"), ("G51", "便捷性不回归有断言守", "整句式短表述（我有什么任务/待办/搜索 X）必须直达执行、动词+名词让名词选工具、检索/列目录缺参用已配站点/用户文件目录兜底、澄清给可直接回复的话术——这些便捷性判进程内断言（E76）守，改匹配算法时不许把「对话就能用」改回「摆菜单」", "—"), ("G52", "用户文件分类有断言守", "用户文件目录固定为保存路径下的「用户文件」、与程序数据区分且不设配置项（设置页存储分类只有保存路径/规则目录两行），write_file 六类分组不平铺、子目录尊重/绝对原样/.. 逃逸拒——进程内断言（E77）守，改存储链路时不许把用户文件写回程序数据根或平铺", "—"), ("G53", "检查工具自身不重复造轮子", "门禁脚本里重复的仓库定位/文件读取/表格切分/报告输出收口到一份共享库，改一处全体生效；所有检查的判定结果与收口前逐行一致，行为零变化", "—"), ("G54", "自建模型也能正常对话", "出站消息里的系统提示统一合并成一条放在最前面，严格校验消息顺序的自建模型服务（如 vLLM 部署的 Qwen3）也能正常对话，不再报「连接模型服务失败」；飞书查询的上下文仍完整带给模型", "—"),
        ("G55", "思考再多也不挤走输入框", "模型边想边答时，思考内容折叠进限高可滚的「思考中」面板（点标题可收起），正文单独流式显示，流式区整体限高可滚；长思考不再铺满整页、输入框始终可见，回复结束后思考归入「思考过程」折叠卡片、正文只留答案", "—"),
        ("G56", "产品目录干净了", "构建输出分层：产品运行目录只放 DeskMate.exe 与 Qt 运行库，测试与工具程序统一收在 tools 子目录；构建失败时能直接看到真实编译错误，安装包也不会再误带测试程序", "—"),
        ("G57", "思考过程按步骤看", "模型每轮思考、每次工具调用都是一步独立步骤，带用时（秒）：进行中自动展开、完成折一行、正文出现后整组收起为「思考过程 · N 步」；点任意一步可看完整内容，手动展开本轮内不会被折叠抢回去。历史会话的折叠卡片与流式时是同一套步骤，旧消息也能看到思考与工具步骤", "—"),  ("G58", "对话不会卡在死循环里", "模型反复吐同一段话会自动中断并说明原因；模型把工具调用写成普通文字时会自动纠正一次，仍不改则提示服务端开启原生函数调用；同一个工具同样参数连续第 3 次会暂停问您是否继续；请求体自动带通用护栏参数、服务端不支持时自动降级；设置页「测试连接」会告知模型是否支持原生函数调用", "—"), ("G59", "回答完整后保持安静", "回复完整显示后界面一直安静，不会过半分钟凭空冒出「回答中途停住」的错误提示；模型真的中途停住时，提示里的「已输出 N 字」是这条回复真实的字数，首字迟迟不来则提示等待无响应；「测试连接」检查期间你直接发消息也能正常对话，并且之后仍可继续检查连接", "—"),
        ("G60", "办公文档能直接读正文", "把 docx / xlsx / pptx / pdf 交给它就能读到里面的文字：Word 按段落、Excel 按工作表分行列、PPT 按页、PDF 读文字层；长文档按字数分段续读、有前后提示。旧格式 .doc/.xls/.ppt、带密码的加密文档、没有文字层的扫描件、损坏文件都会直接说明原因，不编造内容", "输入 /读取文件 + 路径"),
        ("G61", "按正文搜飞书云文档和知识库", "在对话里说「搜一下飞书云文档 季度总结」「在知识库找报销制度」，按正文内容（不只标题）搜索，返回标题、类型、链接和摘要；只说「搜云文档」没给关键词时会先问你要搜什么。应用没开通搜索权限时会告诉你去飞书后台开通哪项权限并重新连接一次", "对话页说「搜一下飞书云文档 …」"),
        ("G62", "长任务思考不会被自己掐断", "模型处理长任务需要多轮思考时，不再因为程序自带的单轮字数上限被中途截断，能想完再答。如果模型服务端真的达到了单轮输出上限，界面会如实说明「达到单轮输出上限、请把任务拆小一些再试」并提示可以发送「继续」，而不会让你换模型；被截断的半截回答会附带「可能不完整」说明，不完整的工具调用会被取消而不是照常执行", "—"),
        ("G63", "本地命令与文件读取都顺手了", "「/完成待办」「/删待办」本地命令真正生效；「/写入文件 报告.txt 你好」可以直接写文件名（自动存到默认的用户文件目录，也支持相对路径和绝对路径，带空格的文件名用引号包起来）；读取 0 字节的空文本文件返回空内容而不是报错；超过 256KB 的 Word/Excel/PPT/PDF 文档能按 offset 一段段续读到结尾，而不是读到 256KB 就说到头；在问过「这个是什么意思」之后再发图片或附件，工具也不会突然全部不可用", "输入 /写入文件 报告.txt 你好 或 /完成待办 1"),
        ("G64", "长对话不再越聊越长", "聊到几十轮后，发给模型的历史会自动控制在一个合理大小：较早的消息压成一段简短摘要（写明「较早 N 条已省略」）并进系统提示，模型仍知道前面聊过什么；你最新发的这条消息（含拖入的附件和长文本）永远完整送出、不被裁剪；摘要只取最近被省略的若干条，写不下就少写，不会悄悄丢掉线索", "自动生效（每次发消息时）"),
        ("G65", "报错说清原因，下一步照着做", "模型请求失败不再只有一句笼统的「网络错误」：会分清是域名解析失败、连接被拒、连接中断、安全连接握手失败、连接超时、首字迟迟不来、回答中途停住、密钥/权限不对、接口地址或模型名不对、内容太长超出上下文上限、发送太频繁、额度用完、服务端 5xx、其它请求被拒、输出被截断、模型没返回内容等；每条错误下面多显示一行「下一步怎么做」的建议（例如内容太长时建议新开会话或分段提问，不会再错叫你换模型）；限流等待期间再发消息会直接提示还要等多久、不重复发请求", "任意请求出错时，对话页顶部错误条直接显示主提示 + 建议")]),
]
# 任务 ID（非 DELIVERY ID）到状态的映射，下面从 TASKS.md 读
TASK_STATUS = {}

# DELIVERY.md 中**已删除/已失效**的条目 ID。
# 这些条目的状态列写的是"❌ 已删除 / 已随宠物删除 / 已不存在"，既不是 ✅ 也不是 🤖，
# 渲染时必须单独给一个「已删除」徽章，不能落进「规划中」。
#
# ⚠ T-292：原来只有 E 节那 4 个（`{"E1","E2","E3","E4"}`），而 F 组（任务进度气泡、
#   任务完成通知、庆祝）与 J 组（情绪联动、备用通道、皮肤/尺寸切换、页头拖动）
#   同样已经删除，却被渲染成「规划中」——把"已经删掉、永远不会做"说成"还没开始做"，
#   方向正好相反，读者会在路线图上等一个不会来的功能。
#
# 不再靠人工维护这张表：改为**从 DELIVERY.md 状态列自动识别**（见 parse_delivery_status）。
# 判据是状态列里出现「已删除 / 已不存在 / 无触发点 / 已失效」等词。
# 为什么不再手写清单：手写清单一定会漏——这次漏了 7 条，而且没人会发现，
# 因为"少一个 ID"在页面上看不出来。
REMOVED_MARKERS = ("已删除", "已不存在", "已失效", "无触发点", "不再适用", "已随宠物")

CSS = """
:root{--bg:#faf8f5;--card:#fff;--ink:#2d3142;--sub:#6b7280;--line:#e8e3dc;--accent:#ef9648;--ok:#2f9e6a;--wait:#c47b1f;--plan:#6b7280}
*{box-sizing:border-box}
body{margin:0;font-family:-apple-system,"Segoe UI","PingFang SC","Microsoft YaHei",sans-serif;background:var(--bg);color:var(--ink);line-height:1.6}
.wrap{max-width:960px;margin:0 auto;padding:48px 24px 80px}
header{text-align:center;margin-bottom:40px}
header .eyebrow{color:var(--accent);font-weight:600;letter-spacing:.2em;font-size:13px}
header h1{font-size:36px;margin:8px 0 12px}
header p{color:var(--sub);margin:0;font-size:16px}
.meta{text-align:center;color:var(--sub);font-size:13px;margin-bottom:36px}
h2{font-size:20px;margin:44px 0 6px;padding-left:12px;border-left:4px solid var(--accent)}
h2 small{display:block;font-size:13px;color:var(--sub);font-weight:400;margin-top:2px}
.grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(280px,1fr));gap:14px;margin-top:16px}
.card{background:var(--card);border:1px solid var(--line);border-radius:12px;padding:16px 18px}
.card .id{font-size:11px;color:var(--sub);font-family:ui-monospace,Consolas,monospace}
.card .title{font-weight:600;font-size:15px;margin:2px 0 6px}
.card .desc{font-size:13px;color:#4b5563}
.card .how{font-size:12px;color:var(--accent);margin-top:8px}
.card .how::before{content:"▸ "}
.badge{display:inline-block;font-size:11px;padding:2px 8px;border-radius:999px;margin-left:6px;vertical-align:middle;font-weight:500}
.ok{background:#e6f6ee;color:var(--ok)}
.wait{background:#fdf1de;color:var(--wait)}
.plan{background:#f0f0f2;color:var(--plan)}
.gone{background:#f2f0f0;color:#8a7f7f;text-decoration:line-through}
table{width:100%;border-collapse:collapse;background:var(--card);border:1px solid var(--line);border-radius:12px;overflow:hidden;font-size:14px}
th,td{padding:10px 14px;text-align:left;border-bottom:1px solid var(--line)}
th{background:#f5f1ec;font-weight:600;font-size:13px}
tr:last-child td{border-bottom:none}
.prio{font-family:ui-monospace,Consolas,monospace;font-weight:600}
.bar{height:8px;background:#eee;border-radius:4px;overflow:hidden;margin-top:6px}
.bar i{display:block;height:100%;background:var(--ok)}
.note{font-size:13px;color:var(--sub);margin-top:36px;border-top:1px solid var(--line);padding-top:16px}
a{color:var(--accent)}
"""


def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


def esc(s):
    return html.escape(s, quote=True)


_BOLD_RE = re.compile(r"\*\*(.+?)\*\*")


def inline(s):
    """把台账里的 Markdown 行内语法转成 HTML：`**粗体**` → `<strong>`，`code` → `<code>`。

    ## 为什么必须做这一步

    数据源是 Markdown（TASKS.md / DELIVERY.md / ROADMAP.md），它们的正文里
    大量使用 `**强调**`。原先这些文本经 `esc()` 直接塞进 HTML，于是页面上
    显示的是字面的星号（实测路线图页 24 处、功能介绍页 1 处）。

    这不算"排版不好看"，而是**生成器对外承诺失守**：页面自称"由项目数据源
    自动生成，始终与代码状态一致"，但连最基本的行内强调都没渲染出来，
    读者自然怀疑其余内容的可信度。

    ## 顺序不能反

    必须先 `esc()` 再替换 Markdown —— 反过来会把用户数据里的 `<` 当成标签。
    这里 `esc()` 之后输入里的尖括号已变成 `&lt;`，`**` 是安全的纯文本标记。
    """
    # 先处理 `code`：它可能出现在 **粗体** 内部，先转掉可避免嵌套解析打架。
    s = re.sub(r"`([^`\n]+)`", r"<code>\1</code>", s)
    return _BOLD_RE.sub(r"<strong>\1</strong>", s)


def plain(s):
    """剥掉 Markdown 行内标记，返回纯文本——给**徽章/标题栏**这类不该有强调的位置用。

    台账里状态列写成 `**待确认（用户暂缓）**`（TASKS.md 用粗体表示"被打断的状态"）。
    这类字段要塞进 `<span class="badge">`，而徽章本身已经是视觉强调，
    里面再套一层 `<strong>` 只会让同一行里出现两种强调强度。
    """
    return s.replace("**", "").replace("`", "")


def parse_delivery_status(text):
    """返回 {ID: 'ok'|'wait'|'gone'}。✅ → ok；🤖 → wait；已删除类 → gone。

    'gone' 优先于 'ok'：一个条目的状态列可能同时写「❌ 已删除」和残留的 ✅ 字样，
    那时"已删除"是更强的断言。
    """
    status = {}
    for m in re.finditer(r"^\|\s*([A-Z]-?\d+)\s*\|.*\|\s*([^|]*)\|\s*$", text, re.M):
        fid, st = m.group(1), m.group(2)
        if any(k in st for k in REMOVED_MARKERS):
            status[fid] = "gone"
        elif "✅" in st:
            status[fid] = "ok"
        elif "🤖" in st:
            status[fid] = "wait"
    return status


def collect_delivery_ids(text):
    """返回 DELIVERY.md 里**所有**表格行首列的 ID（不只是有状态的）。

    与 parse_delivery_status 的区别：那个只收「✅/🤖」的行，而校验 FEATURE_GROUPS
    的 ID 是否真实存在时，连没有状态的行（例如 E 节「已删除项」）也要算数——
    否则会把引用它们的文案误判成"ID 不存在"。
    """
    ids = set()
    for m in re.finditer(r"^\|\s*([A-Z]-?\d+[a-z]?)\s*\|", text, re.M):
        ids.add(m.group(1))
    return ids


def check_feature_ids(delivery_text):
    """校验 FEATURE_GROUPS 引用的每个 ID 在 DELIVERY.md 里确实存在。

    为什么必须有这条校验（T-291 的真实教训）：
      文案写 `D4 = 行为开关`，而 DELIVERY.md 的 D4 是「AI 接口配置」。
      两边各自都"没错"——一个说的是旧版、一个说的是新版——但拼在一起就产生了一条
      **指向错误对象的绿勾**。而 `--check` 只验证"HTML 是不是脚本现算的"，
      文案本身错了它照样判"一致"，门禁全程放行。
      ID 是这套生成机制唯一的连接点，连接点错了必须当场炸，而不是等用户看出来。

    返回 [(id, 所属分组)]，空列表表示全部有效。
    """
    known = collect_delivery_ids(delivery_text)
    bad = []
    for group, _subtitle, items in FEATURE_GROUPS:
        for fid, _t, _d, _h in items:
            if fid not in known:
                bad.append((fid, group))
    return bad


def parse_tasks(text):
    """返回任务列表 [{id,title,type,prio,layer,status,accept,dep}]（跳过表头与分隔行）。"""
    tasks = []
    for m in re.finditer(r"^\|\s*(T-\d+)\s*\|\s*([^|]*)\|\s*([^|]*)\|\s*([^|]*)\|\s*([^|]*)\|\s*([^|]*)\|\s*([^|]*)\|\s*([^|]*)\|", text, re.M):
        tasks.append({
            "id": m.group(1), "title": m.group(2).strip(), "type": m.group(3).strip(),
            "prio": m.group(4).strip(), "layer": m.group(5).strip(), "status": m.group(6).strip(),
            "accept": m.group(7).strip(), "dep": m.group(8).strip(),
        })
    return tasks


def parse_milestones(text):
    """只解析"## 三、里程碑"小节，避免误匹配优先级表（它的首列也是 **粗体**）。"""
    sec = re.search(r"^##\s*三、里程碑\s*$(.*?)(?=^##\s|\Z)", text, re.M | re.S)
    if not sec:
        return []
    ms = []
    for m in re.finditer(r"^\|\s*\*\*([^*]+)\*\*\s*\|\s*([^|]*)\|\s*([^|]*)\|", sec.group(1), re.M):
        # 去掉 markdown 链接语法 [文字](路径) → 文字
        includes = re.sub(r"\[([^\]]+)\]\([^)]+\)", r"\1", m.group(3).strip())
        ms.append((m.group(1).strip(), m.group(2).strip(), includes))
    return ms


def parse_pool(text):
    """解析"## 五、候选需求池"小节 → [(组名, [(编号, 需求, 说明, 优先级)])]。

    这是「一份文档装 100+ 条候选需求」的专用形态：它不进 TASKS.md（还没排期），
    但用户要在网页上逐条评估优先级，所以必须被渲染出来。

    三个必须防的解析坑：
      ① 小节里还有「### 参考：若只选 10 条」和「### 怎么回复我」两个**不是需求组**的
         三级标题。前者首列是排序数字、后者是代码块。判据用「表格首列是 R-\\d+」，
         而不是「在 ### 下面的所有表格」——后者会把参考表也当成需求。
      ② 组名在 ### 标题里，需求行紧跟其后，因此要按标题切块再逐块取表。
      ③ 说明列里含 `|` 的情况（如「P0/P1/P2/不做」不会出现，但「翻译/总结/改写」
         含斜杠不含竖线）——仍按标准单元格切分，不额外处理转义。
    """
    sec = re.search(r"^##\s*五、候选需求池[^\n]*\n(.*?)(?=^##\s|\Z)", text, re.M | re.S)
    if not sec:
        return []
    body = sec.group(1)
    groups = []
    # 按 ### 切块；块标题形如「### A 组｜入口与唤起（让它随手可及）」
    blocks = re.split(r"^###\s+", body, flags=re.M)
    for block in blocks[1:]:
        title = block.split("\n", 1)[0].strip()
        # 只要真正的需求组：标题以「X 组」开头。参考表/回复说明一律跳过。
        if not re.match(r"^[A-Z]\s*组", title):
            continue
        # 组名取「A 组｜入口与唤起（让它随手可及）」的中间部分
        m = re.match(r"^([A-Z])\s*组[｜|]\s*([^（(]+)", title)
        name = f"{m.group(1)} 组 · {m.group(2).strip()}" if m else title
        items = []
        for ln in block.split("\n"):
            ln = ln.strip()
            if not ln.startswith("|"):
                continue
            cells = [c.strip() for c in ln.strip("|").split("|")]
            if len(cells) < 4 or not re.match(r"^R-\d+$", cells[0]):
                continue
            items.append((cells[0], cells[1], cells[2], cells[3]))
        if items:
            groups.append((name, items))
    return groups


def prio_sort(p):
    m = re.match(r"P(\d+)", p)
    return int(m.group(1)) if m else 999


def render_features(deliv_status, task_status):
    cards = []
    for group, subtitle, items in FEATURE_GROUPS:
        rows = []
        for fid, title, desc, how in items:
            st = deliv_status.get(fid) or task_status.get(fid)
            # D-96 规则2：用户面文档只写结果性与当前状态。
            # 已下线能力（gone）**整条不渲染**——标灰划线仍是在讲"曾经有过什么"，
            # 属变更历史，读者要的是"现在能做什么"。历史留在 DELIVERY/TASKS 里。
            if st == "gone":
                continue
            if st == "ok":
                badge = '<span class="badge ok">可用</span>'
            elif st == "wait":
                badge = '<span class="badge wait">已实现 · 待最终验证</span>'
            else:
                badge = '<span class="badge plan">规划中</span>'
            how_html = f'<div class="how">{inline(esc(how))}</div>' if how != "—" else ""
            rows.append(f'<div class="card"><div class="id">{esc(fid)}</div>'
                        f'<div class="title">{inline(esc(title))}{badge}</div>'
                        f'<div class="desc">{inline(esc(desc))}</div>{how_html}</div>')
        if not rows:
            continue   # 整组都下线时不留空标题
        cards.append(f'<h2>{esc(group)}<small>{inline(esc(subtitle))}</small></h2>'
                     f'<div class="grid">{"".join(rows)}</div>')
    return cards


def result_only(s):
    """D-96 规则2：用户面文档只保留结果性与当前状态描述。

    TASKS/ROADMAP 是给 AI 读的台账，里面**应该**保留历史与变更过程（为什么改成这样、
    原方案是什么、任务号引用）——那是追溯依据，不能删。但用户面 HTML 只回答
    "现在能做什么、接下来做什么"，所以渲染时剥离：
      · 括号里的任务号/指令号引用（T-xxx / D-xx）
      · 明确的历史叙述从句（"原计划…/已删除/已随…/此为历史记录/免费通道…"）
    剥离在**渲染层**做，源头台账不动——一份事实源，两种呈现。
    """
    if not s:
        return s
    # 括号内任务/指令号引用（含中英文括号）
    s = re.sub(r"[（(]\s*(?:原标注\s*)?[TD]-\d+[^）)]*[）)]", "", s)
    # 历史叙述整句/从句：从提示词起到句末标点
    hist = r"(?:原计划| originally|已删除|已随[^，。；]*删除|此为历史记录|历史记录|" \
           r"免费通道[^，。；]*|内置免费[^，。；]*|备用通道[^，。；]*|尚未迁入[^，。；]*|" \
           r"旧窗口已[^，。；]*|不再[^，。；]*)"
    s = re.sub(hist, "", s)
    # 收拾残留的空括号与重复标点
    s = re.sub(r"[（(]\s*[）)]", "", s)
    s = re.sub(r"^[，。；、：\s]+", "", s)
    s = re.sub(r"[，；]{2,}", "，", s)
    return s.strip()


def render_roadmap(tasks, milestones, pool=None):
    done = sum(1 for t in tasks if t["status"] == "已交付")
    total = len(tasks)
    pct = int(round(done / total * 100)) if total else 0

    # 里程碑：名称含"已交付"或任务表中对应任务全部已交付则视为已交付
    MILESTONE_TASKS = {
        "M0": ["T-901", "T-905", "T-906", "T-907"],
        "M1": ["T-001", "T-002", "T-003", "T-004", "T-101", "T-102", "T-103", "T-104", "T-105"],
        "M2": ["T-201", "T-202", "T-203"],
        "M3": ["T-204", "T-301"],
        "M4": ["T-303"],
    }
    done_ids = {t["id"] for t in tasks if t["status"] == "已交付"}
    ms_rows = []
    for name, goal, includes in milestones:
        code = name.split()[0] if name else ""
        related = MILESTONE_TASKS.get(code, [])
        delivered = "已交付" in name or (related and all(r in done_ids for r in related))
        tag = "ok" if delivered else "plan"
        label = "已交付" if delivered else "进行中 / 规划"
        ms_rows.append(f'<tr><td><b>{esc(name)}</b><span class="badge {tag}">{label}</span>'
                       f'<div class="how" style="margin-top:4px">{len([r for r in related if r in done_ids])}/{len(related)} 项任务已交付</div></td>'
                       f'<td>{inline(esc(result_only(goal)))}</td><td>{inline(esc(result_only(includes)))}</td></tr>')

    # 未完成任务按优先级分组
    open_tasks = [t for t in tasks if t["status"] != "已交付"]
    open_tasks.sort(key=lambda t: prio_sort(t["prio"]))
    groups = {}
    for t in open_tasks:
        groups.setdefault(t["prio"], []).append(t)

    def prio_label(p):
        n = prio_sort(p)
        if n <= 9:
            return {0: "当前版本必须完成", 1: "当前版本的增强", 2: "可选，资源允许时做"}.get(n, "当前版本")
        if n <= 99:
            return "下一年度规划"
        return "远期愿景"

    sections = []
    for prio in sorted(groups, key=prio_sort):
        rows = []
        for t in groups[prio]:
            dep = esc(t["dep"]) if t["dep"] not in ("—", "") else "无"
            blocked = ""
            if "T-201" in t["dep"]:
                blocked = '<div class="how">需要您提供飞书应用凭证</div>'
            rows.append(f'<div class="card"><div class="id">{esc(t["id"])} · {esc(t["type"])} · {esc(t["layer"])}层</div>'
                        f'<div class="title">{inline(esc(result_only(t["title"])))}<span class="badge plan">{esc(result_only(plain(t["status"])))}</span></div>'
                        f'<div class="desc">{inline(esc(result_only(t["accept"])))}</div>'
                        f'<div class="how">前置：{dep}</div>{blocked}</div>')
        sections.append(f'<h2><span class="prio">{esc(plain(prio))}</span> {esc(prio_label(prio))}'
                        f'<small>{len(groups[prio])} 项</small></h2><div class="grid">{"".join(rows)}</div>')

    return f"""
<h2>进度<small>共 {total} 项任务，已交付 {done} 项</small></h2>
<div class="bar"><i style="width:{pct}%"></i></div>
<div class="meta" style="text-align:left;margin-top:6px">{pct}%</div>

<h2>里程碑<small>产品要走过的几个阶段</small></h2>
<table><tr><th style="width:26%">里程碑</th><th>目标</th><th>包含</th></tr>{''.join(ms_rows)}</table>

<h2 style="margin-top:44px">接下来要做什么<small>按优先级排序，数字越小越先做；P10~P99 为下一年度，P100+ 为远期愿景</small></h2>
{''.join(sections)}
{render_pool(pool)}
"""


def render_pool(groups):
    """候选需求池区块：分组卡片，每条一行，附带优先级占位。

    为什么要放在路线图页而不是单独一页：
      用户的原话是「需要别人应用你，比如需求线路图，里面可以包括这些需求」——
      他要的就是**在路线图里看到这些需求**，而不是多一个要自己去点开的文档。
      单独开一页反而多一步。

    视觉上刻意比上面的「接下来要做什么」轻一档：
      上面是**已决定要做**的，下面是**还没决定**的。如果两者长得一样，
      用户会误以为这 100 多条已经在计划里了。
    """
    if not groups:
        return ""
    total = sum(len(items) for _, items in groups)
    out = [f'<h2 style="margin-top:52px">候选需求池'
           f'<small>{total} 条 · 待您标注优先级 · 尚未排期</small></h2>',
           '<div class="note" style="margin:0 0 18px">下面这些<b>还没有进入计划</b>。'
           '它们是从竞品（Raycast / uTools / Alfred / PowerToys）与办公场景里整理出来的候选方向，'
           '等您标注优先级后才会变成正式任务。'
           '筛选标准是「常驻形态下才顺」——上面那四家都是「呼之即来」的被动入口，'
           '而我们一直在桌面上，所以照抄它们的功能清单只会做出一个更差的启动器。</div>']
    for name, items in groups:
        rows = []
        for code, title, desc, prio in items:
            badge = ('<span class="badge plan">待定</span>' if prio == "待定"
                     else f'<span class="badge wait">{esc(result_only(plain(prio)))}</span>')
            rows.append(f'<div class="card"><div class="id">{esc(code)}</div>'
                        f'<div class="title">{inline(esc(result_only(title)))}{badge}</div>'
                        f'<div class="desc">{inline(esc(result_only(desc)))}</div></div>')
        out.append(f'<h3 style="margin:26px 0 0;font-size:15px">{inline(esc(name))}'
                   f'<small style="margin-left:8px;font-weight:400">{len(items)} 条</small></h3>'
                   f'<div class="grid">{"".join(rows)}</div>')
    out.append('<div class="note" style="margin-top:20px">怎么告诉我：可以逐条 '
               '（<code>R-001 P0</code>），也可以整组（<code>A组 全做</code>）。'
               '完整需求说明见 <a href="docs/dev/ROADMAP.md">ROADMAP.md 第五节</a>。</div>')
    return "\n".join(out)


def build_features_html(deliv_status, task_status):
    body = "".join(render_features(deliv_status, task_status))
    return f"""<!DOCTYPE html>
<html lang="zh-CN"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>DeskMate · 功能介绍</title>
<style>{CSS}</style></head>
<body><div class="wrap">
<header><div class="eyebrow">DESKMATE</div><h1>DeskMate 能做什么</h1>
<p>一个常驻窗口的桌面办公助手 —— 聊天、待办、飞书查询，都在一处</p></header>
<div class="meta">本页由项目交付清单自动生成 · 状态以代码为准</div>
{body}
<div class="note">说明：<span class="badge ok">可用</span> 表示已通过自动化验证；
<span class="badge wait">已实现 · 待最终验证</span> 表示功能已实现，但有一项验证需要在您的电脑上手动跑一次脚本；
<span class="badge plan">规划中</span> 表示尚未开始。
想了解接下来会做什么，请打开 <a href="需求路线图.html">需求路线图</a>。</div>
</div></body></html>
"""


def build_roadmap_html(tasks, milestones, pool=None):
    body = render_roadmap(tasks, milestones, pool)
    return f"""<!DOCTYPE html>
<html lang="zh-CN"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>DeskMate · 需求路线图</title>
<style>{CSS}</style></head>
<body><div class="wrap">
<header><div class="eyebrow">DESKMATE</div><h1>接下来会做什么</h1>
<p>按优先级排列的需求清单 —— 哪些马上做、哪些在等您拍板</p></header>
<div class="meta">本页由任务表与路线图自动生成</div>
{body}
<div class="note">优先级规则：P0 = 当前版本必须完成；P1 = 当前版本的增强；P2 = 可选；P10+ = 下一年度。
想知道现在能做什么，请打开 <a href="功能介绍.html">功能介绍</a>。</div>
</div></body></html>
"""


def main():
    # 只支持 --check 一个开关；其余一律报错（T-266 / D-48）
    bad = _cliargs.reject_unknown(sys.argv, allow_flags=("--check",),
                                 script_name="gen-html-docs.py",
                                 max_positional=0)
    if bad:
        return bad
    check_only = "--check" in sys.argv
    delivery_text = read(DELIVERY)

    # 先校验文案引用的 ID 是否真的存在于 DELIVERY.md。
    # 这一步在生成**之前**，因为它错了产出的每一张卡片都是不可信的。
    bad_ids = check_feature_ids(delivery_text)
    if bad_ids:
        print("❌ FEATURE_GROUPS 引用了 DELIVERY.md 里不存在的 ID：")
        for fid, group in bad_ids:
            print(f"   - {fid}（分组「{group}」）")
        print("   ID 是文案与交付清单唯一的连接点；对不上的话徽章状态会指向错误的功能。")
        print("   修复：核对 docs/test/DELIVERY.md 的真实 ID，改 tools/dev/gen-html-docs.py 的 FEATURE_GROUPS。")
        return 1

    deliv_status = parse_delivery_status(delivery_text)
    tasks = parse_tasks(read(TASKS))
    task_status = {t["id"]: ("ok" if t["status"] == "已交付" else "plan") for t in tasks}
    milestones = parse_milestones(read(ROADMAP))
    pool = parse_pool(read(ROADMAP))

    outputs = {
        FEATURES_HTML: build_features_html(deliv_status, task_status),
        ROADMAP_HTML: build_roadmap_html(tasks, milestones, pool),
    }
    if check_only:
        stale = [p for p, content in outputs.items() if not os.path.isfile(p) or read(p) != content]
        if stale:
            print("❌ HTML 文档与数据源不一致，需重新生成：")
            for p in stale:
                print(f"   - {os.path.relpath(p, ROOT)}")
            print("   执行：python tools/dev/gen-html-docs.py")
            return 1
        print("✅ HTML 文档与数据源一致")
        return 0
    for p, content in outputs.items():
        with open(p, "w", encoding="utf-8", newline="\n") as f:
            f.write(content)
        print(f"✅ 生成 {os.path.relpath(p, ROOT)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
