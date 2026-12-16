#ifndef FEISHUERRORTEXT_H
#define FEISHUERRORTEXT_H

#include <QByteArray>
#include <QString>

namespace DeskMate {

// 飞书 API 错误响应 → 用户可操作的中文文案（T-950 / D2 抽出的纯函数）。
// 两套错误格式并存：OAuth {error,error_description,code} / OpenAPI {code,msg}。
// redirectUri 由调用方传入（20029 回调地址错误时展示），解耦静态依赖便于单测。
QString feishuDescribeApiError(const QByteArray &body, const QString &redirectUri);

} // namespace DeskMate

#endif // FEISHUERRORTEXT_H
