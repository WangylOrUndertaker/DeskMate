#include "integration/FeishuErrorText.h"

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
        return QStringLiteral("飞书授权已失效，请到设置页重新连接飞书");
    case 99991672:
    case 99991679:
        return QStringLiteral("飞书应用缺少所需权限（%1）。请让应用管理员在飞书开放平台为该应用开通权限并发布版本")
            .arg(msg.isEmpty() ? QStringLiteral("scope 未开通") : msg);
    case 20010:
        return QStringLiteral("你没有这个飞书应用的使用权限，请联系应用管理员添加");
    case 20003:
    case 20004:
    case 20065:
        return QStringLiteral("授权码已失效或被重复使用，请重新点「连接飞书」授权一次");
    case 20002:
        return QStringLiteral("App Secret 不正确，请到设置页重新填写飞书应用的 App Secret");
    case 20048:
        return QStringLiteral("飞书应用不存在，请检查 App ID 是否填错");
    case 20009:
    case 20069:
        return QStringLiteral("飞书应用未安装或未启用，请联系应用管理员");
    case 20029:
        return QStringLiteral("飞书拒绝了回调地址。请到飞书开放平台 → 应用 → 安全设置 → 重定向 URL，"
                              "添加：%1").arg(redirectUri);
    case 20070:
        return QStringLiteral("飞书鉴权方式冲突，请检查 App Secret 是否填错");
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
                detail += QStringLiteral("%1：%2；").arg(field, desc);
        }
        if (!detail.isEmpty()) {
            detail.chop(1);   // 去掉末尾分号
            return QStringLiteral("飞书说这次请求的字段不合法（%1）。"
                                  "这是DeskMate的接口参数写错了，请把这个提示反馈给开发者。")
                    .arg(detail);
        }
        return QStringLiteral("飞书说这次请求的字段不合法（错误码 99992402）。"
                              "通常是接口参数与服务端要求不一致，请反馈给开发者。");
    }
    default:
        break;
    }
    if (!msg.isEmpty())
        return QStringLiteral("飞书返回错误：%1（错误码 %2）").arg(msg, QString::number(code));
    return QStringLiteral("飞书返回了无法识别的内容，请稍后重试");
}

} // namespace DeskMate
