#ifndef WEBPOLICY_H
#define WEBPOLICY_H

#include <QString>

namespace DeskMate {

// 联网抓取闸门（D-101 / T-984；D-109 / T-992 重构）：纯函数，可单测。
//
// 为什么单独成文件：协议校验、全网开关与私有 IP 拒绝是**安全边界**，缺陷形态是
// "某个 URL 被错误放行/拒绝"。抽成纯函数后 unit-tests 直接固定用例断言，
// 不需要起进程、不需要真联网。
//
// 用户拍板演进：
//   · D-101/D-104：白名单恒可访问 + 全网开关 + 每日限额；
//   · **D-109（本轮）**：用户「白名单不需要了，和每日上限，这个卡片不需要了」
//     +「我们要全网开关，只是不要白名单，没有开全网开关，就在我们配置的地方查，
//     如果开了全网开关，就需要按照那套规则」——
//     **去掉白名单/每日限额/白名单卡片，保留全网开关（默认关）**：
//       - 开关关：只允许抓「已配令牌的站点」（用户配置的地方）；其它公网 URL 拒绝+引导开开关；
//       - 开关开：任意 http/https 公网 URL 放行（按路由决策树走全网搜/站内搜/查AI）；
//       - 两种状态都保留安全底线：① 只支持 http/https；② 拒绝私有网段 IP（防 SSRF）。
struct WebPolicyInput {
    bool openNet = false;          // 全网开关（对话页按钮控制，默认关）
    bool hostConfigured = false;   // 目标 host 是否已配令牌（调用方查 SettingsStore 传入）
};

struct WebDecision {
    bool allowed = false;
    QString normalizedUrl;         // 规范化后的 URL（小写 host、去默认端口）
    QString reason;                // 拒绝原因（用户可读，含下一步）
};

// 判定一个 URL 是否允许抓取：
//   协议校验 → 私有IP拒绝 → 开关开放行 / 开关关仅已配令牌host放行。
WebDecision evaluateWebUrl(const QString &rawUrl, const WebPolicyInput &in);

// 拒绝私有网段 IP 直连（SSRF 防护）：127/10/172.16-31/192.168/169.254/::1/fc00::/7。
// 对**所有** URL 生效（无论开关状态）——内网/本机地址一律拒绝，
// 防止模型被诱导抓取本机服务或内网敏感端点。
bool isPrivateAddress(const QString &host);

} // namespace DeskMate

#endif // WEBPOLICY_H