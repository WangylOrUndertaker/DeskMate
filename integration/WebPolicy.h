#ifndef WEBPOLICY_H
#define WEBPOLICY_H

#include <QString>
#include <QStringList>
#include <QDate>

namespace DeskMate {

// 联网抓取闸门（D-101 / T-984）：纯函数，可单测、可固定"今天"。
//
// 为什么单独成文件：白名单匹配与限额是**安全边界**，缺陷形态是
// "某个 URL 被错误放行/拒绝"。抽成纯函数后 unit-tests 直接固定用例断言，
// 不需要起进程、不需要真联网。
//
// 用户拍板（D-101 / D-104）：
//   · **白名单恒可访问**（D-104 去掉总开关）：用户自己配的域名，任何时候都能抓，
//     不需要再开一个"允许联网"开关——配了就是允许；
//   · 白名单可配多条，支持 host 或 host+路径前缀（内网知识库 子目录）；
//   · 全网模式（白名单外）独立开关默认关，开启后受每日上限；开关在对话页按钮；
//   · 白名单内不计量（用户自己的站，随便查）。
struct WebPolicyInput {
    QStringList allowlist;         // 白名单条目（host 或 host/path 前缀）——恒可访问
    bool openNet = false;          // 允许全网（白名单外），对话页按钮控制，默认关
    int dailyLimit = 20;           // 全网模式每日上限
    int usedToday = 0;             // 今日已用（全网计数）
};

struct WebDecision {
    bool allowed = false;
    QString normalizedUrl;         // 规范化后的 URL（小写 host、去默认端口）
    bool inAllowlist = false;      // 命中白名单（不计量）
    bool countsAgainstLimit = false; // 本次是否计入全网每日额度
    QString reason;                // 拒绝原因（用户可读，含下一步）
};

// 判定一个 URL 是否允许抓取。today 仅用于语义（计数由调用方按日维护）。
WebDecision evaluateWebUrl(const QString &rawUrl, const WebPolicyInput &in);

// 白名单单条匹配：entry 可为 "host" 或 "host/path/prefix"。
// host 大小写不敏感；**子域不自动越权**（evil.example.com 不匹配 example.com，
// 想放行子域须显式配 *.example.com 或逐条列出）。
bool matchAllowlistEntry(const QString &host, const QString &path, const QString &entry);

// 全网模式下拒绝私有网段 IP 直连（SSRF 防护）：127/10/172.16-31/192.168/169.254/::1。
// 白名单内不受此限（用户自配内网域名是预期用途，如公司 内网知识库）。
bool isPrivateAddress(const QString &host);

} // namespace DeskMate

#endif // WEBPOLICY_H
