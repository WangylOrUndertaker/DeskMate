#ifndef FEISHUDOCSEARCH_H
#define FEISHUDOCSEARCH_H

#include <QByteArray>
#include <QString>
#include <QStringList>

namespace DeskMate {

// T-1035 / D-140：飞书云文档/知识库正文搜索的纯函数层（仅 QtCore，可无头单测）。
//
// 接口：POST https://open.feishu.cn/open-apis/search/v2/doc_wiki/search
//   · scope：search:docs:read（搜索云文档）
//   · doc_filter / wiki_filter 至少传一个；only_title 缺省 false = 按正文全文检索
//   · 返回 res_units[].{title_highlighted, summary_highlighted, entity_type,
//     result_meta{doc_types,url,token,owner_name,update_time,...}}，高亮标签为 <h>/<hb>

// 从用户一句话里抽搜索关键词（去掉触发词/语气词/引号）。
// 抽不到返回空串（调用方据此反问用户）。
QString extractFeishuDocSearchQuery(const QString &text);

// 构造搜索请求体（JSON 字节）。query 为空时返回空字节。
// doc_filter 与 wiki_filter 同时传，only_title=false（全文搜索正文），page_size 给定。
QByteArray buildFeishuDocSearchBody(const QString &query, int pageSize = 15);

// 解析并格式化搜索响应：清洗 <h>/<hb> 高亮标签与 HTML 实体，
// 输出模型易读的编号文本（标题/类型/链接/摘要）。返回 false 时 errorOut 为中文原因。
// query 仅用于结果头与"无结果"文案。
bool formatFeishuDocSearchResult(const QByteArray &body,
                                 const QString &query,
                                 QString *textOut,
                                 QString *errorOut);

// 清洗搜索高亮文本：去 <h>/<hb> 标签、解码 HTML 实体、压缩空白。纯函数。
QString cleanFeishuHighlight(const QString &raw);

} // namespace DeskMate

#endif // FEISHUDOCSEARCH_H
