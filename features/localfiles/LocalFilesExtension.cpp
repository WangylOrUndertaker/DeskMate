#include "LocalFilesExtension.h"
#include "interfaces/TextCatalog.h"
#include "interfaces/TextBridge.h"
#include "core/CapabilityBus.h"
#include "platform/DataPaths.h"
#include "integration/DocumentText.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QSaveFile>
#include <QTextStream>

namespace DeskMate {

namespace {
// 单次读取默认字节数（D-119）：未指定 limit 时每次读 256KB；
// 超出由 offset/limit 分段续读（读结果自带剩余与下一 offset 提示），不再一刀切拒绝大文件。
constexpr qint64 kMaxReadBytes = 256 * 1024;
// 单次读取上限：limit 超过此值按此值截断，防一次把过大内容塞进模型上下文。
constexpr qint64 kMaxReadChunkBytes = 1024 * 1024;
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

// 解析可选的非负整数参数（offset / limit）。
// 未提供（缺失 / null / 空串）→ 用默认值 *ok=true；提供但非非负整数 → *ok=false。
qint64 parseNonNegInt(const QJsonObject &args, const QString &key, qint64 def, bool *ok)
{
    *ok = true;
    if (!args.contains(key))
        return def;
    const QJsonValue v = args.value(key);
    if (v.isNull() || v.isUndefined())
        return def;
    if (v.isDouble()) {
        const double d = v.toDouble();
        if (d < 0 || d != static_cast<double>(static_cast<qint64>(d))) {
            *ok = false;
            return def;
        }
        return static_cast<qint64>(d);
    }
    if (v.isString()) {
        const QString s = v.toString().trimmed();
        if (s.isEmpty())
            return def;
        bool numOk = false;
        const qlonglong n = s.toLongLong(&numOk);
        if (!numOk || n < 0) {
            *ok = false;
            return def;
        }
        return static_cast<qint64>(n);
    }
    *ok = false;
    return def;
}

// 去掉尾部不完整的 UTF-8 多字节序列（分段续读时避免分界处出现半个汉字）。
// 返回可安全解码的前缀长度；完整时原样返回 raw.size()。
int utf8WholeLen(const QByteArray &raw)
{
    const int n = raw.size();
    for (int back = 1; back <= 3 && back <= n; ++back) {
        const unsigned char b = static_cast<unsigned char>(raw.at(n - back));
        if (b < 0x80)
            return n;                              // 尾部是 ASCII，完整
        if ((b & 0xC0) == 0x80)                    // 尾部是延续字节，继续往前找 lead
            continue;
        int expect = 2;
        if ((b & 0xF0) == 0xE0)
            expect = 3;
        else if ((b & 0xF8) == 0xF0)
            expect = 4;
        else if ((b & 0xC0) != 0xC0)
            return n;                              // 非法字节，不处理
        return (back < expect) ? (n - back) : n;   // 缺的延续字节在界外 → 截掉这半个字
    }
    return n;
}

// 参数原样展示（错误文案用）：数字/字符串原样，其它 JSON 序列化。
QString rawArgText(const QJsonObject &args, const QString &key)
{
    if (!args.contains(key) || args.value(key).isNull() || args.value(key).isUndefined())
        return QStringLiteral("0");
    const QJsonValue v = args.value(key);
    if (v.isDouble()) {
        const double d = v.toDouble();
        if (d == static_cast<double>(static_cast<qint64>(d)))
            return QString::number(static_cast<qint64>(d));
        return QString::number(d);
    }
    if (v.isString())
        return v.toString();
    return QStringLiteral("<invalid>");
}

// 写入路径解析（D-103 纯函数，供单测）：
//   · 绝对路径 → 原样用（用户明确指定位置）；
//   · 相对路径 → 落到给定根目录（write_file 传入固定的用户文件目录 DataPaths::defaultUserFilesDir()）；
//   · 含 .. 的相对路径 → 拒绝（防相对路径逃逸到给定根目录之外）。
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

// T-1018：用户文件按类别分组（用户拍板「不要平铺」）。纯文件名按扩展名路由类别子文件夹；
// 带子目录的相对路径尊重用户自己的结构，不再强加类别。
QString categoryForFile(const QString &fileName)
{
    const QString suffix = QFileInfo(fileName).suffix().toLower();
    static const QStringList docs = {QStringLiteral("txt"), QStringLiteral("md"), QStringLiteral("doc"),
                                     QStringLiteral("docx"), QStringLiteral("pdf"), QStringLiteral("rtf"),
                                     QStringLiteral("odt"), QStringLiteral("log")};
    static const QStringList sheets = {QStringLiteral("csv"), QStringLiteral("tsv"), QStringLiteral("xls"),
                                       QStringLiteral("xlsx"), QStringLiteral("ods")};
    static const QStringList images = {QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"),
                                       QStringLiteral("gif"), QStringLiteral("bmp"), QStringLiteral("webp"),
                                       QStringLiteral("svg")};
    static const QStringList code = {QStringLiteral("py"), QStringLiteral("js"), QStringLiteral("ts"),
                                     QStringLiteral("cpp"), QStringLiteral("h"), QStringLiteral("c"),
                                     QStringLiteral("hpp"), QStringLiteral("cs"), QStringLiteral("java"),
                                     QStringLiteral("go"), QStringLiteral("rs"), QStringLiteral("sh"),
                                     QStringLiteral("bat"), QStringLiteral("ps1"), QStringLiteral("qml"),
                                     QStringLiteral("html"), QStringLiteral("css")};
    static const QStringList data = {QStringLiteral("json"), QStringLiteral("xml"), QStringLiteral("yaml"),
                                     QStringLiteral("yml"), QStringLiteral("ini"), QStringLiteral("toml"),
                                     QStringLiteral("sql"), QStringLiteral("db"), QStringLiteral("sqlite")};
    if (docs.contains(suffix)) return QStringLiteral("文档");
    if (sheets.contains(suffix)) return QStringLiteral("表格");
    if (images.contains(suffix)) return QStringLiteral("图片");
    if (code.contains(suffix)) return QStringLiteral("代码");
    if (data.contains(suffix)) return QStringLiteral("数据");
    return QStringLiteral("其他");
}

QString userFileTarget(const QString &raw, const QString &userRoot, bool *outEscaped)
{
    const QString norm = QDir::fromNativeSeparators(raw.trimmed());
    if (norm.contains(QLatin1Char('/')))
        return resolveWritePath(raw, userRoot, outEscaped);
    if (outEscaped)
        *outEscaped = false;
    return QDir::cleanPath(userRoot + QLatin1Char('/') + categoryForFile(norm)
                           + QLatin1Char('/') + norm);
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
    readFile.title = TextBridge::t("#000431");
    readFile.description = QStringLiteral(
        "读取本地文件内容（默认每次 256KB，可用 offset/limit 分段续读，limit 上限 1024KB）。"
        "path 为绝对路径；docx/xlsx/pptx/pdf 支持抽取正文（按字符分段，加密文档/扫描件/损坏文件如实报错），"
        "旧版 .doc/.xls/.ppt 不支持；不存在/二进制如实报错。");
    readFile.aliases = QStringList{QStringLiteral("读文件"), QStringLiteral("打开文件"), QStringLiteral("看文件")};
    readFile.synonyms = QStringList{QStringLiteral("打开"), QStringLiteral("查看"),
                                    QStringLiteral("读一下"), QStringLiteral("看看"),
                                    QStringLiteral("读读"), QStringLiteral("查阅"),
                                    QStringLiteral("瞧一眼"), QStringLiteral("读一读")};
    readFile.examples = QStringList{TextBridge::t("#000438"),
                                    TextBridge::t("#000439")};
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
    QJsonObject offsetProp;
    offsetProp.insert(QStringLiteral("type"), QStringLiteral("integer"));
    offsetProp.insert(QStringLiteral("description"),
                      QStringLiteral("可选：起始偏移（非负整数，默认 0；文本文件按字节，docx/xlsx/pptx/pdf 抽取正文按字符）"));
    props.insert(QStringLiteral("offset"), offsetProp);
    QJsonObject limitProp;
    limitProp.insert(QStringLiteral("type"), QStringLiteral("integer"));
    limitProp.insert(QStringLiteral("description"),
                     QStringLiteral("可选：本次最多读取的量（默认 262144，上限 1048576；文本按字节，文档正文按字符）"));
    props.insert(QStringLiteral("limit"), limitProp);
    params.insert(QStringLiteral("properties"), props);
    params.insert(QStringLiteral("required"), QJsonArray{QStringLiteral("path")});
    readFile.paramsJson = params;
    readFile.localCallable = true;
    readFile.slashUsage = QStringLiteral("/读取文件");
    readFile.directResult = false;   // 取数工具：模型据真实内容组织答案
    readFile.handler = [](const QJsonObject &args) -> QJsonObject {
        QJsonObject out;
        auto fail = [&out](const QString &err) {
            out.insert(QStringLiteral("ok"), false);
            out.insert(QStringLiteral("error"), err);
            return out;
        };
        const QString path = args.value(QStringLiteral("path")).toString().trimmed();
        if (path.isEmpty())
            return fail(Text::Local::kReadNeedPath);
        QFileInfo fi(path);
        if (!fi.isAbsolute())
            return fail(Text::Local::kNeedAbsolute.arg(path));
        if (!fi.exists() || !fi.isFile())
            return fail(Text::Local::kFileMissing.arg(path));
        const QString suffix = fi.suffix().toLower();
        bool offsetOk = true;
        bool limitOk = true;
        const qint64 offset = parseNonNegInt(args, QStringLiteral("offset"), 0, &offsetOk);
        const qint64 limit = parseNonNegInt(args, QStringLiteral("limit"), kMaxReadBytes, &limitOk);
        if (!offsetOk || !limitOk || offset < 0) {
            return fail(Text::Local::kReadBadRange
                            .arg(rawArgText(args, QStringLiteral("offset")),
                                 rawArgText(args, QStringLiteral("limit"))));
        }
        // T-1035 / D-140：docx/xlsx/pptx/pdf 先抽取正文，再按字符分段（offset/limit 语义为字符）。
        // T-1037（D-142）：抽取上限传 0（不截断）——抽取内部本来就会先构建完整正文再按
        // maxBytes 裁剪，写死 256KB 只会让 totalChars 变成截断后的长度，超过 256KB 的
        // 文档用 offset 续读时永远撞「offset 超出文档正文长度」。完整正文 + 按字符切片
        // 才能让大文档真正分段续读（内存仍由 DocumentText 的内部上限约束）。
        if (isDocumentSuffix(suffix)) {
            const qint64 charLimit = qMin(limit <= 0 ? kMaxReadBytes : limit, kMaxReadChunkBytes);
            const DocumentTextResult doc = extractDocumentText(path, suffix, 0);
            if (!doc.ok)
                return fail(doc.error);
            const qint64 totalChars = doc.text.size();
            if (offset >= totalChars)
                return fail(Text::Local::kDocOffsetBeyond.arg(totalChars).arg(offset));
            const qint64 want = qMin(charLimit, kMaxReadChunkBytes);
            const QString body = doc.text.mid(int(offset), int(qMin<qint64>(want, totalChars - offset)));
            const qint64 end = offset + body.size();
            QString result;
            if (offset > 0)
                result += Text::Local::kDocReadOffsetNote.arg(offset);
            result += body;
            if (end < totalChars)
                result += Text::Local::kDocReadMoreNote.arg(totalChars).arg(end).arg(end);
            if (doc.truncated)
                result += Text::Local::kDocTruncatedNote;
            out.insert(QStringLiteral("ok"), true);
            out.insert(QStringLiteral("result"), result);
            return out;
        }
        const qint64 total = fi.size();
        // T-1037（D-142）：0 字节空文件读取 offset=0 应返回空内容——旧判断 `offset >= total`
        // 对空文件恒成立（0>=0）而误报「offset 超出文件大小（文件共 0 字节）」。非空文件
        // offset==total 仍按越界拒绝（E71 既有断言不变）。
        if (total == 0 && offset == 0) {
            out.insert(QStringLiteral("ok"), true);
            out.insert(QStringLiteral("result"), QString());
            return out;
        }
        if (offset >= total)
            return fail(Text::Local::kOffsetBeyond.arg(total).arg(offset));
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly))
            return fail(Text::Local::kFileOpenFail.arg(path));
        if (!f.seek(offset)) {
            f.close();
            return fail(Text::Local::kFileOpenFail.arg(path));
        }
        // limit 缺省或给 0 时按默认单次上限读；超过单次硬上限则压到硬上限。
        const qint64 want = qMin(limit <= 0 ? kMaxReadBytes : limit, kMaxReadChunkBytes);
        QByteArray raw = f.read(want);
        f.close();
        if (looksBinary(raw))
            return fail(Text::Local::kFileBinary.arg(path));
        const qint64 reach = offset + raw.size();
        if (reach < total) {
            const int whole = utf8WholeLen(raw);
            if (whole > 0 && whole < raw.size())
                raw.truncate(whole);
        }
        const qint64 end = offset + raw.size();
        QString result;
        if (offset > 0)
            result += Text::Local::kReadOffsetNote.arg(offset);
        result += QString::fromUtf8(raw);
        if (end < total)
            result += Text::Local::kReadMoreNote.arg(total).arg(end).arg(end);
        out.insert(QStringLiteral("ok"), true);
        out.insert(QStringLiteral("result"), result);
        return out;
    };
    m_bus->registerTool(readFile);

    // ---- list_dir：列出目录内容 ----
    CapabilityBus::ToolSpec listDir;
    listDir.name = QStringLiteral("list_dir");
listDir.category = QStringLiteral("files");
    listDir.title = TextBridge::t("#000432");
    listDir.description = QStringLiteral("列出目录下的文件与子目录（最多200条）。path 为绝对路径；省略时列用户文件目录；不存在如实报错。");
    listDir.aliases = QStringList{QStringLiteral("列目录"), QStringLiteral("看目录"), QStringLiteral("打开目录")};
    listDir.synonyms = QStringList{QStringLiteral("列出"), QStringLiteral("目录里有什么"),
                                   QStringLiteral("看看目录"), QStringLiteral("有哪些文件"),
                                   QStringLiteral("文件夹里有什么"), QStringLiteral("有哪些仓库"),
                                   QStringLiteral("哪些仓库"), QStringLiteral("本地有哪些"),
                                   QStringLiteral("有哪些目录"), QStringLiteral("仓库列表"),
                                   QStringLiteral("目录"), QStringLiteral("文件夹"),
                                   QStringLiteral("仓库")};
    listDir.examples = QStringList{TextBridge::t("#000440"),
                                   TextBridge::t("#000441")};
    QJsonObject lparam;
    lparam.insert(QStringLiteral("name"), QStringLiteral("path"));
    lparam.insert(QStringLiteral("kind"), QStringLiteral("path"));
    listDir.params = QJsonArray{lparam};
    QJsonObject dparams;
    dparams.insert(QStringLiteral("type"), QStringLiteral("object"));
    QJsonObject dprops;
    QJsonObject dpathProp;
    dpathProp.insert(QStringLiteral("type"), QStringLiteral("string"));
    dpathProp.insert(QStringLiteral("description"),
                     QStringLiteral("目录绝对路径；可省略——省略时列用户文件目录"));
    dprops.insert(QStringLiteral("path"), dpathProp);
    dparams.insert(QStringLiteral("properties"), dprops);
    dparams.insert(QStringLiteral("required"), QJsonArray{});
    listDir.paramsJson = dparams;
    listDir.localCallable = true;
    listDir.slashUsage = QStringLiteral("/列出目录");
    listDir.directResult = false;
    listDir.handler = [](const QJsonObject &args) -> QJsonObject {
        QJsonObject out;
        QString path = args.value(QStringLiteral("path")).toString().trimmed();
        if (path.isEmpty()) {
            // D-137：用户文件目录固定为 保存根/用户文件（DataPaths 唯一事实源，不可配置）。
            path = DataPaths::defaultUserFilesDir();
            QDir().mkpath(path);   // 与 write_file 同口径：没有就建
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
    // 写入根为用户文件目录（D-137 起固定为 保存根/用户文件，不是可配置项）；纯文件名按类别
    // 分子文件夹，带子目录相对路径尊重结构，绝对路径原样。没有目录就创建，有就直接写。
    // 动作回执类（B8）：写没写成是确定事实，directResult=true 直呈防模型编造。
    CapabilityBus::ToolSpec writeFile;
    writeFile.name = QStringLiteral("write_file");
    writeFile.category = QStringLiteral("files");
    writeFile.title = TextBridge::t("#000433");
    writeFile.description = QStringLiteral(
        "把文本写入文件：纯文件名落到用户文件目录（固定位于保存目录下的「用户文件」，与程序数据分开）并按类别自动分子文件夹"
        "（文档/表格/图片/代码/数据/其他）；带子目录的相对路径尊重用户结构；绝对路径原样。写没写成直接回执。");
    writeFile.aliases = QStringList{QStringLiteral("写文件"), QStringLiteral("保存文件"),
                                    QStringLiteral("存文件"), QStringLiteral("导出文件")};
    writeFile.synonyms = QStringList{QStringLiteral("保存"), QStringLiteral("导出"),
                                     QStringLiteral("写入"), QStringLiteral("存到"),
                                     QStringLiteral("写到"), QStringLiteral("落盘"),
                                     QStringLiteral("保存到")};
    writeFile.examples = QStringList{QStringLiteral("/写入文件 结果.txt"),
                                     QStringLiteral("把这段总结保存到 报告.txt")};
    QJsonObject wpPath, wpContent;
    wpPath.insert(QStringLiteral("name"), QStringLiteral("path"));
    // T-1037（D-142）：write_file 支持纯文件名/相对路径，用 kind=file（path 优先，未命中
    // 再取首个裸文件名/相对路径 token）；kind=path 只认绝对路径，与写文件能力不匹配。
    wpPath.insert(QStringLiteral("kind"), QStringLiteral("file"));
    wpContent.insert(QStringLiteral("name"), QStringLiteral("content"));
    wpContent.insert(QStringLiteral("kind"), QStringLiteral("nl"));
    writeFile.params = QJsonArray{wpPath, wpContent};
    QJsonObject wparams;
    wparams.insert(QStringLiteral("type"), QStringLiteral("object"));
    QJsonObject wprops;
    QJsonObject wpathProp;
    wpathProp.insert(QStringLiteral("type"), QStringLiteral("string"));
    wpathProp.insert(QStringLiteral("description"),
                     QStringLiteral("文件名（落用户文件目录并按类别分组）或带子目录相对路径或绝对路径"));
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
    writeFile.handler = [](const QJsonObject &args) -> QJsonObject {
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

        // D-137：用户文件目录固定为 保存根/用户文件（DataPaths 唯一事实源，不可配置）。
        const QString userRoot = DataPaths::defaultUserFilesDir();
        bool escaped = false;
        const QString target = userFileTarget(rawPath, userRoot, &escaped);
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
