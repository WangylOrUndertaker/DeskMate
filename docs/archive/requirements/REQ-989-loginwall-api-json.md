# REQ-989 登录墙误判修复 + 站点API通用JSON解析

> 需求单（D-106 / T-989）。来源：用户 2026-12-18 配 GitHub 令牌实测触发。

## 一、背景与目标

用户要求配多个 token（用现有 GitHub 令牌配 github.com）。实测发现两个真 bug：
带令牌抓 GitHub 页面拿到 200 正常内容却被误判登录墙；GitHub API 返回仓库对象被误报"空结果"。
本次修复，使站点令牌与 API 模式真正站点无关。

## 二、功能需求（缺陷修复）

1. **登录墙判定精确化**：`looksLikeLoginWall` 不再用裸子串（`log in`/`sso`/`sign in`/`login`/`auth`），
   改精确路径段（`/login`、`/signin`、`/sso/`、`/auth/`、`login.action`）+ 正文 `<title>登录` 精确短语
   + 词边界正则 `\b(log\s?in|sign\s?in|sso)\b`，避免命中 `blog in`/`processor`/`author` 等正常内容。
2. **站点API通用JSON**：`fetchSiteApi` 无 `body` 且无 `results` 时，整段 JSON 当文本交模型自行解析
   （不再假设知识库形态）；标题兜底取 `full_name`（代码托管平台仓库名）。

## 三、边界（本期不做 / 非目标）

- 不改白名单/全网闸门、令牌鉴权方式、模板占位符语义。
- 不做 GitHub 专属适配（保持站点无关，通用 JSON 兜底）。

## 四、风险与遗留

- 词边界正则对中文登录页仍靠 `<title>登录` 精确短语兜底（中文无词边界）。
- 模板 seg 索引 0 起，用户配错（如 seg:1/seg:2 用于两段路径）会 404——属配置问题，如实报。
- 遗留：无。

## 五、验收

- GitHub 带令牌抓 200 正常内容不再误判登录墙；API 模式（seg:0/seg:1）真读仓库 full_name。
- 多 token（github.com + 内网知识库）并存列表。
- selftest E1~E54 全 PASS；preflight 全绿。

## 六、同步检查

- 流程图：无需更新（本轮是缺陷修复，未改研发流程定义，STAGES 无新增节点）
- 用户面文档：无需更新（缺陷修复不改用户面功能描述，J30 站点令牌能力描述仍准确）
- todo：无需更新（本轮无新增不确定/待确认项，缺陷已修复并实测验证）
- AI 文档：已更新（DIRECTIVES D-106、TASKS T-989+计数、ROADMAP REQ-989、GUIDE 计数）
