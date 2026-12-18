# REQ-990 GitHub 推送可靠性根治

> 需求单（D-107 / T-990）。来源：用户 2026-12-18「本次遇到好多次 github 推送问题，直接根治，代码和方案写进项目，目标推送都能很快成功」「保证新代码按规则推送，门禁一样的」。

## 一、背景与目标

本次会话推送反复失败：SSL EOF、non-fast-forward、代理抖动，单次推送卡 11 分钟仍不成功，
每次都要人工补推。目标：**一次调用快速必成**，且**门禁与原来完全一致**（不绕过）。

## 二、根因与修复（四根因四修）

| # | 根因 | 修复 | 文件 |
|---|---|---|---|
| 1 | find-proxy 单次探测撞代理间歇抖动窗口（实测同端口 5 次 2 成功），误报"无代理" | PROBE_ROUNDS=3 多轮探测 + listening_ports() 动态扫当前监听端口（不再只信滞后历史表） | find-proxy.py |
| 2 | api() 单代理重试 3 次全打同一抖动端口 → 整次失败 | _proxy_candidates() 代理池（当前 HTTPS_PROXY → find-proxy 活端口 → 直连兜底）轮转 + retries=5 + URLError/OSError 故障转移 | git_push_history.py |
| 3 | sync-github 影子历史（tree 逐个相同）只打印 force-with-lease 命令然后 throw → 每次人工补推 | tree 一致已证内容一致（零数据丢失），自动 Invoke-Git push --force-with-lease（带远端 SHA 护栏）；对齐失败显式走 API 回退 | sync-github.ps1 |
| 4 | find_synced 每次从远端头逐条 GET 整链（最多 400 条）定位同步点，抖动下卡几分钟 | _read/_write_sync_cache（.git/deskmate-sync-cache-<branch>）缓存优先 O(1)，缓存失效才回退链扫描；推完写缓存；自检改 remote_head==final 比对 | git_push_history.py |

## 三、门禁完整保留（用户明确要求）

- 三条推送路径（git commit 钩子 / sync-github.ps1 / git_push_history.py）仍经 **push_gate.run_push_gate**，复用 sp.py GATES（单一事实源，与 pre-commit 同源）。
- 门禁在 API 上传**之前**跑，13 项静态门禁没过**不写远端**；豁免须 ≥6 字理由记入 .git 日志。
- 本次根治**只动传输层**（代理/重试/缓存/对齐），不碰门禁调用链路。

## 四、边界（本期不做 / 非目标）

- 不改 GitHub 服务端剥末尾换行行为（影子历史 sha 差异是服务端行为，改不了，用 force-with-lease 对齐）。
- 不改门禁清单与判据（同源 GATES 不动）。
- 不做断网离线推送（无网络仍如实报失败）。

## 五、风险与遗留

- force-with-lease 带远端当前 SHA 护栏：远端在读取后又变则拒绝而非盲覆盖，比 --force 安全。
- 同步缓存失效（rebase/amend 改历史）自动回退链扫描，不会错推。
- 遗留：无。

## 六、验收

- 新代码推送 30 秒完成（含门禁 25 秒 + 传输 5 秒），旧代码卡 11 分钟。
- 门禁 13 项全过；缓存引导后 find_synced O(1) 返回末条。
- 脚本语法门禁（check-scripts）全绿。

## 七、同步检查

- 流程图：无需更新（本轮是推送工具可靠性修复，未改研发流程定义；推送阶段已在 STAGES，门禁同源不变）
- 用户面文档：无需更新（推送可靠性属内部工具改进，不改用户面功能描述）
- todo：无需更新（本轮无新增不确定/待确认项，根治已实测验证）
- AI 文档：已更新（DIRECTIVES D-107、TASKS T-990+计数、ROADMAP REQ-990、GUIDE 计数）
