#include "LocalFilesExtension.h"
#include "interfaces/TextCatalog.h"
#include "core/CapabilityBus.h"
#include "core/SettingsStore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QSaveFile>
#include <QTextStream>

namespace DeskMate {

namespace {
// 单文件读取上限：256KB 文本足够覆盖绝大多数办公文档片段，
// 同时避免把超大文件塞进模型上下文（token 爆炸）或撑爆内存。
constexpr qint64 kMaxReadBytes = 256 * 1024;
// 目录列出上限：防止巨型目录把回复撑到不可读。
constexpr int kMaxDirEntries = 200;
// 单文件写入上限（D-103）：与读取同口径 256KB——办公场景的结果/摘要/规则
// 远小于此；超限如实拒绝，不静默截断（截断的"结果文件"比报错更坏）。
constexpr qint64 kMaxWriteBytes = 256 * 1024;

// 文本探测：含 NUL 字节视为二进制（拒绝读取，如实告知）。
bool looksBinary(const QByteArray &raw)
{
    return raw.contains('\0');
}

// 写入路径解析（D-103 纯函数，供单测）：
//   · 绝对路径 → 原样用（用户明确指定位置）；
//   · 相对文件名 → 落到保存根目录（settings 可配，默认 %LOCALAPPDATA%/DeskMate）；
//   · 含 .. 的相对路径 → 拒绝（防相对路径逃逸到保存目录之外）。
// 返回空串 = 非法输入。outEscaped 标记是否含 ..（调用方给专属报错）。
QString resolveWritePath(const QString &raw, const QString &saveRoot, bool *outEscaped)
{
    if (outEscaped)
        *outEscaped = false;
    const QString path = raw.trimmed();
    if (path.isEmpty())
        return QString();
    const QString norm = QDir::fromNativeSeparators(path);
    if (QFileInfo(norm).isAbsolute())
        return QDir::cleanPath(norm);
    // 相对路径：禁止 .. 段（"../x" 会逃出保存根目录）
    const QStringList parts = norm.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const QString &p : parts) {
        if (p == QLatin1String("..")) {
            if (outEscaped)
                *outEscaped = true;
            return QString();
        }
    }
    return QDir::cleanPath(saveRoot + QLatin1Char('/') + norm);
}
} // namespace

LocalFilesExtension::LocalFilesExtension(CapabilityBus *bus, SettingsStore *settings,
                                         QObject *parent)
    : QObject(parent)
    , m_bus(bus)
    , m_settings(settings)
{
}

LocalFilesExtension::~LocalFilesExtension()
{
    // shutdown() 已由 ExtensionManager 在 bus 销毁前调用；此处 m_bus 已为空，安全
}

FeatureManifest LocalFilesExtension::manifest() const
{
    FeatureManifest m;
    m.id = QStringLiteral("local-files");
    m.name = Text::Local::kManifestName;
    m.version = QStringLiteral("0.1.0");
    m.apiVersion = 1;
    return m;
}

void LocalFilesExtension::initialize()
{
    if (m_initialized)
        return;
    m_initialized = true;
    registerTools();
}

void LocalFilesExtension::setEnabled(bool enabled)
{
    if (m_enabled == enabled)
        return;
    m_enabled = enabled;
    // 启停即工具可见性：禁用时注销（/菜单与 AI 都不再看到），启用时重注册。
    if (enabled)
        registerTools();
    else
        unregisterTools();
}

void LocalFilesExtension::shutdown()
{
    unregisterTools();
    m_bus = nullptr;   // 解除对内核对象引用（铁律 12）
    m_settings = nullptr;
}

void LocalFilesExtension::unregisterTools()
{
    if (!m_bus)
        return;
    m_bus->unregisterTool(QStringLiteral("read_file"));
    m_bus->unregisterTool(QStringLiteral("list_dir"));
    m_bus->unregisterTool(QStringLiteral("write_file"));
}

void LocalFilesExtension::registerTools()
{
    if (!m_bus)
        return;

    // ---- read_file：读取本地文本文件 ----
    CapabilityBus::ToolSpec readFile;
    readFile.name = QStringLiteral("read_file");
readFile.category = QStringLiteral("files");
    readFile.title = QStringLiteral("读取文件");
    readFile.description = QStringLiteral("读取本地文本文件内容（最大256KB）。path 为绝对路径；不存在/二进制如实报错。");
    readFile.aliases = QStringList{QStringLiteral("读文件"), QStringLiteral("打开文件"), QStringLiteral("看文件")};
    readFile.synonyms = QStringList{QStringLiteral("读"), QStringLiteral("打开"), QStringLiteral("查看"),
                                    QStringLiteral("瞧"), QStringLiteral("看"), QStringLiteral("读一下"),
                                    QStringLiteral("看看"), QStringLiteral("读读"), QStringLiteral("查阅")};
    readFile.examples = QStringList{QStringLiteral("/读取文件 C:\\note.txt"),
                                    QStringLiteral("看看 C:\\note.txt 这个文件")};
    QJsonObject rparam;
    rparam.insert(QStringLiteral("name"), QStringLiteral("path"));
    rparam.insert(QStringLiteral("kind"), QStringLiteral("path"));
    readFile.params = QJsonArray{rparam};
    QJsonObject params;
    params.insert(QStringLiteral("type"), QStringLiteral("object"));
    QJsonObject props;
    QJsonObject pathProp;
    pathProp.insert(QStringLiteral("type"), QStringLiteral("string"));
    pathProp.insert(QStringLiteral("description"), QStringLiteral("文件绝对路径"));
    props.insert(QStringLiteral("path"), pathProp);
    params.insert(QStringLiteral("properties"), props);
    params.insert(QStringLiteral("required"), QJsonArray{QStringLiteral("path")});
    readFile.paramsJson = params;
    readFile.localCallable = true;
    readFile.slashUsage = QStringLiteral("/读取文件");
    readFile.directResult = false;   // 取数工具：模型据真实内容组织答案
    readFile.handler = [](const QJsonObject &args) -> QJsonObject {
        QJsonObject out;
        const QString path = args.value(QStringLiteral("path")).toString().trimmed();
        if (path.isEmpty()) {
            out.insert(QStringLiteral("ok"), false);
            out.insert(QStringLiteral("error"), Text::Local::kReadNeedPath);
            return out;
        }
        QFileInfo fi(path);
        if (!fi.isAbsolute()) {
            out.insert(QStringLiteral("ok"), false);
            out.insert(QStringLiteral("error"), Text::Local::kNeedAbsolute.arg(path));
            return out;
        }
        if (!fi.exists() || !fi.isFile()) {
            out.insert(QStringLiteral("ok"), false);
            out.insert(QStringLiteral("error"), Text::Local::kFileMissing.arg(path));
            return out;
        }
        if (fi.size() > kMaxReadBytes) {
            out.insert(QStringLiteral("ok"), false);
            out.insert(QStringLiteral("error"),
                       Text::Local::kFileTooLarge
                           .arg(fi.size() / 1024).arg(kMaxReadBytes / 1024));
            return out;
        }
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) {
            out.insert(QStringLiteral("ok"), false);
            out.insert(QStringLiteral("error"), Text::Local::kFileOpenFail.arg(path));
            return out;
        }
        const QByteArray raw = f.readAll();
        f.close();
        if (looksBinary(raw)) {
            out.insert(QStringLiteral("ok"), false);
            out.insert(QStringLiteral("error"), Text::Local::kFileBinary.arg(path));
            return out;
        }
        out.insert(QStringLiteral("ok"), true);
        out.insert(QStringLiteral("result"), QString::fromUtf8(raw));
        return out;
    };
    m_bus->registerTool(readFile);

    // ---- list_dir：列出目录内容 ----
    CapabilityBus::ToolSpec listDir;
    listDir.name = QStringLiteral("list_dir");
listDir.category = QStringLiteral("files");
    listDir.title = QStringLiteral("列出目录");
    listDir.description = QStringLiteral("列出目录下的文件与子目录（最多200条）。path 为绝对路径；不存在如实报错。");
    listDir.aliases = QStringList{QStringLiteral("列目录"), QStringLiteral("看目录"), QStringLiteral("打开目录")};
    listDir.synonyms = QStringList{QStringLiteral("列出"), QStringLiteral("列"), QStringLiteral("目录里有什么"),
                                   QStringLiteral("文件夹"), QStringLiteral("看看目录"), QStringLiteral("有哪些文件")};
    listDir.examples = QStringList{QStringLiteral("/列出目录 C:\\Users"),
                                   QStringLiteral("看看 C:\\Users 里有什么")};
    QJsonObject lparam;
    lparam.insert(QStringLiteral("name"), QStringLiteral("path"));
    lparam.insert(QStringLiteral("kind"), QStringLiteral("path"));
    listDir.params = QJsonArray{lparam};
    QJsonObject dparams;
    dparams.insert(QStringLiteral("type"), QStringLiteral("object"));
    QJsonObject dprops;
    QJsonObject dpathProp;
    dpathProp.insert(QStringLiteral("type"), QStringLiteral("string"));
    dpathProp.insert(QStringLiteral("description"), QStringLiteral("目录绝对路径"));
    dprops.insert(QStringLiteral("path"), dpathProp);
    dparams.insert(QStringLiteral("properties"), dprops);
    dparams.insert(QStringLiteral("required"), QJsonArray{QStringLiteral("path")});
    listDir.paramsJson = dparams;
    listDir.localCallable = true;
    listDir.slashUsage = QStringLiteral("/列出目录");
    listDir.directResult = false;
    listDir.handler = [](const QJsonObject &args) -> QJsonObject {
        QJsonObject out;
        const QString path = args.value(QStringLiteral("path")).toString().trimmed();
        if (path.isEmpty()) {
            out.insert(QStringLiteral("ok"), false);
            out.insert(QStringLiteral("error"), Text::Local::kDirNeedPath);
            return out;
        }
        QFileInfo fi(path);
        if (!fi.isAbsolute()) {
            out.insert(QStringLiteral("ok"), false);
            out.insert(QStringLiteral("error"), Text::Local::kNeedAbsolute.arg(path));
            return out;
        }
        if (!fi.exists() || !fi.isDir()) {
            out.insert(QStringLiteral("ok"), false);
            out.insert(QStringLiteral("error"), Text::Local::kDirMissing.arg(path));
            return out;
        }
        QDir dir(path);
        const QFileInfoList entries = dir.entryInfoList(
            QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::DirsFirst);
        QString list = Text::Local::kDirHeader.arg(path).arg(entries.size());
        int shown = 0;
        for (const QFileInfo &e : entries) {
            if (shown >= kMaxDirEntries) {
                list += Text::Local::kDirMore.arg(entries.size() - shown);
                break;
            }
            list += Text::Local::kDirItem
                        .arg(e.isDir() ? Text::Local::kDirTag : Text::Local::kFileTag,
                             e.fileName());
            ++shown;
        }
        out.insert(QStringLiteral("ok"), true);
        out.insert(QStringLiteral("result"), list.trimmed());
        return out;
    };
    m_bus->registerTool(listDir);

    // ---- write_file：写入本地文本文件（D-103 / T-986）----
    // 用户拍板：「支持本地文件写入，写入路径在设置页配置……默认保存路径在
    // %LOCALAPPDATA%/DeskMate，没有目录就创建，有目录就直接写入，但这个目录需要支持修改。」
    // 动作回执类（B8）：写没写成是确定事实，directResult=true 直呈防模型编造。
    CapabilityBus::ToolSpec writeFile;
    writeFile.name = QStringLiteral("write_file");
    writeFile.category = QStringLiteral("files");
    writeFile.title = QStringLiteral("写入文件");
    writeFile.description = QStringLiteral(
        "把文本内容写入本地文件。path 为文件名（保存到设置页配置的保存目录，默认 "
        "%LOCALAPPDATA%/DeskMate）或绝对路径；content 为要写入的文本。"
        "目录不存在会自动创建；同名文件覆盖。写入结果直接回执。");
    writeFile.aliases = QStringList{QStringLiteral("写文件"), QStringLiteral("保存文件"),
                                    QStringLiteral("存文件"), QStringLiteral("导出文件")};
    writeFile.synonyms = QStringList{QStringLiteral("写"), QStringLiteral("保存"), QStringLiteral("存"),
                                     QStringLiteral("导出"), QStringLiteral("写入"), QStringLiteral("存到"),
                                     QStringLiteral("写到"), QStringLiteral("落盘")};
    writeFile.examples = QStringList{QStringLiteral("/写入文件 结果.txt"),
                                     QStringLiteral("把这段总结保存到 报告.txt")};
    QJsonObject wpPath, wpContent;
    wpPath.insert(QStringLiteral("name"), QStringLiteral("path"));
    wpPath.insert(QStringLiteral("kind"), QStringLiteral("path"));
    wpContent.insert(QStringLiteral("name"), QStringLiteral("content"));
    wpContent.insert(QStringLiteral("kind"), QStringLiteral("nl"));
    writeFile.params = QJsonArray{wpPath, wpContent};
    QJsonObject wparams;
    wparams.insert(QStringLiteral("type"), QStringLiteral("object"));
    QJsonObject wprops;
    QJsonObject wpathProp;
    wpathProp.insert(QStringLiteral("type"), QStringLiteral("string"));
    wpathProp.insert(QStringLiteral("description"),
                     QStringLiteral("文件名（落到保存目录）或绝对路径"));
    wprops.insert(QStringLiteral("path"), wpathProp);
    QJsonObject wcontentProp;
    wcontentProp.insert(QStringLiteral("type"), QStringLiteral("string"));
    wcontentProp.insert(QStringLiteral("description"), QStringLiteral("要写入的文本内容"));
    wprops.insert(QStringLiteral("content"), wcontentProp);
    wparams.insert(QStringLiteral("properties"), wprops);
    wparams.insert(QStringLiteral("required"),
                   QJsonArray{QStringLiteral("path"), QStringLiteral("content")});
    writeFile.paramsJson = wparams;
    writeFile.localCallable = true;
    writeFile.slashUsage = QStringLiteral("/写入文件");
    writeFile.directResult = true;   // 动作回执类：写没写成直呈防编造（B8）
    SettingsStore *settings = m_settings;
    writeFile.handler = [settings](const QJsonObject &args) -> QJsonObject {
        QJsonObject out;
        auto fail = [&out](const QString &err) {
            out.insert(QStringLiteral("ok"), false);
            out.insert(QStringLiteral("error"), err);
            return out;
        };
        const QString rawPath = args.value(QStringLiteral("path")).toString().trimmed();
        const QString content = args.value(QStringLiteral("content")).toString();
        if (rawPath.isEmpty())
            return fail(Text::Local::kWriteNeedPath);
        if (content.isEmpty())
            return fail(Text::Local::kWriteNeedContent);
        const QByteArray bytes = content.toUtf8();
        if (bytes.size() > kMaxWriteBytes)
            return fail(Text::Local::kWriteTooLarge
                            .arg(bytes.size() / 1024).arg(kMaxWriteBytes / 1024));

        const QString saveRoot = settings ? settings->saveDir()
                                          : SettingsStore::defaultSaveDir();
        bool escaped = false;
        const QString target = resolveWritePath(rawPath, saveRoot, &escaped);
        if (target.isEmpty()) {
            if (escaped)
                return fail(QStringLiteral("相对路径不能含 ..（会逃出保存目录）：%1").arg(rawPath));
            return fail(Text::Local::kWriteNeedPath);
        }

        // 目录不存在自动创建（用户拍板：没有就建、有就直接写）
        const QFileInfo fi(target);
        QDir dir = fi.absoluteDir();
        if (!dir.exists() && !dir.mkpath(QStringLiteral(".")))
            return fail(Text::Local::kWriteMkdirFail.arg(dir.absolutePath()));

        const bool existed = fi.exists();
        // QSaveFile：先写临时文件再原子替换，避免写一半失败留下半截文件
        QSaveFile f(target);
        if (!f.open(QIODevice::WriteOnly))
            return fail(Text::Local::kWriteFail.arg(target, f.errorString()));
        if (f.write(bytes) != bytes.size()) {
            f.cancelWriting();
            return fail(Text::Local::kWriteFail.arg(target, f.errorString()));
        }
        if (!f.commit())
            return fail(Text::Local::kWriteFail.arg(target, f.errorString()));

        QString msg = Text::Local::kWriteOk.arg(target).arg(bytes.size());
        if (existed)
            msg += Text::Local::kWriteOverwrite;
        out.insert(QStringLiteral("ok"), true);
        out.insert(QStringLiteral("result"), msg);
        return out;
    };
    m_bus->registerTool(writeFile);
}

} // namespace DeskMate
