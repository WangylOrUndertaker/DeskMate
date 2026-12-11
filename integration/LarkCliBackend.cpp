#include "integration/LarkCliBackend.h"
#include "integration/FeishuCapabilities.h"

#include <QProcess>
#include <QStandardPaths>
#include <QFileInfo>
#include <QDir>
#include <QTemporaryDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QDate>
#include <QDebug>

namespace SpiritPet {

namespace {

// 定位 lark-cli 并返回**执行体 + 前置参数**。
//
// 【踩坑记录，别退回】（2026-12-11 实测，四轮排查才定位）
// npm 的 cli-connector-packages 目录下有：
//   lark-cli       ← #!/bin/sh 脚本，Windows 无法执行
//   lark-cli.cmd   ← 批处理包装，内部用 `node` 跑 run.js
//   lark-cli.ps1   ← PowerShell 包装
// 三个陷阱依次踩过：
//   ① 取到无扩展名的 sh 脚本 → QProcess 静默无输出；
//   ② 自己套 cmd.exe /c 加引号 → "The filename... syntax is incorrect"，引号破坏命令；
//   ③ 取到 .cmd 后仍失败 → .cmd 内部调用裸 `node`，而灵宠由资源管理器/PowerShell 启动，
//      **PATH 里没有 node 目录**（那是 WorkBuddy 给 Bash 注入的），于是 .cmd 跑空。
// 最终方案：不经任何包装，直接用 node 执行 run.js，且 node 路径显式解析——
// 这样既不依赖 PATH 里的 node，也不受 .cmd 的引号/环境问题影响。
struct CliLaunch
{
    QString program;        // 实际执行的可执行文件
    QStringList preArgs;    // 放在命令参数之前的固定参数（run.js 路径）
};

QString findNodeExe()
{
#ifdef Q_OS_WIN
    // WorkBuddy 自带的 node（版本目录名会变，取最新一个即可）
    const QString versionsDir = QDir::homePath()
        + QStringLiteral("/.workbuddy/binaries/node/versions");
    const QStringList vdirs = QDir(versionsDir).entryList(QDir::Dirs | QDir::NoDotAndDotDot,
                                                          QDir::Name | QDir::Reversed);
    for (const QString &v : vdirs) {
        const QString cand = versionsDir + QLatin1Char('/') + v + QStringLiteral("/node.exe");
        if (QFileInfo::exists(cand))
            return cand;
    }
#endif
    return QStandardPaths::findExecutable(QStringLiteral("node"));
}

QString findRunJs()
{
    const QString base = QDir::homePath()
        + QStringLiteral("/.workbuddy/binaries/node/cli-connector-packages");
    const QString cand = base
        + QStringLiteral("/node_modules/@larksuite/cli/scripts/run.js");
    return QFileInfo::exists(cand) ? cand : QString();
}

// lark-cli 真正的原生入口（50MB 单文件 exe，不需要 node、不依赖 PATH）。
// 这是最终采用的方式：它在 lark-cli 自己的日志里就是实际执行的进程。
QString findNativeExe()
{
    const QString base = QDir::homePath()
        + QStringLiteral("/.workbuddy/binaries/node/cli-connector-packages");
    const QStringList candidates = {
        base + QStringLiteral("/node_modules/@larksuite/cli/bin/lark-cli.exe"),
        base + QStringLiteral("/node_modules/@larksuite/cli/bin/lark-cli"),
    };
    for (const QString &c : candidates) {
        if (QFileInfo::exists(c))
            return c;
    }
    return QString();
}

// 返回可直接启动的 lark-cli 调用方式；空 program 表示不可用
CliLaunch resolveLarkCli()
{
    CliLaunch out;

    // 首选：原生 exe。实测这是唯一稳定可用的方式——
    // run.js 方式在本进程内 exit=5 且无任何输出（原因未明，可能是该脚本对 stdin/tty 的假设），
    // .cmd 方式依赖 PATH 里有 node（灵宠进程没有）。
    const QString native = findNativeExe();
    if (!native.isEmpty()) {
        out.program = native;
        return out;
    }

    // 退路 1：node + run.js
    const QString node = findNodeExe();
    const QString runJs = findRunJs();
    if (!node.isEmpty() && !runJs.isEmpty()) {
        out.program = node;
        out.preArgs << runJs;
        return out;
    }

    // 退路 2：直接执行 .cmd（仅当 PATH 里有 node 时才能工作）
#ifdef Q_OS_WIN
    const QStringList dirs = qEnvironmentVariable("PATH").split(
        QLatin1Char(';'), Qt::SkipEmptyParts);
    for (const QString &d : dirs) {
        const QString cand = QDir(d).filePath(QStringLiteral("lark-cli.cmd"));
        if (QFileInfo::exists(cand)) {
            out.program = cand;
            return out;
        }
    }
    const QString cmd = QStandardPaths::findExecutable(QStringLiteral("lark-cli.cmd"));
    if (!cmd.isEmpty()) {
        out.program = cmd;
        return out;
    }
#else
    out.program = QStandardPaths::findExecutable(QStringLiteral("lark-cli"));
#endif
    return out;
}

// CLI 输出的是 {"ok":bool,"identity":"user","data":{...}} 或 {"ok":false,"error":{...}}
// 只依赖这三个稳定字段：ok / data / error。其余字段随 CLI 版本变化，一律不读。

QString errorMessageFrom(const QJsonObject &root)
{
    const QJsonObject err = root.value(QStringLiteral("error")).toObject();
    const QString msg = err.value(QStringLiteral("message")).toString();
    const QString subtype = err.value(QStringLiteral("subtype")).toString();
    const int code = err.value(QStringLiteral("code")).toInt();

    // 缺权限是最常见的一类，必须给"缺哪个 scope + 怎么补"，不然用户完全无法自行修复
    const QJsonArray missing = err.value(QStringLiteral("missing_scopes")).toArray();
    QStringList missingList;
    for (const QJsonValue &v : missing)
        missingList << v.toString();
    // 飞书应用身份缺权限时只给 code 99991672，没有 missing_scopes 字段
    if (code == 99991672 && missingList.isEmpty())
        missingList << QStringLiteral("attendance:task:readonly");

    if (!missingList.isEmpty() || code == 99991672) {
        return QStringLiteral("缺少飞书权限：%1。%2")
            .arg(missingList.join(QStringLiteral("、")),
                 msg.isEmpty() ? QStringLiteral("请在飞书开发者后台为应用申请该权限并发布版本。") : msg);
    }
    if (subtype == QLatin1String("missing_scope"))
        return msg.isEmpty() ? QStringLiteral("飞书授权不含所需权限") : msg;
    if (msg.isEmpty())
        return QStringLiteral("飞书接口返回失败（code=%1）").arg(code);
    return msg;
}

} // namespace

LarkCliBackend::LarkCliBackend()
    : m_employeeNo(QStringLiteral("C2503003"))
{
}

QString LarkCliBackend::displayName() const
{
    return QStringLiteral("通过本机 lark-cli 连接");
}

bool LarkCliBackend::available() const
{
    if (!m_exeOverride.isEmpty())
        return true;
    if (resolveLarkCli().program.isEmpty()) {
        m_unavailableReason = QStringLiteral(
            "没有找到 lark-cli。它由 WorkBuddy 安装；请确认命令行里能运行 `lark-cli --version`。");
        return false;
    }
    m_unavailableReason.clear();
    return true;
}

QString LarkCliBackend::unavailableReason() const
{
    return m_unavailableReason;
}

bool LarkCliBackend::runCommand(const QStringList &args, QJsonObject *out, QString *errorOut)
{
    if (!available()) {
        if (errorOut)
            *errorOut = m_unavailableReason;
        return false;
    }

    // 解析执行方式（详见 resolveLarkCli 上方的踩坑记录）
    CliLaunch launch;
    if (!m_exeOverride.isEmpty()) {
        launch.program = m_exeOverride;
    } else {
        launch = resolveLarkCli();
    }
    if (launch.program.isEmpty()) {
        if (errorOut)
            *errorOut = m_unavailableReason.isEmpty()
                ? QStringLiteral("找不到 lark-cli") : m_unavailableReason;
        return false;
    }

    QProcess p;
    p.setProgram(launch.program);
    p.setArguments(launch.preArgs + args);
    p.setProcessChannelMode(QProcess::SeparateChannels);
    p.start();

    if (!p.waitForStarted(kTimeoutMs)) {
        if (errorOut)
            *errorOut = QStringLiteral("无法启动 lark-cli：%1").arg(p.errorString());
        return false;
    }
    if (!p.waitForFinished(kTimeoutMs)) {
        p.kill();
        p.waitForFinished(2000);
        if (errorOut)
            *errorOut = QStringLiteral("飞书查询超时（超过 %1 秒），请检查网络").arg(kTimeoutMs / 1000);
        return false;
    }

    const QByteArray stdoutBytes = p.readAllStandardOutput();
    const QByteArray stderrBytes = p.readAllStandardError();

    // 【沙箱/受限环境识别】子进程"启动成功"但立刻以非 0 退出、且标准输出与错误**全为空**。
    // 实测依据（2026-12-11，本机）：在该受限环境里连 `cmd.exe /c echo hi` 都返回 exit=5 + 空输出，
    // 而同一个 lark-cli 可执行文件在普通终端/独立程序中运行 exit=0 并返回真实数据。
    // 说明这是环境隔离禁止子进程，而非 lark-cli 或参数问题。
    // 不单独识别的话，用户只会看到"内容无法识别"，完全无从下手。
    if (stdoutBytes.isEmpty() && stderrBytes.isEmpty() && p.exitCode() != 0) {
        qWarning() << "[Feishu] 子进程无输出退出 exit=" << p.exitCode()
                   << "program=" << launch.program;
        if (errorOut) {
            *errorOut = QStringLiteral(
                "无法运行 lark-cli（退出码 %1，且没有任何输出）。"
                "当前环境似乎禁止程序启动子进程（例如安全沙箱限制）。"
                "请在正常的桌面环境中运行灵宠，或检查安全软件的拦截记录。")
                .arg(p.exitCode());
        }
        return false;
    }

    QJsonParseError parseErr{};
    const QJsonDocument doc = QJsonDocument::fromJson(stdoutBytes, &parseErr);
    if (parseErr.error != QJsonParseError::NoError || !doc.isObject()) {
        // 解析失败必须保留原始输出到日志：否则用户只看到"格式无法识别"，无从排查
        qWarning() << "[Feishu] lark-cli 输出无法解析:" << parseErr.errorString()
                   << "exit=" << p.exitCode() << p.exitStatus()
                   << "\nstdout:" << stdoutBytes.left(2000)
                   << "\nstderr:" << stderrBytes.left(2000);
        if (errorOut)
            *errorOut = QStringLiteral("飞书返回的内容无法识别（可能是 lark-cli 版本不匹配）");
        return false;
    }

    const QJsonObject root = doc.object();
    if (!root.value(QStringLiteral("ok")).toBool(false)) {
        if (errorOut)
            *errorOut = errorMessageFrom(root);
        return false;
    }
    if (out)
        *out = root;
    return true;
}

bool LarkCliBackend::runCommandWithJson(const QStringList &baseArgs,
                                        const QVector<QPair<QString, QString>> &jsonFiles,
                                        QJsonObject *out,
                                        QString *errorOut)
{
    // JSON 走临时文件 + @file 传给 CLI。
    //
    // 为什么不能直接放命令行：JSON 里满是双引号，而 Windows 的命令行参数由
    // 运行时做引号转义；node 侧的参数解析与 cmd 的转义规则不同，实测直接传会
    // 得到 exit=5、stdout/stderr 全空（"illegal value"），且**看不出是哪一步出错**。
    // @file 是 lark-cli 原生支持的输入方式，命令行里只剩一个纯路径，彻底绕开引号。
    QTemporaryDir tmpDir(QDir::tempPath() + QStringLiteral("/spiritpet-feishu-XXXXXX"));
    if (!tmpDir.isValid()) {
        if (errorOut)
            *errorOut = QStringLiteral("无法创建临时目录，飞书查询未发出");
        return false;
    }

    QStringList args = baseArgs;
    for (int i = 0; i < jsonFiles.size(); ++i) {
        const QString path = tmpDir.filePath(QStringLiteral("p%1.json").arg(i));
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly)) {
            if (errorOut)
                *errorOut = QStringLiteral("无法写入临时参数文件，飞书查询未发出");
            return false;
        }
        const QByteArray payload = jsonFiles.at(i).second.toUtf8();
        const qint64 wrote = f.write(payload);
        f.close();
        // 诊断：确认文件真的写成功且内容一致（曾怀疑 @file 内容为空导致 exit=5）
        qInfo().noquote() << "[Feishu] 参数文件" << path << "应写" << payload.size()
                          << "实写" << wrote;
        args << jsonFiles.at(i).first << (QStringLiteral("@") + path);
    }
    return runCommand(args, out, errorOut);
}

bool LarkCliBackend::probe(QString *errorOut)
{
    // 探测用最轻的一次真实调用：查今天的考勤。只关心"能不能通"，
    // 不关心有没有数据（没有数据也是通的）。
    // 不用 `auth status`——它只反映本地登录态，token 失效时照样说 ready。
    const QString dateStr = QDate::currentDate().toString(QStringLiteral("yyyyMMdd"));

    QVector<QPair<QString, QString>> jsonFiles;
    jsonFiles.append({QStringLiteral("--params"),
                      QStringLiteral("{\"employee_type\":\"employee_no\"}")});
    jsonFiles.append({QStringLiteral("--data"),
                      QStringLiteral("{\"check_date_from\":%1,\"check_date_to\":%1,\"user_ids\":[\"%2\"]}")
                          .arg(dateStr, m_employeeNo)});

    const QStringList base = {
        QStringLiteral("attendance"), QStringLiteral("user_tasks"), QStringLiteral("query"),
        QStringLiteral("--as"), QStringLiteral("user"),
    };

    QJsonObject result;
    QString err;
    if (!runCommandWithJson(base, jsonFiles, &result, &err)) {
        if (errorOut)
            *errorOut = err;
        return false;
    }
    return true;
}

bool LarkCliBackend::call(const QString &capability,
                          const QJsonObject &params,
                          QJsonValue *result,
                          QString *errorOut)
{
    const FeishuCapability *cap = findFeishuCapability(capability);
    if (!cap) {
        if (errorOut)
            *errorOut = QStringLiteral("不支持的能力：%1").arg(capability);
        return false;
    }

    QStringList base;
    QVector<QPair<QString, QString>> jsonFiles;

    if (capability == QLatin1String("attendance")) {
        // 日期区间：默认最近 7 天（含今天）
        QDate from = QDate::fromString(params.value(QStringLiteral("from")).toString(), Qt::ISODate);
        QDate to = QDate::fromString(params.value(QStringLiteral("to")).toString(), Qt::ISODate);
        if (!from.isValid())
            from = QDate::currentDate().addDays(-6);
        if (!to.isValid())
            to = QDate::currentDate();
        if (from > to) {
            if (errorOut)
                *errorOut = QStringLiteral("开始日期不能晚于结束日期");
            return false;
        }
        // 飞书限制单次查询跨度；超过 30 天直接拦下并说清原因，不静默截断
        if (from.daysTo(to) > 30) {
            if (errorOut)
                *errorOut = QStringLiteral("查询区间最多 30 天（当前 %1 天），请缩小范围")
                                .arg(from.daysTo(to) + 1);
            return false;
        }

        const QString employeeNo = params.value(QStringLiteral("employeeNo")).toString().isEmpty()
            ? m_employeeNo
            : params.value(QStringLiteral("employeeNo")).toString();

        base << QStringLiteral("attendance") << QStringLiteral("user_tasks") << QStringLiteral("query")
             << QStringLiteral("--as") << QStringLiteral("user");
        jsonFiles.append({QStringLiteral("--params"),
                          QStringLiteral("{\"employee_type\":\"employee_no\"}")});
        jsonFiles.append({QStringLiteral("--data"),
                          QStringLiteral("{\"check_date_from\":%1,\"check_date_to\":%2,\"user_ids\":[\"%3\"]}")
                              .arg(from.toString(QStringLiteral("yyyyMMdd")),
                                   to.toString(QStringLiteral("yyyyMMdd")),
                                   employeeNo)});
    } else if (capability == QLatin1String("todo")) {
        base << QStringLiteral("task") << QStringLiteral("tasks") << QStringLiteral("list")
             << QStringLiteral("--as") << QStringLiteral("user");
    } else if (capability == QLatin1String("calendar")) {
        base << QStringLiteral("calendar") << QStringLiteral("calendars") << QStringLiteral("list")
             << QStringLiteral("--as") << QStringLiteral("user");
    } else {
        // 能力表新增了但本后端没实现——必须明确报错，不能返回空数据冒充成功
        if (errorOut)
            *errorOut = QStringLiteral("能力「%1」尚未接入 lark-cli 后端").arg(cap->displayName);
        return false;
    }

    QJsonObject root;
    if (!runCommandWithJson(base, jsonFiles, &root, errorOut))
        return false;

    if (result)
        *result = root.value(QStringLiteral("data"));
    return true;
}

QString LarkCliBackend::authHint(const QStringList &missingScopes)
{
    if (missingScopes.isEmpty())
        return QString();
    return QStringLiteral("lark-cli auth login --scope \"%1\"")
        .arg(missingScopes.join(QLatin1Char(' ')));
}

} // namespace SpiritPet
