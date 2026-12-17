#include "LocalFilesExtension.h"
#include "interfaces/TextCatalog.h"
#include "core/CapabilityBus.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QTextStream>

namespace DeskMate {

namespace {
// 单文件读取上限：256KB 文本足够覆盖绝大多数办公文档片段，
// 同时避免把超大文件塞进模型上下文（token 爆炸）或撑爆内存。
constexpr qint64 kMaxReadBytes = 256 * 1024;
// 目录列出上限：防止巨型目录把回复撑到不可读。
constexpr int kMaxDirEntries = 200;

// 文本探测：含 NUL 字节视为二进制（拒绝读取，如实告知）。
bool looksBinary(const QByteArray &raw)
{
    return raw.contains('\0');
}
} // namespace

LocalFilesExtension::LocalFilesExtension(CapabilityBus *bus, QObject *parent)
    : QObject(parent)
    , m_bus(bus)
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
}

void LocalFilesExtension::unregisterTools()
{
    if (!m_bus)
        return;
    m_bus->unregisterTool(QStringLiteral("read_file"));
    m_bus->unregisterTool(QStringLiteral("list_dir"));
}

void LocalFilesExtension::registerTools()
{
    if (!m_bus)
        return;

    // ---- read_file：读取本地文本文件 ----
    CapabilityBus::ToolSpec readFile;
    readFile.name = QStringLiteral("read_file");
    readFile.title = QStringLiteral("读取文件");
    readFile.description = QStringLiteral(
        "读取本地文本文件内容（UTF-8，最大 256KB）。用户要查看/分析某个本地文件时调用。"
        "path 必须是绝对路径；文件不存在或为二进制时如实报错，不要编造内容。");
    QJsonObject params;
    params.insert(QStringLiteral("type"), QStringLiteral("object"));
    QJsonObject props;
    QJsonObject pathProp;
    pathProp.insert(QStringLiteral("type"), QStringLiteral("string"));
    pathProp.insert(QStringLiteral("description"), QStringLiteral("文件绝对路径，如 C:\\Users\\me\\note.txt"));
    props.insert(QStringLiteral("path"), pathProp);
    params.insert(QStringLiteral("properties"), props);
    params.insert(QStringLiteral("required"), QJsonArray{QStringLiteral("path")});
    readFile.paramsJson = params;
    readFile.localCallable = true;
    readFile.slashUsage = QStringLiteral("/读取文件 <文件绝对路径>");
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
    listDir.title = QStringLiteral("列出目录");
    listDir.description = QStringLiteral(
        "列出本地目录下的文件与子目录（最多 200 条）。用户想看某个文件夹里有什么时调用。"
        "path 必须是绝对路径；目录不存在时如实报错。");
    QJsonObject dparams;
    dparams.insert(QStringLiteral("type"), QStringLiteral("object"));
    QJsonObject dprops;
    QJsonObject dpathProp;
    dpathProp.insert(QStringLiteral("type"), QStringLiteral("string"));
    dpathProp.insert(QStringLiteral("description"), QStringLiteral("目录绝对路径，如 C:\\Users\\me\\Documents"));
    dprops.insert(QStringLiteral("path"), dpathProp);
    dparams.insert(QStringLiteral("properties"), dprops);
    dparams.insert(QStringLiteral("required"), QJsonArray{QStringLiteral("path")});
    listDir.paramsJson = dparams;
    listDir.localCallable = true;
    listDir.slashUsage = QStringLiteral("/列出目录 <目录绝对路径>");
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
}

} // namespace DeskMate
