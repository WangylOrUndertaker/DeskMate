#ifndef LARKCLIBACKEND_H
#define LARKCLIBACKEND_H

#include "integration/IFeishuBackend.h"
#include <QString>
#include <QVector>
#include <QPair>

namespace SpiritPet {

// 借本机 lark-cli 的授权访问飞书（REQ-232 §2.1 方案 A）。
//
// 为什么选它：用户明确要求"别让我在管理员那里重复授权"。实测本机 lark-cli 已授权
// 且 `--as user` 能查到真实打卡，而它存的 App Secret 在 keychain 里外部进程读不出来
// （cmdkey /list 无该条目）——灵宠自己走 OAuth 反而要用户重新填 secret 并扫码。
// 所以让 CLI 承担认证，灵宠只做「拼命令 → 调子进程 → 解析 JSON」。
//
// 代价与处置：CLI 由 WorkBuddy 安装，不随灵宠分发。因此本类不直接被上层引用，
// 上层只认 IFeishuBackend；将来要独立打包时再实现 DirectOAuthBackend。
class LarkCliBackend : public IFeishuBackend
{
public:
    LarkCliBackend();

    QString id() const override { return QStringLiteral("lark-cli"); }
    QString displayName() const override;
    bool available() const override;
    QString unavailableReason() const override;

    bool probe(QString *errorOut) override;
    bool call(const QString &capability,
              const QJsonObject &params,
              QJsonValue *result,
              QString *errorOut) override;
    QString authHint(const QStringList &missingScopes) override;

    // 可执行文件路径（测试可替换；默认从 PATH 找 lark-cli）
    void setExecutable(const QString &path) { m_exeOverride = path; }
    // 员工号（考勤接口需要）；默认 C2503003
    void setEmployeeNo(const QString &no) { m_employeeNo = no; }
    QString employeeNo() const { return m_employeeNo; }

    // 单次子进程调用超时（毫秒）。实测单次查询约 1.3s，20s 足够覆盖网络抖动。
    static constexpr int kTimeoutMs = 20000;

private:
    // 执行一条 lark-cli 命令，返回解析后的顶层 JSON 对象；失败时 errorOut 为中文原因
    bool runCommand(const QStringList &args, QJsonObject *out, QString *errorOut);

    // 执行一条带 JSON 参数的命令。
    // jsonFiles：参数名（"--params"/"--data"）→ JSON 文本。实现会把它们写入临时文件，
    // 以 @file 形式传给 CLI——这是为了绕开 Windows cmd 对命令行内双引号的破坏
    // （实测：JSON 直接进命令行会被吞引号，报 "illegal value" 且 stdout 为空）。
    bool runCommandWithJson(const QStringList &baseArgs,
                            const QVector<QPair<QString, QString>> &jsonFiles,
                            QJsonObject *out,
                            QString *errorOut);

    QString m_exeOverride;
    QString m_employeeNo;
    mutable QString m_unavailableReason;
};

} // namespace SpiritPet

#endif // LARKCLIBACKEND_H
