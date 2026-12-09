#include "PetApplication.h"

#include "SettingsStore.h"
#include "CapabilityBus.h"
#include "ExtensionManager.h"
#include "PetEngine.h"
#include "platform/SingleInstanceGuard.h"

#include "features/pet/PetModel.h"
#include "features/workbuddy/WorkBuddyLinkExtension.h"

namespace LingChong {

PetApplication::PetApplication(QObject *parent)
    : QObject(parent)
{
}

PetApplication::~PetApplication()
{
    if (m_settings)
        m_settings->save();
}

bool PetApplication::initialize()
{
    if (m_initialized)
        return true;

    // 1. 单实例守护：已有实例运行时激活旧实例并退出
    m_guard = new SingleInstanceGuard(this);
    if (!m_guard->tryLock()) {
        return false;
    }
    connect(m_guard, &SingleInstanceGuard::activationRequested,
            this, &PetApplication::onActivationRequested);

    // 2. 配置存储
    m_settings = new SettingsStore(this);
    m_settings->load();

    // 3. 能力总线 + 扩展管理器
    m_bus = new CapabilityBus(this);
    m_extensions = new ExtensionManager(m_bus, m_settings, this);

    // 4. 宠物本体（模型 + 引擎；窗口由 QML 创建后经 attachWindow 接入）
    m_model = new PetModel(this);
    m_engine = new PetEngine(m_bus, m_extensions, m_settings, this);
    m_engine->setModel(m_model);

    // 5. 注册扩展（新功能在此注册即接入）
    setupExtensions();

    m_initialized = true;
    return true;
}

void PetApplication::setupExtensions()
{
    // WorkBuddy 联动只是众多扩展之一；删除本行，其余功能照常运行
    m_extensions->registerExtension(
        std::make_unique<WorkBuddyLinkExtension>(m_bus));
}

void PetApplication::attachWindow(QWindow *window)
{
    m_window = window;
    // QML 根窗口就绪后接入系统能力（置顶 + 任务栏隐藏 + 交互信号）
    if (m_engine)
        m_engine->attachWindow(window);
}

void PetApplication::onActivationRequested()
{
    // 已有实例收到二次启动信号：把窗口唤回前台
    if (!m_window)
        return;

    m_window->show();
    m_window->requestActivate();
}

} // namespace LingChong
