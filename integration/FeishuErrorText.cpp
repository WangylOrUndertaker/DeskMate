#include "integration/FeishuErrorText.h"
#include "interfaces/TextCatalog.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonValue>

namespace DeskMate {

QString feishuDescribeApiError(const QByteArray &body, const QString &redirectUri)
{
    const QJsonObject o = QJsonDocument::fromJson(body).object();
    const int code = o.value(QStringLiteral("code")).toInt();
    // 飞书两套错误格式并存（已实测）：
    //   OAuth 端点：{"error":"invalid_grant","error_description":"...","code":20003}
    //   OpenAPI  ：{"code":99991672,"msg":"..."}
    // 只读 msg 会让 OAuth 那套的错误全变成"无法识别"，用户看不到真正原因。
    QString msg = o.value(QStringLiteral("msg")).toString();
    if (msg.isEmpty())
        msg = o.value(QStringLiteral("error_description")).toString();
    if (msg.isEmpty())
        msg = o.value(QStringLiteral("error")).toString();

    switch (code) {
    case 99991668:
    case 20005:
    case 20014:
        return Text::FeishuErr::kAuthExpired;
    case 99991672:
    case 99991679:
        return Text::FeishuErr::kScopeMissing
            .arg(msg.isEmpty() ? Text::FeishuErr::kScopeDefault : msg);
    case 20010:
        return Text::FeishuErr::kNoPermission;
    case 20003:
    case 20004:
    case 20065:
        return Text::FeishuErr::kCodeExpired;
    case 20002:
        return Text::FeishuErr::kBadSecret;
    case 20048:
        return Text::FeishuErr::kAppNotFound;
    case 20009:
    case 20069:
        return Text::FeishuErr::kAppDisabled;
    case 20029:
        return Text::FeishuErr::kRedirectRejected.arg(redirectUri);
    case 20070:
        return Text::FeishuErr::kAuthConflict;
    case 99992402: {
        // field validation failed：飞书把"哪个字段错了、合法值有哪些"放在
        // error.field_violations 里，把可操作的信息挖出来给用户，
        // 而不是只回一句 "field validation failed"（T-248）。
        QString detail;
        const QJsonObject errObj = o.value(QStringLiteral("error")).toObject();
        const QJsonArray violations = errObj.value(QStringLiteral("field_violations")).toArray();
        for (const QJsonValue &v : violations) {
            const QJsonObject f = v.toObject();
            const QString field = f.value(QStringLiteral("field")).toString();
            const QString desc  = f.value(QStringLiteral("description")).toString();
            if (!field.isEmpty())
                detail += Text::FeishuErr::kFieldDetail.arg(field, desc);
        }
        if (!detail.isEmpty()) {
            detail.chop(1);   // 去掉末尾分号
            return Text::FeishuErr::kBadField
                    .arg(detail);
        }
        return Text::FeishuErr::kBadFieldDefault;
    }
    default:
        break;
    }
    if (!msg.isEmpty())
        return Text::FeishuErr::kGenericErr.arg(msg, QString::number(code));
    return Text::FeishuErr::kUnrecognized;
}

} // namespace DeskMate
