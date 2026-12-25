#include "integration/DocumentText.h"
#include "interfaces/TextCatalog.h"

#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QStringList>
#include <QVector>
#include <algorithm>

namespace DeskMate {

namespace {

// ============================================================================
// 一、原始 deflate 解压（RFC 1951，puff 风格的紧凑实现）
//    ZIP 内的压缩数据是 raw deflate（无 zlib 头），FlateDecode 也是 → 共用一个实现。
//    零第三方依赖：不链接 zlib，也不依赖 Qt 私有导出符号。
// ============================================================================
struct BitIn {
    const unsigned char *d = nullptr;
    qint64 n = 0;
    qint64 pos = 0;   // 比特位置

    int bit()
    {
        if (pos >= n * 8)
            return -1;
        const int v = (d[pos >> 3] >> (pos & 7)) & 1;
        ++pos;
        return v;
    }
    // 取 n 位（LSB 先），失败返回 -1
    long long bits(int k)
    {
        long long v = 0;
        for (int i = 0; i < k; ++i) {
            const int b = bit();
            if (b < 0)
                return -1;
            v |= (static_cast<long long>(b) << i);
        }
        return v;
    }
    void alignByte()
    {
        if (pos & 7)
            pos = (pos + 7) & ~qint64(7);
    }
};

struct HuffTable {
    static constexpr int kMaxBits = 15;
    int count[kMaxBits + 1] = {};
    QVector<int> symbol;
    bool ok = false;

    // 由码长数组构建（规范 Huffman 解码表）
    void build(const int *lengths, int num)
    {
        ok = false;
        std::fill(count, count + kMaxBits + 1, 0);
        for (int i = 0; i < num; ++i)
            ++count[lengths[i]];
        int left = 1;
        for (int len = 1; len <= kMaxBits; ++len) {
            left <<= 1;
            left -= count[len];
            if (left < 0)
                return;   // 过度订阅（码表非法）
        }
        QVector<int> offs(kMaxBits + 2, 0);
        for (int len = 1; len <= kMaxBits; ++len)
            offs[len + 1] = offs[len] + count[len];
        symbol.resize(num);
        for (int i = 0; i < num; ++i) {
            if (lengths[i] != 0)
                symbol[offs[lengths[i]]++] = i;
        }
        ok = true;
    }

    int decode(BitIn &s) const
    {
        if (!ok)
            return -1;
        int code = 0;
        int first = 0;
        int index = 0;
        for (int len = 1; len <= kMaxBits; ++len) {
            const int b = s.bit();
            if (b < 0)
                return -1;
            code |= b;
            const int cnt = count[len];
            if (code - cnt < first)
                return symbol[index + (code - first)];
            index += cnt;
            first += cnt;
            first <<= 1;
            code <<= 1;
        }
        return -1;
    }
};

int decodeFixedLengths(HuffTable &lit, HuffTable &dist)
{
    int ll[288];
    for (int i = 0; i < 144; ++i) ll[i] = 8;
    for (int i = 144; i < 256; ++i) ll[i] = 9;
    for (int i = 256; i < 280; ++i) ll[i] = 7;
    for (int i = 280; i < 288; ++i) ll[i] = 8;
    int dl[32];
    for (int i = 0; i < 32; ++i) dl[i] = 5;
    lit.build(ll, 288);
    dist.build(dl, 32);
    return (lit.ok && dist.ok) ? 0 : -1;
}

bool dynamicLengths(BitIn &s, HuffTable &lit, HuffTable &dist, int &hlit, int &hdist)
{
    static const int kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    const long long nlen = s.bits(5);
    const long long ndist = s.bits(5);
    const long long ncode = s.bits(4);
    if (nlen < 0 || ndist < 0 || ncode < 0)
        return false;
    hlit = int(nlen) + 257;
    hdist = int(ndist) + 1;
    const int ncm = int(ncode) + 4;
    if (hlit > 286 || hdist > 30)
        return false;
    int lengths[320] = {};
    for (int i = 0; i < ncm; ++i) {
        const long long v = s.bits(3);
        if (v < 0)
            return false;
        lengths[kOrder[i]] = int(v);
    }
    HuffTable cl;
    cl.build(lengths, 19);
    if (!cl.ok)
        return false;
    int idx = 0;
    const int total = hlit + hdist;
    int all[320] = {};
    while (idx < total) {
        const int sym = cl.decode(s);
        if (sym < 0)
            return false;
        if (sym < 16) {
            all[idx++] = sym;
        } else if (sym == 16) {
            if (idx == 0)
                return false;
            const long long rep = s.bits(2);
            if (rep < 0)
                return false;
            const int prev = all[idx - 1];
            for (int k = 0; k < int(rep) + 3 && idx < total; ++k)
                all[idx++] = prev;
        } else if (sym == 17) {
            const long long rep = s.bits(3);
            if (rep < 0)
                return false;
            for (int k = 0; k < int(rep) + 3 && idx < total; ++k)
                all[idx++] = 0;
        } else if (sym == 18) {
            const long long rep = s.bits(7);
            if (rep < 0)
                return false;
            for (int k = 0; k < int(rep) + 11 && idx < total; ++k)
                all[idx++] = 0;
        } else {
            return false;
        }
    }
    if (all[256] == 0)
        return false;   // 缺 end-of-block 码
    lit.build(all, hlit);
    dist.build(all + hlit, hdist);
    return lit.ok && dist.ok;
}

bool inflateRawImpl(const QByteArray &in, QByteArray *out, int maxOut)
{
    BitIn s;
    s.d = reinterpret_cast<const unsigned char *>(in.constData());
    s.n = in.size();
    QByteArray res;
    res.reserve(qMin(in.size() * 4, maxOut));
    static const int kLenBase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
                                     35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const int kLenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
                                      3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const int kDistBase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129,
                                      193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097,
                                      6145, 8193, 12289, 16385, 24577};
    static const int kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
                                       7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
    int hlit = 0, hdist = 0;
    HuffTable dynLit, dynDist;
    HuffTable fixLit, fixDist;
    bool fixedReady = false;
    bool last = false;
    while (!last) {
        const long long bfinal = s.bit();
        const long long btype = s.bits(2);
        if (bfinal < 0 || btype < 0)
            return false;
        last = (bfinal != 0);
        if (btype == 0) {
            s.alignByte();
            if (s.pos >> 3 > s.n - 4)
                return false;
            const unsigned char *p = s.d + (s.pos >> 3);
            const unsigned len = unsigned(p[0]) | (unsigned(p[1]) << 8);
            const unsigned nlen = unsigned(p[2]) | (unsigned(p[3]) << 8);
            if ((len ^ 0xFFFFu) != nlen)
                return false;
            s.pos += 32;
            if (s.pos + qint64(len) * 8 > s.n * 8)
                return false;
            if (res.size() + int(len) > maxOut)
                return false;
            res.append(reinterpret_cast<const char *>(s.d + (s.pos >> 3)), int(len));
            s.pos += qint64(len) * 8;
            continue;
        }
        if (btype == 1) {
            if (!fixedReady) {
                if (decodeFixedLengths(fixLit, fixDist) != 0)
                    return false;
                fixedReady = true;
            }
        } else if (btype == 2) {
            if (!dynamicLengths(s, dynLit, dynDist, hlit, hdist))
                return false;
        } else {
            return false;
        }
        const HuffTable &lit = (btype == 1) ? fixLit : dynLit;
        const HuffTable &dst = (btype == 1) ? fixDist : dynDist;
        for (;;) {
            const int sym = lit.decode(s);
            if (sym < 0)
                return false;
            if (sym < 256) {
                if (res.size() + 1 > maxOut)
                    return false;
                res.append(char(sym));
            } else if (sym == 256) {
                break;
            } else {
                const int li = sym - 257;
                if (li >= 29)
                    return false;
                const long long ex = s.bits(kLenExtra[li]);
                if (ex < 0)
                    return false;
                const int length = kLenBase[li] + int(ex);
                const int ds = dst.decode(s);
                if (ds < 0 || ds >= 30)
                    return false;
                const long long dex = s.bits(kDistExtra[ds]);
                if (dex < 0)
                    return false;
                const int distance = kDistBase[ds] + int(dex);
                if (distance <= 0 || distance > res.size())
                    return false;
                if (res.size() + length > maxOut)
                    return false;
                const int start = res.size() - distance;
                for (int k = 0; k < length; ++k)
                    res.append(res.at(start + k));   // 注意：支持与已复制区重叠（back-ref）
            }
        }
    }
    *out = res;
    return true;
}

// ============================================================================
// 二、ZIP 读取（docx / xlsx / pptx）
// ============================================================================
struct ZipEntry {
    QString name;
    quint16 method = 0;
    quint32 compSize = 0;
    quint32 uncompSize = 0;
    quint32 localOff = 0;
};

quint16 rd16(const QByteArray &b, int off)
{
    return quint16(quint8(b.at(off))) | (quint16(quint8(b.at(off + 1))) << 8);
}
quint32 rd32(const QByteArray &b, int off)
{
    return quint32(quint8(b.at(off))) | (quint32(quint8(b.at(off + 1))) << 8)
           | (quint32(quint8(b.at(off + 2))) << 16) | (quint32(quint8(b.at(off + 3))) << 24);
}

bool readZipDirectory(const QByteArray &z, QVector<ZipEntry> *entries, QString *err)
{
    const int eocdSig = 0x06054b50;
    int eocd = -1;
    for (int i = z.size() - 22; i >= 0 && i >= z.size() - 22 - 65535; --i) {
        if (i + 22 <= z.size() && quint32(rd32(z, i)) == quint32(eocdSig)) {
            eocd = i;
            break;
        }
    }
    if (eocd < 0) {
        if (err) *err = Text::Local::kDocNotZip;
        return false;
    }
    const int count = rd16(z, eocd + 10);
    const quint32 cdSize = rd32(z, eocd + 12);
    const quint32 cdOff = rd32(z, eocd + 16);
    if (cdOff == 0xFFFFFFFFu || cdSize == 0xFFFFFFFFu) {
        if (err) *err = Text::Local::kDocZip64;
        return false;
    }
    if (int(cdOff) < 0 || int(cdOff) + int(cdSize) > z.size()) {
        if (err) *err = Text::Local::kDocCorrupt;
        return false;
    }
    int p = int(cdOff);
    entries->clear();
    for (int i = 0; i < count; ++i) {
        if (p + 46 > z.size() || rd32(z, p) != 0x02014b50u) {
            if (err) *err = Text::Local::kDocCorrupt;
            return false;
        }
        ZipEntry e;
        e.method = rd16(z, p + 10);
        e.compSize = rd32(z, p + 20);
        e.uncompSize = rd32(z, p + 24);
        const int nameLen = rd16(z, p + 28);
        const int extraLen = rd16(z, p + 30);
        const int commentLen = rd16(z, p + 32);
        e.localOff = rd32(z, p + 42);
        if (p + 46 + nameLen > z.size()) {
            if (err) *err = Text::Local::kDocCorrupt;
            return false;
        }
        e.name = QString::fromUtf8(z.constData() + p + 46, nameLen);
        entries->append(e);
        p += 46 + nameLen + extraLen + commentLen;
    }
    return true;
}

// 读取 ZIP 条目原始字节（成功返回 true；data 为空且 ok=true 表示条目为空文件）
bool readZipEntry(const QByteArray &z, const ZipEntry &e, QByteArray *out, QString *err)
{
    if (e.method != 0 && e.method != 8) {
        if (err) *err = Text::Local::kDocUnsupportedCompression;
        return false;
    }
    if (e.compSize == 0xFFFFFFFFu || e.localOff == 0xFFFFFFFFu) {
        if (err) *err = Text::Local::kDocZip64;
        return false;
    }
    const int lo = int(e.localOff);
    if (lo + 30 > z.size() || rd32(z, lo) != 0x04034b50u) {
        if (err) *err = Text::Local::kDocCorrupt;
        return false;
    }
    const int nameLen = rd16(z, lo + 26);
    const int extraLen = rd16(z, lo + 28);
    const qint64 dataStart = qint64(lo) + 30 + nameLen + extraLen;
    if (dataStart < 0 || dataStart + qint64(e.compSize) > z.size()) {
        if (err) *err = Text::Local::kDocCorrupt;
        return false;
    }
    const QByteArray comp = z.mid(int(dataStart), int(e.compSize));
    if (e.method == 0) {
        *out = comp;
        return true;
    }
    const int maxOut = e.uncompSize > 0 && e.uncompSize < 64 * 1024 * 1024
                           ? int(e.uncompSize)
                           : 32 * 1024 * 1024;
    if (!inflateRawImpl(comp, out, maxOut)) {
        if (err) *err = Text::Local::kDocCorrupt;
        return false;
    }
    return true;
}

bool findZipEntry(const QVector<ZipEntry> &entries, const QString &name, ZipEntry *out)
{
    for (const ZipEntry &e : entries) {
        if (e.name == name) {
            if (out) *out = e;
            return true;
        }
    }
    return false;
}

// ============================================================================
// 三、XML 文本工具
// ============================================================================
QString decodeXmlEntities(const QString &s)
{
    if (!s.contains(QLatin1Char('&')))
        return s;
    QString out;
    out.reserve(s.size());
    int i = 0;
    while (i < s.size()) {
        const int amp = s.indexOf(QLatin1Char('&'), i);
        if (amp < 0) {
            out += s.mid(i);
            break;
        }
        out += s.mid(i, amp - i);
        const int semi = s.indexOf(QLatin1Char(';'), amp + 1);
        if (semi < 0 || semi - amp > 12) {
            out += QLatin1Char('&');
            i = amp + 1;
            continue;
        }
        const QString ent = s.mid(amp + 1, semi - amp - 1);
        bool handled = true;
        if (ent == QLatin1String("amp")) out += QLatin1Char('&');
        else if (ent == QLatin1String("lt")) out += QLatin1Char('<');
        else if (ent == QLatin1String("gt")) out += QLatin1Char('>');
        else if (ent == QLatin1String("quot")) out += QLatin1Char('"');
        else if (ent == QLatin1String("apos")) out += QLatin1Char('\'');
        else if (ent == QLatin1String("nbsp")) out += QLatin1Char(' ');
        else if (ent.startsWith(QLatin1String("#x"), Qt::CaseInsensitive)
                 || ent.startsWith(QLatin1String("#X"))) {
            bool ok = false;
            const uint cp = ent.mid(2).toUInt(&ok, 16);
            if (ok && cp > 0 && cp <= 0x10FFFF)
                out += QString::fromUcs4(&cp, 1);
            else
                handled = false;
        } else if (ent.startsWith(QLatin1Char('#'))) {
            bool ok = false;
            const uint cp = ent.mid(1).toUInt(&ok, 10);
            if (ok && cp > 0 && cp <= 0x10FFFF)
                out += QString::fromUcs4(&cp, 1);
            else
                handled = false;
        } else {
            handled = false;
        }
        if (handled) {
            i = semi + 1;
        } else {
            out += QLatin1Char('&');
            i = amp + 1;
        }
    }
    return out;
}

// 取所有 <tag ...>content</tag> 的 content（不含嵌套同名标签处理，够用于 OOXML 的叶子文本标签）
QStringList collectTagTexts(const QString &xml, const QString &tag)
{
    QStringList out;
    const QString open = QLatin1Char('<') + tag;
    const QString close = QStringLiteral("</") + tag + QLatin1Char('>');
    int from = 0;
    for (;;) {
        const int a = xml.indexOf(open, from);
        if (a < 0)
            break;
        const int gt = xml.indexOf(QLatin1Char('>'), a + open.size());
        if (gt < 0)
            break;
        // 必须确保标签名精确匹配（<w:t 不是 <w:tab）
        const QChar after = (a + open.size() < xml.size()) ? xml.at(a + open.size()) : QChar();
        if (after != QLatin1Char('>') && after != QLatin1Char(' ') && after != QLatin1Char('/')
            && after != QLatin1Char('\t') && after != QLatin1Char('\n') && after != QLatin1Char('\r')) {
            from = a + open.size();
            continue;
        }
        if (xml.at(gt - 1) == QLatin1Char('/')) {   // 自闭合标签
            from = gt + 1;
            continue;
        }
        const int b = xml.indexOf(close, gt + 1);
        if (b < 0) {
            // 容忍未闭合：取到下一个 '<'
            const int nxt = xml.indexOf(QLatin1Char('<'), gt + 1);
            if (nxt < 0)
                break;
            out << decodeXmlEntities(xml.mid(gt + 1, nxt - gt - 1));
            from = nxt;
            continue;
        }
        out << decodeXmlEntities(xml.mid(gt + 1, b - gt - 1));
        from = b + close.size();
    }
    return out;
}

// 读取 XML 属性值：在 tagContent（<tag ...> 内的属性串）里找 attr="v" / attr='v'
QString attrValue(const QString &attrs, const QString &attr)
{
    const QRegularExpression re(QStringLiteral("(?:^|\\s)%1\\s*=\\s*\"([^\"]*)\"").arg(attr));
    const auto m = re.match(attrs);
    if (m.hasMatch())
        return decodeXmlEntities(m.captured(1));
    const QRegularExpression re2(QStringLiteral("(?:^|\\s)%1\\s*=\\s*'([^']*)'").arg(attr));
    const auto m2 = re2.match(attrs);
    if (m2.hasMatch())
        return decodeXmlEntities(m2.captured(1));
    return QString();
}

// ============================================================================
// 四、docx
// ============================================================================
QString extractDocx(const QByteArray &z, const QVector<ZipEntry> &entries, QString *err)
{
    ZipEntry de;
    if (!findZipEntry(entries, QStringLiteral("word/document.xml"), &de)) {
        if (err) *err = Text::Local::kDocCorrupt;
        return QString();
    }
    QByteArray xmlRaw;
    if (!readZipEntry(z, de, &xmlRaw, err))
        return QString();
    const QString xml = QString::fromUtf8(xmlRaw);
    QString out;
    // 逐字符扫描：处理 w:t / w:tab / w:br / w:cr / w:p 结束
    int i = 0;
    const int n = xml.size();
    while (i < n) {
        const int lt = xml.indexOf(QLatin1Char('<'), i);
        if (lt < 0)
            break;
        const int gt = xml.indexOf(QLatin1Char('>'), lt + 1);
        if (gt < 0)
            break;
        const QString tag = xml.mid(lt + 1, gt - lt - 1);
        const bool closing = tag.startsWith(QLatin1Char('/'));
        const bool selfClose = tag.endsWith(QLatin1Char('/'));
        QString name = tag;
        if (closing)
            name = name.mid(1);
        if (selfClose)
            name.chop(1);
        const int sp = name.indexOf(QLatin1Char(' '));
        if (sp > 0)
            name = name.left(sp);
        if (name == QLatin1String("w:t")) {
            if (!closing && !selfClose) {
                const int end = xml.indexOf(QStringLiteral("</w:t>"), gt + 1);
                if (end < 0) {
                    out += decodeXmlEntities(xml.mid(gt + 1));
                    break;
                }
                const QString seg = xml.mid(gt + 1, end - gt - 1);
                out += decodeXmlEntities(seg);
                i = end + 6;
                continue;
            }
        } else if (name == QLatin1String("w:tab")) {
            out += QLatin1Char('\t');
        } else if (name == QLatin1String("w:br") || name == QLatin1String("w:cr")) {
            if (selfClose || !closing)
                out += QLatin1Char('\n');
        } else if (name == QLatin1String("w:p")) {
            if (closing)
                out += QLatin1Char('\n');
        } else if (name == QLatin1String("w:tc")) {
            if (closing)
                out += QLatin1Char('\t');
        }
        i = gt + 1;
    }
    // 规整空白：连续空行压缩、行尾空白去掉
    QStringList lines = out.split(QLatin1Char('\n'));
    QStringList keep;
    bool prevBlank = true;
    for (QString l : lines) {
        while (l.endsWith(QLatin1Char('\r')) || l.endsWith(QLatin1Char(' ')) || l.endsWith(QLatin1Char('\t')))
            l.chop(1);
        const bool blank = l.trimmed().isEmpty();
        if (blank) {
            if (!prevBlank)
                keep << QString();
            prevBlank = true;
        } else {
            keep << l;
            prevBlank = false;
        }
    }
    while (!keep.isEmpty() && keep.last().isEmpty())
        keep.removeLast();
    return keep.join(QLatin1Char('\n'));
}

// ============================================================================
// 五、xlsx
// ============================================================================
QStringList extractSharedStrings(const QString &xml)
{
    QStringList out;
    int from = 0;
    for (;;) {
        const int a = xml.indexOf(QStringLiteral("<si>"), from);
        const int a2 = (a < 0) ? xml.indexOf(QStringLiteral("<si "), from) : a;
        const int start = (a < 0) ? a2 : ((a2 < 0) ? a : qMin(a, a2));
        if (start < 0)
            break;
        const int b = xml.indexOf(QStringLiteral("</si>"), start);
        if (b < 0)
            break;
        const QString body = xml.mid(start, b - start);
        // 一个 si 里可能有多个富文本 run（<r><t>..</t></r>）或拼音（<rPh> 不同 <t>）
        QString item;
        const QStringList ts = collectTagTexts(body, QStringLiteral("t"));
        for (const QString &t : ts)
            item += t;
        out << item;
        from = b + 5;
    }
    return out;
}

QString extractXlsx(const QByteArray &z, const QVector<ZipEntry> &entries, QString *err)
{
    // 共享字符串表（可选）
    QStringList shared;
    {
        ZipEntry se;
        if (findZipEntry(entries, QStringLiteral("xl/sharedStrings.xml"), &se)) {
            QByteArray sx;
            if (!readZipEntry(z, se, &sx, err))
                return QString();
            shared = extractSharedStrings(QString::fromUtf8(sx));
        }
    }
    // 工作表名与顺序：xl/workbook.xml 的 <sheet name="..." r:id="rIdN"/>，经 rels 映射到目标路径
    struct SheetRef { QString name; QString path; };
    QVector<SheetRef> sheets;
    {
        ZipEntry wb;
        if (findZipEntry(entries, QStringLiteral("xl/workbook.xml"), &wb)) {
            QByteArray wbx;
            if (!readZipEntry(z, wb, &wbx, err))
                return QString();
            const QString wbXml = QString::fromUtf8(wbx);
            QHash<QString, QString> relTarget;
            ZipEntry re;
            if (findZipEntry(entries, QStringLiteral("xl/_rels/workbook.xml.rels"), &re)) {
                QByteArray rx;
                if (readZipEntry(z, re, &rx, err)) {
                    const QString relXml = QString::fromUtf8(rx);
                    static const QRegularExpression relRe(
                        QStringLiteral("<Relationship\\b([^>]*)>"));
                    auto it = relRe.globalMatch(relXml);
                    while (it.hasNext()) {
                        const QString attrs = it.next().captured(1);
                        const QString id = attrValue(attrs, QStringLiteral("Id"));
                        const QString target = attrValue(attrs, QStringLiteral("Target"));
                        if (!id.isEmpty())
                            relTarget.insert(id, target);
                    }
                }
            }
            static const QRegularExpression sheetRe(QStringLiteral("<sheet\\b([^>]*)/?>"));
            auto it = sheetRe.globalMatch(wbXml);
            while (it.hasNext()) {
                const QString attrs = it.next().captured(1);
                const QString name = attrValue(attrs, QStringLiteral("name"));
                const QString rid = attrValue(attrs, QStringLiteral("r:id"));
                QString target = relTarget.value(rid);
                SheetRef ref;
                ref.name = name;
                if (target.startsWith(QLatin1Char('/')))
                    ref.path = target.mid(1);
                else if (target.startsWith(QLatin1String("xl/")))
                    ref.path = target;
                else if (!target.isEmpty())
                    ref.path = QStringLiteral("xl/") + target;
                if (!ref.path.isEmpty())
                    sheets.append(ref);
            }
        }
    }
    // 兜底：workbook 无映射时按 xl/worksheets/sheetN.xml 文件名顺序
    if (sheets.isEmpty()) {
        QVector<QPair<int, QString>> found;
        static const QRegularExpression sheetFile(QStringLiteral("^xl/worksheets/sheet(\\d+)\\.xml$"));
        for (const ZipEntry &e : entries) {
            const auto m = sheetFile.match(e.name);
            if (m.hasMatch())
                found.append({m.captured(1).toInt(), e.name});
        }
        std::sort(found.begin(), found.end());
        int idx = 1;
        for (const auto &p : found)
            sheets.append({QStringLiteral("工作表%1").arg(idx++), p.second});
    }
    QString out;
    for (const SheetRef &sh : sheets) {
        ZipEntry se;
        if (!findZipEntry(entries, sh.path, &se))
            continue;
        QByteArray sx;
        if (!readZipEntry(z, se, &sx, err))
            return QString();
        const QString xml = QString::fromUtf8(sx);
        QString text;
        int i = 0;
        const int n = xml.size();
        while (i < n) {
            const int lt = xml.indexOf(QLatin1Char('<'), i);
            if (lt < 0)
                break;
            const int gt = xml.indexOf(QLatin1Char('>'), lt + 1);
            if (gt < 0)
                break;
            const QString tag = xml.mid(lt + 1, gt - lt - 1);
            const bool closing = tag.startsWith(QLatin1Char('/'));
            const bool selfClose = tag.endsWith(QLatin1Char('/'));
            QString name = tag;
            if (closing) name = name.mid(1);
            if (selfClose) name.chop(1);
            const int sp = name.indexOf(QLatin1Char(' '));
            if (sp > 0) name = name.left(sp);
            if (name == QLatin1String("row")) {
                if (closing) {
                    while (text.endsWith(QLatin1Char('\t')))
                        text.chop(1);
                    text += QLatin1Char('\n');
                }
                i = gt + 1;
                continue;
            }
            if (name == QLatin1String("c") && !closing && !selfClose) {
                const QString attrs = tag.mid(tag.indexOf(QLatin1Char('c')) + 1);
                const QString t = attrValue(attrs, QStringLiteral("t"));
                const int end = xml.indexOf(QStringLiteral("</c>"), gt + 1);
                if (end < 0) {
                    i = gt + 1;
                    continue;
                }
                const QString body = xml.mid(gt + 1, end - gt - 1);
                QString val;
                if (t == QLatin1String("inlineStr")) {
                    const QStringList ts = collectTagTexts(body, QStringLiteral("t"));
                    for (const QString &x : ts)
                        val += x;
                } else {
                    const QStringList vs = collectTagTexts(body, QStringLiteral("v"));
                    const QString raw = vs.isEmpty() ? QString() : vs.first();
                    if (t == QLatin1String("s")) {
                        bool ok = false;
                        const int si = raw.trimmed().toInt(&ok);
                        if (ok && si >= 0 && si < shared.size())
                            val = shared.at(si);
                    } else if (t == QLatin1String("b")) {
                        val = raw.trimmed() == QLatin1String("1") ? QStringLiteral("TRUE")
                                                                  : QStringLiteral("FALSE");
                    } else {
                        val = raw;
                    }
                }
                if (val.contains(QLatin1Char('\n')) || val.contains(QLatin1Char('\t')))
                    val.replace(QLatin1Char('\t'), QLatin1Char(' ')).replace(QLatin1Char('\n'), QLatin1Char(' '));
                text += val;
                text += QLatin1Char('\t');
                i = end + 4;
                continue;
            }
            i = gt + 1;
        }
        // 去尾部空行
        QStringList lines = text.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        for (QString &l : lines) {
            while (l.endsWith(QLatin1Char('\t')) || l.endsWith(QLatin1Char('\r')))
                l.chop(1);
        }
        while (!lines.isEmpty() && lines.last().trimmed().isEmpty())
            lines.removeLast();
        if (!out.isEmpty())
            out += QStringLiteral("\n\n");
        out += Text::Local::kDocSheetHeader.arg(sh.name) + QLatin1Char('\n');
        out += lines.join(QLatin1Char('\n'));
    }
    return out;
}

// ============================================================================
// 六、pptx
// ============================================================================
QString extractPptx(const QByteArray &z, const QVector<ZipEntry> &entries, QString *err)
{
    QVector<QPair<int, QString>> slides;
    static const QRegularExpression slideRe(QStringLiteral("^ppt/slides/slide(\\d+)\\.xml$"));
    for (const ZipEntry &e : entries) {
        const auto m = slideRe.match(e.name);
        if (m.hasMatch())
            slides.append({m.captured(1).toInt(), e.name});
    }
    std::sort(slides.begin(), slides.end());
    if (slides.isEmpty()) {
        if (err) *err = Text::Local::kDocCorrupt;
        return QString();
    }
    QString out;
    int pageIdx = 1;
    for (const auto &sp : slides) {
        ZipEntry se;
        if (!findZipEntry(entries, sp.second, &se))
            continue;
        QByteArray sx;
        if (!readZipEntry(z, se, &sx, err))
            return QString();
        const QString xml = QString::fromUtf8(sx);
        QString text;
        int i = 0;
        const int n = xml.size();
        while (i < n) {
            const int lt = xml.indexOf(QLatin1Char('<'), i);
            if (lt < 0)
                break;
            const int gt = xml.indexOf(QLatin1Char('>'), lt + 1);
            if (gt < 0)
                break;
            const QString tag = xml.mid(lt + 1, gt - lt - 1);
            const bool closing = tag.startsWith(QLatin1Char('/'));
            const bool selfClose = tag.endsWith(QLatin1Char('/'));
            QString name = tag;
            if (closing) name = name.mid(1);
            if (selfClose) name.chop(1);
            const int sp2 = name.indexOf(QLatin1Char(' '));
            if (sp2 > 0) name = name.left(sp2);
            if (name == QLatin1String("a:t") && !closing && !selfClose) {
                const int end = xml.indexOf(QStringLiteral("</a:t>"), gt + 1);
                if (end < 0)
                    break;
                text += decodeXmlEntities(xml.mid(gt + 1, end - gt - 1));
                i = end + 6;
                continue;
            }
            if (name == QLatin1String("a:br") && !closing) {
                text += QLatin1Char('\n');
            } else if (name == QLatin1String("a:p") && closing) {
                text += QLatin1Char('\n');
            }
            i = gt + 1;
        }
        QStringList lines = text.split(QLatin1Char('\n'));
        QStringList keep;
        for (QString l : lines) {
            while (l.endsWith(QLatin1Char('\r')))
                l.chop(1);
            if (!l.trimmed().isEmpty())
                keep << l;
        }
        if (!out.isEmpty())
            out += QStringLiteral("\n\n");
        out += Text::Local::kDocSlideHeader.arg(pageIdx++) + QLatin1Char('\n');
        out += keep.join(QLatin1Char('\n'));
    }
    return out;
}

// ============================================================================
// 七、PDF
// ============================================================================
struct PdfObj {
    QByteArray dict;     // "obj" 到 "stream"/"endobj" 之间的内容
    QByteArray stream;   // 已解码的流（无流则为空）
    bool hasStream = false;
};

void pdfDecodeString(const QByteArray &raw, QString *out)
{
    // 解码 PDF 字面量字符串（已去掉外层括号，处理转义与八进制）
    QByteArray bytes;
    bytes.reserve(raw.size());
    for (int i = 0; i < raw.size(); ++i) {
        const char c = raw.at(i);
        if (c != '\\') {
            bytes.append(c);
            continue;
        }
        if (++i >= raw.size())
            break;
        const char e = raw.at(i);
        switch (e) {
        case 'n': bytes.append('\n'); break;
        case 'r': bytes.append('\r'); break;
        case 't': bytes.append('\t'); break;
        case 'b': bytes.append('\b'); break;
        case 'f': bytes.append('\f'); break;
        case '(': bytes.append('('); break;
        case ')': bytes.append(')'); break;
        case '\\': bytes.append('\\'); break;
        case '\r':
            if (i + 1 < raw.size() && raw.at(i + 1) == '\n') ++i;
            break;
        case '\n': break;
        default:
            if (e >= '0' && e <= '7') {
                int v = e - '0';
                for (int k = 0; k < 2 && i + 1 < raw.size()
                                && raw.at(i + 1) >= '0' && raw.at(i + 1) <= '7'; ++k) {
                    v = v * 8 + (raw.at(++i) - '0');
                }
                bytes.append(char(v));
            } else {
                bytes.append(e);
            }
        }
    }
    // 两字节 BigEndian 的 Unicode（含 BOM FE FF / FF FE）
    if (bytes.size() >= 2) {
        const unsigned char b0 = quint8(bytes.at(0));
        const unsigned char b1 = quint8(bytes.at(1));
        if ((b0 == 0xFE && b1 == 0xFF) || (b0 == 0x00 && b1 == 0x00 && bytes.size() >= 4)) {
            const int start = (b0 == 0xFE) ? 2 : 0;
            QString s;
            for (int i = start; i + 1 < bytes.size(); i += 2)
                s += QChar((quint8(bytes.at(i)) << 8) | quint8(bytes.at(i + 1)));
            *out += s;
            return;
        }
        bool highZero = false;
        for (int i = 0; i + 1 < bytes.size(); i += 2) {
            if (quint8(bytes.at(i)) != 0) { highZero = false; break; }
            highZero = true;
        }
        Q_UNUSED(highZero);
    }
    // 普通：按 UTF-8 尝试，失败退回 Latin1
    const QString utf8 = QString::fromUtf8(bytes);
    if (!utf8.contains(QChar(0xFFFD))) {
        *out += utf8;
        return;
    }
    *out += QString::fromLatin1(bytes);
}

QString pdfDecodeHexString(const QByteArray &hex)
{
    QByteArray bytes;
    bytes.reserve(hex.size() / 2);
    int hi = -1;
    for (int i = 0; i < hex.size(); ++i) {
        const char c = hex.at(i);
        int v = -1;
        if (c >= '0' && c <= '9') v = c - '0';
        else if (c >= 'a' && c <= 'f') v = 10 + c - 'a';
        else if (c >= 'A' && c <= 'F') v = 10 + c - 'A';
        else continue;
        if (hi < 0) hi = v;
        else {
            bytes.append(char((hi << 4) | v));
            hi = -1;
        }
    }
    if (hi >= 0)
        bytes.append(char(hi << 4));
    if (bytes.size() >= 2 && quint8(bytes.at(0)) == 0xFE && quint8(bytes.at(1)) == 0xFF) {
        QString s;
        for (int i = 2; i + 1 < bytes.size(); i += 2)
            s += QChar((quint8(bytes.at(i)) << 8) | quint8(bytes.at(i + 1)));
        return s;
    }
    return QString::fromLatin1(bytes);
}

// 解析 ToUnicode CMap 流：beginbfchar / beginbfrange → code(整数) → 文本
void parseToUnicodeCMap(const QByteArray &data, QHash<int, QString> *map)
{
    if (!data.contains("beginbfchar") && !data.contains("beginbfrange"))
        return;
    auto parseHex = [](const QByteArray &tok, int *outCode, QString *outText) -> bool {
        QByteArray h = tok.trimmed();
        if (!h.startsWith('<') || !h.endsWith('>'))
            return false;
        h = h.mid(1, h.size() - 2);
        QByteArray bytes;
        int hi = -1;
        for (int i = 0; i < h.size(); ++i) {
            const char c = h.at(i);
            int v = -1;
            if (c >= '0' && c <= '9') v = c - '0';
            else if (c >= 'a' && c <= 'f') v = 10 + c - 'a';
            else if (c >= 'A' && c <= 'F') v = 10 + c - 'A';
            else continue;
            if (hi < 0) hi = v;
            else { bytes.append(char((hi << 4) | v)); hi = -1; }
        }
        if (outCode) {
            int code = 0;
            for (char c : bytes)
                code = (code << 8) | quint8(c);
            *outCode = code;
        }
        if (outText) {
            QString s;
            for (int i = 0; i + 1 < bytes.size(); i += 2)
                s += QChar((quint8(bytes.at(i)) << 8) | quint8(bytes.at(i + 1)));
            *outText = s;
        }
        return true;
    };
    int pos = 0;
    for (;;) {
        const int bc = data.indexOf("beginbfchar", pos);
        const int br = data.indexOf("beginbfrange", pos);
        if (bc < 0 && br < 0)
            break;
        const bool isChar = (bc >= 0 && (br < 0 || bc < br));
        const int start = isChar ? bc : br;
        const QByteArray endTok = isChar ? QByteArray("endbfchar") : QByteArray("endbfrange");
        const int end = data.indexOf(endTok.constData(), start);
        if (end < 0)
            break;
        const QByteArray body = data.mid(start + (isChar ? 9 : 10), end - start - 9);
        pos = end + endTok.size();
        if (isChar) {
            // 形如 <src> <dst> 成对
            QVector<QByteArray> toks;
            int i = 0;
            while (i < body.size()) {
                const int a = body.indexOf('<', i);
                if (a < 0) break;
                const int b = body.indexOf('>', a);
                if (b < 0) break;
                toks << body.mid(a, b - a + 1);
                i = b + 1;
            }
            for (int k = 0; k + 1 < toks.size(); k += 2) {
                int code = 0;
                QString txt;
                if (parseHex(toks.at(k), &code, nullptr) && parseHex(toks.at(k + 1), nullptr, &txt))
                    map->insert(code, txt);
            }
        } else {
            // 形如 <lo> <hi> <dst> 或 <lo> <hi> [<d1> <d2> ...]
            QVector<QByteArray> toks;
            int i = 0;
            while (i < body.size()) {
                const int a = body.indexOf('<', i);
                if (a < 0) break;
                const int b = body.indexOf('>', a);
                if (b < 0) break;
                toks << body.mid(a, b - a + 1);
                i = b + 1;
            }
            int t = 0;
            while (t + 2 < toks.size()) {
                int lo = 0, hi = 0;
                parseHex(toks.at(t), &lo, nullptr);
                parseHex(toks.at(t + 1), &hi, nullptr);
                if (hi < lo || hi - lo > 0xFFFF) { t += 3; continue; }
                // 第 3 个 token 是起始 dst（数组形式取首个；逐个递增）
                int dstCode = 0;
                QString dst;
                const bool single = parseHex(toks.at(t + 2), &dstCode, &dst);
                if (!single) { t += 3; continue; }
                if (dst.size() == 1) {
                    const ushort base = dst.at(0).unicode();
                    for (int c = lo; c <= hi; ++c)
                        map->insert(c, QString(QChar(ushort(base + (c - lo)))));
                    t += 3;
                } else if (t + 3 >= toks.size()) {
                    // <lo> <hi> <dst> 非数组：末字符递增
                    for (int c = lo; c <= hi; ++c) {
                        QString d = dst;
                        if (!d.isEmpty())
                            d[d.size() - 1] = QChar(ushort(d.at(d.size() - 1).unicode() + (c - lo)));
                        map->insert(c, d);
                    }
                    t += 3;
                } else {
                    // 处理数组形式：后续的 <d1> <d2> ... 依次对应 lo, lo+1...
                    int idx = 0;
                    int k = t + 2;
                    for (; k < toks.size() && lo + idx <= hi; ++k, ++idx) {
                        QString d;
                        parseHex(toks.at(k), nullptr, &d);
                        map->insert(lo + idx, d);
                    }
                    t = k;
                }
            }
        }
    }
}

QString pdfDecodeWithCMap(const QByteArray &raw, const QHash<int, QString> &cmap, bool *mapped)
{
    *mapped = false;
    if (cmap.isEmpty() || raw.isEmpty())
        return QString();
    int twoByteHit = 0;
    int total = 0;
    for (int i = 0; i + 1 < raw.size(); i += 2) {
        const int code = (quint8(raw.at(i)) << 8) | quint8(raw.at(i + 1));
        ++total;
        if (cmap.contains(code))
            ++twoByteHit;
    }
    if (total > 0 && twoByteHit == total) {
        QString s;
        for (int i = 0; i + 1 < raw.size(); i += 2) {
            const int code = (quint8(raw.at(i)) << 8) | quint8(raw.at(i + 1));
            s += cmap.value(code);
        }
        *mapped = true;
        return s;
    }
    return QString();
}

// 从内容流抽取文本（BT...ET 内 Tj/TJ/'/"）
QString pdfContentText(const QByteArray &content, const QHash<int, QString> &globalCmap,
                       const QHash<QString, QHash<int, QString>> &fontCmaps,
                       const QHash<QString, QString> &fontToObj)
{
    Q_UNUSED(fontToObj);
    QString out;
    const QHash<int, QString> *cur = &globalCmap;
    auto appendStr = [&](const QByteArray &bytes) {
        bool mapped = false;
        if (cur && !cur->isEmpty()) {
            const QString s = pdfDecodeWithCMap(bytes, *cur, &mapped);
            if (mapped) {
                out += s;
                return;
            }
        }
        // 全局表兜底
        if (cur != &globalCmap) {
            const QString s2 = pdfDecodeWithCMap(bytes, globalCmap, &mapped);
            if (mapped) {
                out += s2;
                return;
            }
        }
        QString s;
        pdfDecodeString(bytes, &s);
        out += s;
    };
    auto isWs = [](char c) {
        return c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '\f' || c == '\0';
    };
    auto readToken = [&](int &i, QByteArray *tok) -> bool {
        while (i < content.size() && isWs(content.at(i))) ++i;
        if (i >= content.size()) return false;
        const char c = content.at(i);
        if (c == '(') {
            // 字面量字符串（含嵌套括号与转义）
            int depth = 1;
            int j = i + 1;
            while (j < content.size() && depth > 0) {
                const char ch = content.at(j);
                if (ch == '\\') { j += 2; continue; }
                if (ch == '(') ++depth;
                else if (ch == ')') { --depth; if (depth == 0) break; }
                ++j;
            }
            *tok = content.mid(i + 1, j - i - 1);
            tok->prepend('(');
            i = j + 1;
            return true;
        }
        if (c == '<' && i + 1 < content.size() && content.at(i + 1) != '<') {
            const int e = content.indexOf('>', i + 1);
            if (e < 0) return false;
            *tok = content.mid(i + 1, e - i - 1);
            tok->prepend('<');   // 标记为十六进制字符串
            i = e + 1;
            return true;
        }
        const int st = i;
        while (i < content.size() && !isWs(content.at(i))
               && content.at(i) != '(' && content.at(i) != '<' && content.at(i) != '['
               && content.at(i) != ']' && content.at(i) != ')')
            ++i;
        if (i == st) { ++i; return false; }
        *tok = content.mid(st, i - st);
        return true;
    };
    int i = 0;
    QVector<QByteArray> operands;
    QByteArray lastTok;
    while (i < content.size()) {
        // 跳过空白与注释 %（否则 '[' 前若有空格会被 token 扫描吃掉）
        while (i < content.size() && isWs(content.at(i)))
            ++i;
        if (i >= content.size())
            break;
        if (content.at(i) == '%') {
            const int nl = content.indexOf('\n', i);
            i = (nl < 0) ? content.size() : nl + 1;
            continue;
        }
        if (content.at(i) == '[' && !(i + 1 < content.size() && content.at(i + 1) == '<')) {
            // 数组：解析到 ] 为止（用于 TJ）
            const int close = content.indexOf(']', i + 1);
            if (close < 0) break;
            const QByteArray arr = content.mid(i + 1, close - i - 1);
            i = close + 1;
            // 取数组后的操作符
            QByteArray op;
            readToken(i, &op);
            if (op == "TJ") {
                // 解析数组元素
                int k = 0;
                while (k < arr.size()) {
                    while (k < arr.size() && isWs(arr.at(k))) ++k;
                    if (k >= arr.size()) break;
                    const char ch = arr.at(k);
                    if (ch == '(') {
                        int depth = 1;
                        int j = k + 1;
                        while (j < arr.size() && depth > 0) {
                            const char c2 = arr.at(j);
                            if (c2 == '\\') { j += 2; continue; }
                            if (c2 == '(') ++depth;
                            else if (c2 == ')') { --depth; if (depth == 0) break; }
                            ++j;
                        }
                        appendStr(arr.mid(k + 1, j - k - 1));
                        k = j + 1;
                    } else if (ch == '<') {
                        const int e = arr.indexOf('>', k + 1);
                        if (e < 0) break;
                        const QByteArray hex = arr.mid(k + 1, e - k - 1);
                        QByteArray bytes;
                        int hi = -1;
                        for (int q = 0; q < hex.size(); ++q) {
                            const char c2 = hex.at(q);
                            int v = -1;
                            if (c2 >= '0' && c2 <= '9') v = c2 - '0';
                            else if (c2 >= 'a' && c2 <= 'f') v = 10 + c2 - 'a';
                            else if (c2 >= 'A' && c2 <= 'F') v = 10 + c2 - 'A';
                            else continue;
                            if (hi < 0) hi = v;
                            else { bytes.append(char((hi << 4) | v)); hi = -1; }
                        }
                        appendStr(bytes);
                        k = e + 1;
                    } else {
                        const int st = k;
                        while (k < arr.size() && !isWs(arr.at(k))
                               && arr.at(k) != '(' && arr.at(k) != '<')
                            ++k;
                        if (k == st) { ++k; continue; }
                        const double kern = arr.mid(st, k - st).toDouble();
                        if (kern <= -180.0)
                            out += QLatin1Char(' ');
                    }
                }
            }
            continue;
        }
        const int before = i;
        QByteArray tok;
        const bool got = readToken(i, &tok);
        if (!got) {
            // 注意：readToken 遇到 '[' 会原样返回 false 且不前进，
            // 这里不能无条件 ++i（否则会把 TJ 数组的 '[' 吃掉，整行文本丢失）
            if (i == before && content.at(i) != '[')
                ++i;
            continue;
        }
        const bool numeric = !tok.isEmpty() && (tok.at(0) == '-' || tok.at(0) == '+' || tok.at(0) == '.'
                                               || (tok.at(0) >= '0' && tok.at(0) <= '9'));
        // 字符串（'(' 字面量 / '<' 十六进制）与 '/' 名字不是操作符，要进 operands
        const bool isString = !tok.isEmpty() && (tok.at(0) == '(' || tok.at(0) == '<');
        const bool isName = !tok.isEmpty() && tok.at(0) == '/';
        const bool isOp = !numeric && !isString && !isName && tok != "true" && tok != "false";
        if (isOp) {
            auto appendLastString = [&]() {
                if (lastTok.isEmpty())
                    return;
                if (lastTok.startsWith('(')) {
                    appendStr(lastTok.mid(1));
                } else if (lastTok.startsWith('<')) {
                    const QByteArray hex = lastTok.mid(1);
                    QByteArray bytes;
                    int hi = -1;
                    for (int q = 0; q < hex.size(); ++q) {
                        const char hc = hex.at(q);
                        int v = -1;
                        if (hc >= '0' && hc <= '9') v = hc - '0';
                        else if (hc >= 'a' && hc <= 'f') v = 10 + hc - 'a';
                        else if (hc >= 'A' && hc <= 'F') v = 10 + hc - 'A';
                        else continue;
                        if (hi < 0) hi = v;
                        else { bytes.append(char((hi << 4) | v)); hi = -1; }
                    }
                    appendStr(bytes);
                } else {
                    appendStr(lastTok);
                }
            };
            if (tok == "BT") {
                // 新文本块
            } else if (tok == "ET") {
                out += QLatin1Char('\n');
            } else if (tok == "Tj") {
                appendLastString();
            } else if (tok == "'") {
                out += QLatin1Char('\n');
                appendLastString();
            } else if (tok == "\"") {
                out += QLatin1Char('\n');
                appendLastString();
            } else if (tok == "Td" || tok == "TD" || tok == "T*" || tok == "Tm") {
                if (!out.isEmpty() && !out.endsWith(QLatin1Char('\n')))
                    out += QLatin1Char('\n');
            } else if (tok == "Tf") {
                // 字体选择：operands 末尾前一个是 /FontName
                if (operands.size() >= 2) {
                    const QByteArray fn = operands.at(operands.size() - 2);
                    if (fn.startsWith('/')) {
                        const QString name = QString::fromLatin1(fn.mid(1));
                        if (fontCmaps.contains(name))
                            cur = &fontCmaps[name];
                        else
                            cur = &globalCmap;
                    }
                }
            } else if (tok == "Tj" || tok == "TJ") {
                // 已在上面处理
            }
            operands.clear();
            lastTok.clear();
        } else {
            operands.append(tok);
            lastTok = tok;
        }
    }
    // 压缩空白
    QStringList lines = out.split(QLatin1Char('\n'));
    QStringList keep;
    bool prevBlank = true;
    for (QString l : lines) {
        l.replace(QLatin1Char('\r'), QString());
        const bool blank = l.trimmed().isEmpty();
        if (blank) {
            if (!prevBlank)
                keep << QString();
            prevBlank = true;
        } else {
            keep << l.trimmed();
            prevBlank = false;
        }
    }
    while (!keep.isEmpty() && keep.last().isEmpty())
        keep.removeLast();
    return keep.join(QLatin1Char('\n'));
}

// 解析 PDF 中所有对象（对象号 → 字典与已解码流）
void parsePdfObjects(const QByteArray &data, QHash<int, PdfObj> *objs)
{
    static const QRegularExpression objRe(QStringLiteral("(\\d+)\\s+\\d+\\s+obj\\b"));
    QVector<QPair<int, int>> starts;   // (objId, startPos of "obj")
    auto it = objRe.globalMatch(QString::fromLatin1(data));
    while (it.hasNext()) {
        const auto m = it.next();
        starts.append({m.captured(1).toInt(), int(m.capturedEnd() - 3)});
    }
    for (int k = 0; k < starts.size(); ++k) {
        const int id = starts.at(k).first;
        const int bodyStart = starts.at(k).second + 3;
        const int nextStart = (k + 1 < starts.size()) ? starts.at(k + 1).second : data.size();
        const int endobj = data.indexOf("endobj", bodyStart);
        int bodyEnd = (endobj >= 0 && endobj < nextStart) ? endobj : nextStart;
        const QByteArray body = data.mid(bodyStart, bodyEnd - bodyStart);
        PdfObj o;
        const int streamPos = body.indexOf("stream");
        if (streamPos >= 0 && body.mid(0, streamPos).contains("<<")
            && !body.mid(0, streamPos).contains("endobj")) {
            o.dict = body.left(streamPos);
            int s = bodyStart + streamPos + 6;
            if (s < data.size() && data.at(s) == '\r') ++s;
            if (s < data.size() && data.at(s) == '\n') ++s;
            const int e = body.indexOf("endstream", streamPos + 6);
            const int streamEnd = (e >= 0) ? (bodyStart + e) : bodyEnd;
            QByteArray raw = data.mid(s, streamEnd - s);
            // 去掉末尾可能多出的 CR/LF
            while (raw.endsWith('\n') || raw.endsWith('\r'))
                raw.chop(1);
            QByteArray decoded = raw;
            if (o.dict.contains("/FlateDecode")) {
                // 兼容两种形态：标准 zlib 头（78 9C / 78 DA / 78 01）与裸 deflate
                const bool zlibHeader = raw.size() >= 2
                    && quint8(raw.at(0)) == 0x78
                    && ((quint8(raw.at(1)) == 0x01) || (quint8(raw.at(1)) == 0x9C)
                        || (quint8(raw.at(1)) == 0xDA));
                QByteArray out;
                bool ok = false;
                if (zlibHeader)
                    ok = inflateRawImpl(raw.mid(2), &out, 32 * 1024 * 1024);
                if (!ok)
                    ok = inflateRawImpl(raw, &out, 32 * 1024 * 1024);
                if (ok)
                    decoded = out;
                else
                    decoded.clear();
            } else if (o.dict.contains("/Filter")) {
                // 其它滤镜（DCTDecode 图像 / LZW / ASCIIHex…）：跳过，不参与文本
                decoded.clear();
            }
            o.stream = decoded;
            o.hasStream = true;
        } else {
            o.dict = body;
        }
        (*objs)[id] = o;
    }
}

QString extractPdf(const QByteArray &data, QString *err, bool *encrypted, bool *noText)
{
    static const QRegularExpression encRe(QStringLiteral("/(Encrypt)\\b"));
    const QByteArray tail = data.mid(qMax(0, data.size() - 65536));
    const QByteArray head = data.left(qMin(data.size(), 16 * 1024 * 1024));
    if (encRe.match(QString::fromLatin1(tail)).hasMatch()
        || encRe.match(QString::fromLatin1(head)).hasMatch()) {
        *encrypted = true;
        if (err) *err = Text::Local::kDocEncrypted;
        return QString();
    }
    QHash<int, PdfObj> objs;
    const QByteArray pdfScan = data.left(qMin(data.size(), 16 * 1024 * 1024));
    parsePdfObjects(pdfScan, &objs);
    // ToUnicode CMap 收集（全局 + 按字体名）
    QHash<int, QHash<int, QString>> cmapsByObj;
    QHash<int, QString> globalCmap;
    for (auto it = objs.constBegin(); it != objs.constEnd(); ++it) {
        const PdfObj &o = it.value();
        if (!o.hasStream || o.stream.isEmpty())
            continue;
        if (o.stream.contains("beginbfchar") || o.stream.contains("beginbfrange")) {
            QHash<int, QString> map;
            parseToUnicodeCMap(o.stream, &map);
            if (!map.isEmpty()) {
                cmapsByObj.insert(it.key(), map);
                for (auto m = map.constBegin(); m != map.constEnd(); ++m) {
                    if (!globalCmap.contains(m.key()))
                        globalCmap.insert(m.key(), m.value());
                }
            }
        }
    }
    // 字体名 → CMap：找所有 /Font << /F1 12 0 R ... >> 片段
    QHash<QString, QHash<int, QString>> fontCmaps;
    {
        QString all = QString::fromLatin1(pdfScan);
        static const QRegularExpression fontDictRe(QStringLiteral("/Font\\s*<<(.*?)>>"), QRegularExpression::DotMatchesEverythingOption);
        static const QRegularExpression refRe(QStringLiteral("/([A-Za-z0-9_+.-]+)\\s+(\\d+)\\s+\\d+\\s+R"));
        auto dit = fontDictRe.globalMatch(all);
        while (dit.hasNext()) {
            const QString seg = dit.next().captured(1);
            auto rit = refRe.globalMatch(seg);
            while (rit.hasNext()) {
                const auto m = rit.next();
                const int fid = m.captured(2).toInt();
                if (cmapsByObj.contains(fid))
                    fontCmaps.insert(m.captured(1), cmapsByObj.value(fid));
            }
        }
    }
    // 抽取所有流里的文本（只对含 BT/ET 与文本操作符的流做）
    QString text;
    for (auto it = objs.constBegin(); it != objs.constEnd(); ++it) {
        const PdfObj &o = it.value();
        if (!o.hasStream || o.stream.isEmpty())
            continue;
        if (o.stream.contains("beginbfchar") || o.stream.contains("beginbfrange"))
            continue;
        // 纯 ASCII 内容流快速判定（二进制流里出现 "BT" 子串的偶然性 → 误抽乱码）
        bool asciiish = true;
        for (int c = 0; c < o.stream.size(); ++c) {
            const unsigned char ch = quint8(o.stream.at(c));
            if (ch == 0 || (ch < 0x09) || (ch > 0x7E && ch < 0xA0)) {
                asciiish = false;
                break;
            }
        }
        if (!asciiish)
            continue;
        if (!o.stream.contains("BT") || !o.stream.contains("ET"))
            continue;
        const bool looksContent = o.stream.contains("Tj") || o.stream.contains("TJ")
                                  || o.stream.contains("Td") || o.stream.contains(" Tm")
                                  || o.stream.contains(" Tf");
        if (!looksContent)
            continue;
        const QString seg = pdfContentText(o.stream, globalCmap, fontCmaps, QHash<QString, QString>());
        if (!seg.isEmpty()) {
            if (!text.isEmpty())
                text += QStringLiteral("\n\n");
            text += seg;
        }
    }
    if (text.trimmed().isEmpty()) {
        *noText = true;
        if (err) *err = Text::Local::kDocPdfNoText;
        return QString();
    }
    return text.trimmed();
}

} // namespace

// ============================================================================
// 对外接口
// ============================================================================
bool isLegacyDocSuffix(const QString &suffixLower)
{
    return suffixLower == QLatin1String("doc") || suffixLower == QLatin1String("xls")
           || suffixLower == QLatin1String("ppt");
}

bool isDocumentSuffix(const QString &suffixLower)
{
    return suffixLower == QLatin1String("docx") || suffixLower == QLatin1String("xlsx")
           || suffixLower == QLatin1String("pptx") || suffixLower == QLatin1String("pdf")
           || isLegacyDocSuffix(suffixLower);
}

QString documentKindName(const QString &suffixLower)
{
    if (suffixLower == QLatin1String("docx") || suffixLower == QLatin1String("doc"))
        return QStringLiteral("Word 文档");
    if (suffixLower == QLatin1String("xlsx") || suffixLower == QLatin1String("xls"))
        return QStringLiteral("Excel 表格");
    if (suffixLower == QLatin1String("pptx") || suffixLower == QLatin1String("ppt"))
        return QStringLiteral("PowerPoint 演示");
    if (suffixLower == QLatin1String("pdf"))
        return QStringLiteral("PDF 文档");
    return QString();
}

bool inflateRawForTest(const QByteArray &in, QByteArray *out, int maxOut)
{
    return inflateRawImpl(in, out, maxOut);
}

DocumentTextResult extractDocumentBytes(const QByteArray &bytes,
                                        const QString &suffixLower,
                                        qint64 maxBytes)
{
    DocumentTextResult r;
    const QString suffix = suffixLower.toLower();
    if (isLegacyDocSuffix(suffix)) {
        r.error = Text::Local::kDocLegacyUnsupported.arg(documentKindName(suffix), suffix);
        return r;
    }
    if (suffix != QLatin1String("docx") && suffix != QLatin1String("xlsx")
        && suffix != QLatin1String("pptx") && suffix != QLatin1String("pdf")) {
        r.error = Text::Local::kFormatUnsupported.arg(documentKindName(suffix), suffix);
        return r;
    }
    if (bytes.isEmpty()) {
        r.error = Text::Local::kDocCorrupt;
        return r;
    }
    // 加密 OOXML（设置了打开密码）：不是 ZIP，是 OLE 复合文档（D0 CF 11 E0）
    if (bytes.size() >= 8 && quint8(bytes.at(0)) == 0xD0 && quint8(bytes.at(1)) == 0xCF
        && quint8(bytes.at(2)) == 0x11 && quint8(bytes.at(3)) == 0xE0) {
        if (suffix != QLatin1String("pdf")) {
            r.encrypted = true;
            r.error = Text::Local::kDocEncrypted;
            return r;
        }
    }
    QString text;
    if (suffix == QLatin1String("pdf")) {
        if (!bytes.startsWith("%PDF")) {
            r.error = Text::Local::kDocCorrupt;
            return r;
        }
        QString err;
        bool enc = false, noText = false;
        text = extractPdf(bytes, &err, &enc, &noText);
        if (enc || noText) {
            r.encrypted = enc;
            r.noText = noText;
            r.error = err;
            return r;
        }
        if (text.trimmed().isEmpty()) {
            r.noText = true;
            r.error = Text::Local::kDocPdfNoText;
            return r;
        }
    } else {
        if (!bytes.startsWith("PK")) {
            r.error = Text::Local::kDocNotZip;
            return r;
        }
        QVector<ZipEntry> entries;
        QString err;
        if (!readZipDirectory(bytes, &entries, &err)) {
            r.error = err.isEmpty() ? Text::Local::kDocCorrupt : err;
            return r;
        }
        if (suffix == QLatin1String("docx")) {
            text = extractDocx(bytes, entries, &err);
        } else if (suffix == QLatin1String("xlsx")) {
            text = extractXlsx(bytes, entries, &err);
        } else {
            text = extractPptx(bytes, entries, &err);
        }
        if (!err.isEmpty() && text.isEmpty()) {
            r.error = err;
            return r;
        }
        if (text.trimmed().isEmpty()) {
            r.noText = true;
            r.error = Text::Local::kDocNoText;
            return r;
        }
    }
    // 截断到 maxBytes（按 UTF-8 字节，回退到整字边界）
    QByteArray utf8 = text.toUtf8();
    if (maxBytes > 0 && utf8.size() > maxBytes) {
        utf8.truncate(int(maxBytes));
        // 去掉半个 UTF-8 字符
        int n = utf8.size();
        for (int back = 1; back <= 3 && back <= n; ++back) {
            const unsigned char b = quint8(utf8.at(n - back));
            if (b < 0x80)
                break;
            if ((b & 0xC0) == 0x80)
                continue;
            int expect = 2;
            if ((b & 0xF0) == 0xE0) expect = 3;
            else if ((b & 0xF8) == 0xF0) expect = 4;
            if (back < expect)
                utf8.truncate(n - back);
            break;
        }
        r.truncated = true;
    }
    r.text = QString::fromUtf8(utf8);
    r.ok = true;
    return r;
}

DocumentTextResult extractDocumentText(const QString &path,
                                       const QString &suffixLower,
                                       qint64 maxBytes)
{
    DocumentTextResult r;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        r.error = Text::Local::kFileOpenFail.arg(path);
        return r;
    }
    // 读取上限：文档本体过大时截断读取（解压后再按 maxBytes 截文本）
    const qint64 kMaxFileBytes = 64 * 1024 * 1024;
    const QByteArray bytes = f.read(kMaxFileBytes);
    f.close();
    return extractDocumentBytes(bytes, suffixLower, maxBytes);
}

} // namespace DeskMate
