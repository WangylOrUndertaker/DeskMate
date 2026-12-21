#ifndef SITESEARCHFORMAT_H
#define SITESEARCHFORMAT_H

#include <QByteArray>
#include <QString>
#include <QVector>
#include <QUrl>

namespace DeskMate {

// T-997 / D-114：站点检索/读取的**站点无关**纯函数（仅 QtCore，可无头单测）。
// 代码零站点知识（B11）：这里只认通用 JSON 形态（results/items 候选列表）与
// 通用文本清洗（高亮标记、HTML 实体、不换行空格），不内置任何具体站点适配。

struct SiteSearchHit {
    QString title;     // 干净标题（优先 content.title，其次 item.title）
    QString link;      // 候选链接：优先 content._links.self（REST 地址），其次 url/链接
    QString summary;   // 摘要（去高亮/实体/压缩空白）
};

struct SiteSearchFormatResult {
    bool recognized = false;        // 响应是候选列表形态（results/items 数组）
    QVector<SiteSearchHit> hits;    // 提取到的候选（最多 maxHits 条）
};

// 清洗站点返回文本：去搜索高亮标记（@@@hl@@@ / @@@endhl@@@）、解码常见 HTML 实体
// 与数字实体、不换行空格转普通空格、压缩连续空白。纯函数。
QString cleanSiteText(const QString &raw);

// 识别并净化站点搜索响应 JSON（站点无关）：
//   · 顶层 results / items 数组（元素可直接是 {title,url,excerpt}，也可是
//     外层带 content 包装的形态，如知识库类 REST：content.title/_links/...）；
//   · 标题优先 content.title（干净）再退回 item.title（可能带高亮标记）；
//   · 链接优先 content._links.self（REST 地址，配了 API 模板时可直接 fetch_url），
//     否则取 item.url / item.link / content._links.webui 并以 baseOrigin 补全相对地址；
//   · 摘要取 excerpt/description/summary。
// 不是候选列表形态（非 JSON、纯对象、空数组）返回 recognized=false，调用方回退整段原文。
SiteSearchFormatResult formatSiteSearchJson(const QByteArray &body,
                                             const QString &baseOrigin = QString(),
                                             int maxHits = 12);

// 把候选列表转成模型易读的编号文本（标题 / 链接 / 摘要）。
QString siteSearchHitsToText(const SiteSearchFormatResult &r);

// 展开站点检索模板（D-108）：{scheme}/{host}/{query} 占位符，query 自动 URL 编码。
QString expandSearchUrl(const QString &tpl, const QString &scheme,
                        const QString &host, const QString &query);

// 判定检索模板用 http 还是 https：
//   · 模板字面以 http:// 开头 → http；https:// 开头 → https；
//   · 否则用用户配令牌时填写的站点地址协议（siteScheme：http/https，可为空）；
//   · 都没有 → https。
QString resolveSiteScheme(const QString &tpl, const QString &siteScheme);

struct SiteApiUrlResult {
    QString url;
    QString error;
};

// 展开站点 API URL 模板（D-102）：{scheme}/{host}/{path}/{query}/{seg:N}/{title}
// 以及 T-997 新增 {param:name}（取链接 URL 查询参数 name 的值并 URL 编码，缺省为空）。
// 展开后仍含未识别占位符 `{` → error 给出原因、url 为空。
SiteApiUrlResult expandSiteApiTemplate(const QString &apiTemplate, const QUrl &pageUrl);

} // namespace DeskMate

#endif // SITESEARCHFORMAT_H
