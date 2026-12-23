#include "Bootstrap.h"

#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QGuiApplication>
#include <QDebug>
#include <QWindow>

#include "core/AppShell.h"
#include "core/SettingsStore.h"
#include "core/CapabilityBus.h"
#include "TodoAdapter.h"
#include "features/conversation/ConversationExtension.h"
#include "features/feishu/FeishuExtension.h"
#include "features/manual/FeatureManual.h"
#include "features/webread/WebReadExtension.h"   // D-101
#include "integration/FeishuConnector.h"
#include "integration/FeishuOAuthBackend.h"
#include "integration/IFeishuBackend.h"
#include "integration/WebPolicy.h"   // T-1009：网络出口统一策略钩子
#include "platform/DataPaths.h"   // D-111：组合根注入回复图落盘目录

namespace DeskMate {

AppBootstrap::AppBootstrap() = default;
AppBootstrap::~AppBootstrap() = default;

bool AppBootstrap::initialize()
{
    // 飞书 OAuth 后端（D-33）：DeskMate 自己完成授权，不依赖任何外部 CLI。
    // 堆分配：所有权在 initialize() 时转交 AppCore（setParent），
    // 绝不能用栈对象——setParent 后会被 Qt 二次析构。
    auto *feishuConnector = new FeishuConnector(
        std::unique_ptr<IFeishuBackend>(
            new FeishuOAuthBackend(&m_credentialStore, &m_httpClient)));

    // 注入必须在 initialize() 之前：setupExtensions() 在内部注册扩展，
    // 届时扩展就要取得这些指针。
    m_core.setScheduler(&m_scheduler);
    m_core.setCredentialProbe([this](const QString &key) { return m_credentialStore.get(key); });
    m_core.setLlmClient(&m_llmClient);
    // D-111：回复图落保存根 images/（integration 层不依赖 platform，经组合根注入）。
    m_llmClient.setImagesDirProvider([]() { return DataPaths::imagesDir(); });
    m_core.setCredentialStore(&m_credentialStore);
    m_core.setHttpClient(&m_httpClient);   // D-101：网页直读复用同一 HTTP 基建
    // T-1009：网络出口统一策略钩子——HttpClient 每个 hop（含重定向）强制过 WebPolicy，
    // 安全边界从"features 自觉调用"变"结构强制"，新插件不可能忘记过闸门。
    m_httpClient.setUrlPolicy([this](const QString &url) -> QString {
        SettingsStore *s = m_core.settings();
        if (!s)
            return QString();   // 设置未就绪（自测早期）不做策略评估
        WebPolicyInput in;
        in.openNet = s->webOpenNet();
        in.hostConfigured = !s->webTokenScheme(QUrl(url).host()).isEmpty();
        const WebDecision d = evaluateWebUrl(url, in);
        return d.allowed ? QString() : d.reason;
    });
    // T-1016（D-126）：已配令牌域豁免「解析后私网」拦截——内网站点域名解析到
    // 私网是正常形态，用户配令牌=显式授权访问（D-109/D-115 承诺）。
    // IP 字面量直连私网与未配域仍恒拒（HttpClient 内安全底线不放松）。
    m_httpClient.setTrustedHostPredicate([this](const QString &host) -> bool {
        SettingsStore *s = m_core.settings();
        return s && !s->webTokenScheme(host).isEmpty();
    });
    m_core.setFeishuConnector(feishuConnector);
    return m_core.initialize();
}

QWindow *AppBootstrap::setupUi(QQmlApplicationEngine &engine, bool selfTest)
{
    Q_UNUSED(selfTest);
    // ---- QML 上下文注入（QML 仅视图层，业务全在 C++）----
    //
    // petSettings 名字带 pet 前缀是**刻意保留的 QML 契约名**（D-79/D-80）：
    // pages/SettingsPage.qml 有 4 处实际读取。改名失败的代价是设置页读不到
    // 配置（QML 对不存在的标识符静默为 undefined，开关点不动）。
    // 不为美观承担静默失效的风险——真要改须 QML+C++ 同步改并跑 E15 验证。
    if (SettingsStore *settings = m_core.settings())
        engine.rootContext()->setContextProperty(QStringLiteral("petSettings"), settings);
    // conversation 必须在 engine.load() 之前注入：QML 加载时解析标识符，
    // 之后注入对已加载组件不可见（曾因注入过晚导致单击无响应）。
    if (ConversationExtension *conversation = m_core.conversation())
        engine.rootContext()->setContextProperty(QStringLiteral("conversation"), conversation);
    // 飞书（REQ-232）：设置页配置卡片（T-923 挂回，D-78 追认）。
    if (FeishuExtension *feishu = m_core.feishu())
        engine.rootContext()->setContextProperty(QStringLiteral("feishu"), feishu);
    // 功能手册能力表（T-277）。名字用 featureManualModel 而不是 featureManual——
    // 后者是 QML 根窗口 id，同名会让 QML 读到自己（分类列表为空）。
    if (FeatureManual *manual = m_core.manual())
        engine.rootContext()->setContextProperty(QStringLiteral("featureManualModel"), manual);
    // D-101：网页直读（设置页令牌管理卡片用）。未注入 http 时为空，卡片侧判空。
    if (WebReadExtension *web = m_core.webRead())
        engine.rootContext()->setContextProperty(QStringLiteral("webRead"), web);
    // D-105：原生选目录对话框（设置页本地路径卡片「选择」按钮用）。
    engine.rootContext()->setContextProperty(QStringLiteral("systemDialog"), &m_folderDialog);
    // D-112：界面文案桥（QML 用 tr.id("#000001") 取 translate.json 的值）。
    // 必须也在 engine.load() 之前注入，否则 QML 解析 tr 时得到 undefined。
    engine.rootContext()->setContextProperty(QStringLiteral("tr"), &m_textBridge);

    // ---- 主窗外壳（T-288 起唯一形态）----
    m_shell = new AppShell(qApp);
    m_core.setShell(m_shell);
    m_shell->setBus(m_core.bus());
    m_shell->setSettings(m_core.settings());
    // D-111：启动后台迁移成功 → 系统通知（0=无旧数据不提示）。initialize 里
    // load 已 waitMigration，结果存 DataPaths；这里 shell 建好直接补发提示。
    const int migrated = DataPaths::lastMigrationMoved();
    if (migrated > 0)
        m_shell->notify(QStringLiteral("数据迁移完成"),
                        QStringLiteral("已把 %1 个旧数据文件迁到保存路径，旧路径内容已清理。")
                            .arg(migrated));

    // 待办适配（T-947 拆入 TodoAdapter）：形状转换在 app 层，core 零判断。
    attachTodoAdapter(m_core, m_shell);

    engine.rootContext()->setContextProperty(QStringLiteral("appShell"), m_shell);
    engine.load(QUrl(QStringLiteral("qrc:/qml/MainWindow.qml")));
    if (engine.rootObjects().isEmpty()) {
        // QQmlApplicationEngine 没有 errors()；具体错误 Qt 已打到日志。
        qCritical() << "[DeskMate] MainWindow.qml load failed（详见上方 QML 报错）";
        return nullptr;
    }

    QWindow *shellWindow = qobject_cast<QWindow *>(engine.rootObjects().constFirst());
    if (shellWindow) {
        m_shell->attachWindow(shellWindow);
        // 两处都要调：shell 管窗口标志（长什么样），core 管二次启动唤回前台。
        m_core.attachWindow(shellWindow);
        m_shell->setupTray();
    }

    // 两条退出路径分别接线（T-288 曾漏接命令通道那条：quit 回 ok 但进程不退）。
    QObject::connect(m_shell, &AppShell::quitRequested, qApp, []() { qApp->quit(); });
    QObject::connect(&m_core, &AppCore::quitRequested, qApp, []() { qApp->quit(); });
    return shellWindow;
}

} // namespace DeskMate
