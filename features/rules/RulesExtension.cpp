#include "RulesExtension.h"
#include "RuleMatch.h"
#include "interfaces/TextCatalog.h"
#include "core/CapabilityBus.h"
#include "core/SettingsStore.h"
#include "core/SiteTemplateDoc.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>

namespace DeskMate {

RulesExtension::RulesExtension(CapabilityBus *bus, SettingsStore *settings, QObject *parent)
    : QObject(parent)
    , m_bus(bus)
    , m_settings(settings)
{
}

RulesExtension::~RulesExtension()
{
    // shutdown() 已由 ExtensionManager 在 bus 销毁前调用；此处 m_bus 已为空，安全
}

FeatureManifest RulesExtension::manifest() const
{
    FeatureManifest m;
    m.id = QStringLiteral("rules");
    m.name = Text::Rules::kManifestName;
    m.version = QStringLiteral("0.1.0");
    m.apiVersion = 1;
    return m;
}

void RulesExtension::initialize()
{
    if (m_initialized)
        return;
    m_initialized = true;
    registerTools();
}

void RulesExtension::setEnabled(bool enabled)
{
    if (m_enabled == enabled)
        return;
    m_enabled = enabled;
    if (enabled)
        registerTools();
    else
        unregisterTools();
}

void RulesExtension::shutdown()
{
    unregisterTools();
    m_bus = nullptr;
    m_settings = nullptr;
}

void RulesExtension::unregisterTools()
{
    if (!m_bus)
        return;
    m_bus->unregisterTool(QStringLiteral("match_rule"));
}

void RulesExtension::registerTools()
{
    if (!m_bus)
        return;

    // ---- match_rule：按文件名匹配外部规则（D-103）----
    // 只列目录 + 匹配文件名，不读内容（用户拍板：暂不实现目录内容检索）。
    // 命中返回完整路径，AI 随后用 read_file 读取解析——读取能力复用既有工具。
    CapabilityBus::ToolSpec matchRule;
    matchRule.name = QStringLiteral("match_rule");
    matchRule.category = QStringLiteral("files");
    matchRule.title = Text::Rules::kToolTitle;
    matchRule.description = Text::Rules::kToolDesc;
    matchRule.aliases = QStringList{QStringLiteral("匹配规则"), QStringLiteral("查规则"),
                                    QStringLiteral("找规则"), QStringLiteral("规则文件")};
    matchRule.synonyms = QStringList{QStringLiteral("规则"), QStringLiteral("口径"), QStringLiteral("工时规则"),
                                     QStringLiteral("业务规则"), QStringLiteral("按规则"), QStringLiteral("规则文件"),
                                     QStringLiteral("找规则"), QStringLiteral("查规则")};
    matchRule.examples = QStringList{QStringLiteral("/匹配规则 工时"),
                                     QStringLiteral("找一下工时计算的规则文件")};
    QJsonObject qparam;
    qparam.insert(QStringLiteral("name"), QStringLiteral("query"));
    qparam.insert(QStringLiteral("kind"), QStringLiteral("nl"));
    matchRule.params = QJsonArray{qparam};
    QJsonObject params;
    params.insert(QStringLiteral("type"), QStringLiteral("object"));
    QJsonObject props;
    QJsonObject queryProp;
    queryProp.insert(QStringLiteral("type"), QStringLiteral("string"));
    queryProp.insert(QStringLiteral("description"),
                     QStringLiteral("用户需求的关键词，如「工时」「考勤口径」"));
    props.insert(QStringLiteral("query"), queryProp);
    params.insert(QStringLiteral("properties"), props);
    params.insert(QStringLiteral("required"), QJsonArray{QStringLiteral("query")});
    matchRule.paramsJson = params;
    matchRule.localCallable = true;
    matchRule.slashUsage = QStringLiteral("/匹配规则");
    matchRule.directResult = false;   // 取数类：候选是给 AI 的原料（B8）
    SettingsStore *settings = m_settings;
    matchRule.handler = [settings](const QJsonObject &args) -> QJsonObject {
        QJsonObject out;
        auto fail = [&out](const QString &err) {
            out.insert(QStringLiteral("ok"), false);
            out.insert(QStringLiteral("error"), err);
            return out;
        };
        const QString query = args.value(QStringLiteral("query")).toString().trimmed();
        if (query.isEmpty())
            return fail(Text::Rules::kNeedQuery);

        const QString ruleDir = settings ? settings->ruleDir()
                                         : SettingsStore::defaultRuleDir();
        const QFileInfo di(ruleDir);
        // 目录不存在：如实报 + 引导（不自动创建——规则目录该由用户放文件，
        // 空建一个目录只会让用户以为"配好了"却永远匹配不到）。
        if (!di.exists() || !di.isDir())
            return fail(Text::Rules::kDirMissing.arg(ruleDir));

        QDir dir(ruleDir);
        QFileInfoList entries = dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot,
                                                  QDir::Name);
        // T-998 / D-115：规则目录里的站点模板规则文档是软件配置，不是业务规则，不参与 match_rule。
        const QString tplDoc = siteTemplateDocFileName();
        for (int i = entries.size() - 1; i >= 0; --i) {
            if (entries.at(i).fileName() == tplDoc)
                entries.removeAt(i);
        }
        if (entries.isEmpty())
            return fail(Text::Rules::kDirEmpty.arg(ruleDir));

        QStringList names;
        for (const QFileInfo &e : entries)
            names << e.fileName();
        const QList<RuleCandidate> cands = matchRuleFiles(query, names);
        if (cands.isEmpty()) {
            // 未匹配：如实报 + 列出可用文件 + 下一步（绝不猜一套规则）
            QString listing;
            int shown = 0;
            for (const QString &n : names) {
                if (shown >= 20) {
                    listing += QStringLiteral("…（其余 %1 个未列出）").arg(names.size() - shown);
                    break;
                }
                listing += QStringLiteral("- ") + n + QLatin1Char('\n');
                ++shown;
            }
            return fail(Text::Rules::kNoMatch.arg(query, listing.trimmed()));
        }

        QString result = Text::Rules::kMatchHead.arg(query, ruleDir);
        int idx = 1;
        for (const RuleCandidate &c : cands) {
            result += Text::Rules::kMatchItem
                          .arg(idx++)
                          .arg(c.fileName, dir.absoluteFilePath(c.fileName), c.reason);
        }
        result += Text::Rules::kMatchTail;
        out.insert(QStringLiteral("ok"), true);
        out.insert(QStringLiteral("result"), result);
        return out;
    };
    m_bus->registerTool(matchRule);
}

} // namespace DeskMate
