#ifndef HTMLTOTEXT_H
#define HTMLTOTEXT_H

#include <QString>

namespace DeskMate {

// HTML → 纯文本（D-101 / T-984）：纯函数，供 fetch_url 把网页正文交给模型。
//
// 为什么需要：模型上下文按 token 计费且有上限，整页 HTML（含脚本/样式/导航）
// 既贵又噪。这里做**保守的确定性剥离**——不引第三方解析器（零依赖铁律），
// 用正则+状态扫描剥掉非正文部分，保留可读文本。
//
// 已知局限（如实告知，不装作完美）：
//   · SPA/JS 渲染页剥完可能只剩空壳 → 调用方检测文本过短时如实报"需浏览器渲染"；
//   · 表格结构会丢失（保留单元格文本顺序）；
//   · 不执行任何脚本、不解析 CSS 选择器。
//
// maxChars：输出上限（默认 12000 字符）。超出截断并返回 truncated=true，
// 调用方必须把"已截断"告知模型，防止它把不完整正文当完整内容。
struct HtmlTextResult {
    QString text;
    QString title;        // <title> 内容（供来源标注）
    bool truncated = false;
};

HtmlTextResult htmlToText(const QString &html, int maxChars = 12000);

} // namespace DeskMate

#endif // HTMLTOTEXT_H
