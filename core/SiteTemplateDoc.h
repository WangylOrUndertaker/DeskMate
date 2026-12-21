#ifndef SITETEMPLATEDOC_H
#define SITETEMPLATEDOC_H

#include <QMap>
#include <QString>

namespace DeskMate {

// 站点模板规则文档（D-115 / T-998）：规则目录里的纯文本/Markdown 文件
// （约定文件名「站点模板规则.md」），描述「域名 → 读取 API 模板 / 检索模板 / 站点协议」。
// 纯函数模块（仅 QtCore，可无头单测）；模块代码零站点名，站点数据全在用户的规则文档里。
//
// 文档格式：
//   · 头部/任意处用 <!-- ... --> 或独立行 // 、# 写注释（说明本文件作用，解析时剥掉）；
//   · 配置为一个 JSON 对象（可放 ```json 围栏里，或裸写）：
//       {"sites": {"wiki.example.com": {"apiTemplate": "...", "searchTemplate": "...", "scheme": "http"}}}
//     含 "sites" 键时取它为站点映射；否则整个对象就是 host → 配置 的映射；
//     站点值用字符串简写 = 该域的检索模板；
//   · host 按 normalizeWebHost 同口径归一（小写、去协议/路径、默认端口不带、非默认保留 host:port）；
//   · 键 apiTemplate/searchTemplate/scheme（http|https）；未知键忽略，空项忽略。
// 容错：没有配置块 → 空映射且 error 空（=未配置）；坏 JSON/坏结构 → 空映射 + 非空 error。

struct SiteTemplateEntry {
    QString apiTemplate;
    QString searchTemplate;
    QString scheme;
};

struct SiteTemplateDocResult {
    QMap<QString, SiteTemplateEntry> sites;
    QString error;
};

// 约定文件名（规则目录下的固定名字；代码零站点名，只有文件名与格式约定）。
QString siteTemplateDocFileName();

// 解析规则文档全文（纯函数）。
SiteTemplateDocResult parseSiteTemplateDoc(const QString &text);

// 规则目录里的规则文档绝对路径；不存在返回空串。
QString findSiteTemplateDocPath(const QString &ruleDir);

// 读规则目录里的站点模板规则文档并解析；不存在/读失败 → 空映射、error 空。
SiteTemplateDocResult loadSiteTemplateDoc(const QString &ruleDir);

} // namespace DeskMate

#endif // SITETEMPLATEDOC_H
