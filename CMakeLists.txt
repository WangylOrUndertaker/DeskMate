cmake_minimum_required(VERSION 3.21)

# 版本号与 README.md 的「版本」行必须一致（T-291）。
# 改名前是 SpiritPet 0.3.0；T-288 删宠物后 README 已写 v0.4.0，这里却停在 0.3.0，
# 于是 `--status` 的 version 字段、安装包名、exe 版本资源三处一起报 0.3.0。
# 门禁 check-doc-facts.py 只比对文档之间的一致性，不读 CMakeLists，故未拦住。
project(DeskMate VERSION 0.4.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

# Qt5 配置：允许通过 CMAKE_PREFIX_PATH 指定 Qt 位置
find_package(Qt5 5.15 REQUIRED COMPONENTS Core Gui Quick QuickControls2 Qml Sql Network Concurrent Test)

set(CMAKE_INCLUDE_CURRENT_DIR ON)

# ============ 源码布局（分层架构，详见 README）============
#   app/         程序入口（main.cpp：依赖注入 + 信号响应 + 自检模式）
#   core/        内核：生命周期/情绪/设置/总线/扩展管理（零业务依赖）
#   platform/    平台层：Windows 系统集成（置顶/穿透/全屏检测/自启/单实例）
#   interfaces/  扩展接口：IFeature / ITaskSource（扩展与内核的契约）
#   integration/ 集成层：外部系统接入接口与实现（IConnector / IHttpClient / IScheduler …）
#   features/    扩展：pet（本体）/ workbuddy（任务联动，可拆卸）
#   ui/qml/      QML 视图层（仅布局与绑定，零业务逻辑）
#   ui/assets/   UI 设计资产
#   tools/       辅助工具（dev 开发脚本 / test 测试脚本）
#   docs/        文档（dev 开发文档 / test 测试文档 / DIRECTIVES 指令台账）

# ============ 分层静态库（T-947 / D-80，架构 P1-3 物理隔离）============
# 依赖方向用 target_link_libraries 焊死：反向依赖在**链接期**失败，
# 不再只靠 check-deps.py 扫文本（脚本可被绕过，链接器绕不过）。
#
#   dm_features  → dm_integration dm_core dm_interfaces
#   dm_integration → dm_core dm_interfaces Qt5::Network/Sql
#   dm_core      → dm_platform dm_interfaces Qt5::Gui/Quick（AppShell 欠账已登记）
#   dm_platform  → dm_interfaces Qt5::Core/Gui
#   dm_interfaces→ Qt5::Core（header-only）
#   DeskMate(app)→ 全部（组合根表面，唯一知道所有层的地方）
#
# 组合根例外（core/AppCore.cpp、core/CommandChannel.cpp include features/integration）
# 在静态库形态下天然成立：core 库不链接 features，但 AppCore 引用的扩展符号
# 由最终 exe 链接时解析（静态库允许未解析符号）——物理隔离守的是
# 「core 不得反向依赖 features 的**库**」，组合根白名单仍由 check-deps 登记。

set(DESKMATE_APP_SOURCES
    app/main.cpp
    app/Bootstrap.cpp
    app/TodoAdapter.cpp
    app/Diagnostics.cpp
)
set(DESKMATE_APP_HEADERS
    app/Bootstrap.h
    app/TodoAdapter.h
    app/Diagnostics.h
)
# D-120/T-1003：selftest 移出产品 exe——测试代码物理隔离到 deskmate-selftest.exe。
# selftest.cpp/selftest.h 不再编进 DeskMate，改由独立自测 exe 编译（链接同套静态库）。
set(DESKMATE_SELFTEST_SOURCES
    app/selftest_main.cpp
    app/selftest.cpp
    app/Bootstrap.cpp
    app/TodoAdapter.cpp
    app/Diagnostics.cpp
)
set(DESKMATE_SELFTEST_HEADERS
    app/selftest.h
    app/Bootstrap.h
    app/TodoAdapter.h
    app/Diagnostics.h
)
set(DESKMATE_CORE_SOURCES
    core/AppCore.cpp
    core/CommandChannel.cpp
    core/AppShell.cpp
    core/SettingsStore.cpp
    core/SiteTemplateDoc.cpp
    core/CapabilityBus.cpp
    core/ExtensionManager.cpp
    core/IntentResolver.cpp
)
set(DESKMATE_CORE_HEADERS
    core/AppCore.h
    core/CommandChannel.h
    core/AppShell.h
    core/SettingsStore.h
    core/SiteTemplateDoc.h
    core/CapabilityBus.h
    core/ExtensionManager.h
    core/IntentResolver.h
)
set(DESKMATE_PLATFORM_SOURCES
    platform/SystemIntegrationWin.cpp
    platform/AutoStart.cpp
    platform/SingleInstanceGuard.cpp
    platform/WindowDragHelper.cpp
    platform/NativeFolderDialog.cpp
    platform/DataPaths.cpp
)
set(DESKMATE_PLATFORM_HEADERS
    platform/SystemIntegrationWin.h
    platform/AutoStart.h
    platform/SingleInstanceGuard.h
    platform/WindowDragHelper.h
    platform/NativeFolderDialog.h
    platform/DataPaths.h
)
set(DESKMATE_INTERFACES_HEADERS
    interfaces/IFeature.h
    interfaces/ITaskSource.h
    interfaces/TextCatalog.h
    interfaces/TextBridge.h
)
# D-92：用户可见话术唯一事实源（纯数据，零依赖，放最底层供各层引用）
set(DESKMATE_INTERFACES_SOURCES
    interfaces/TextCatalog.cpp
    interfaces/TextBridge.cpp
)
set(DESKMATE_INTEGRATION_SOURCES
    integration/Scheduler.cpp
    integration/HttpClient.cpp
    integration/MockConnector.cpp
    integration/WindowsCredentialStore.cpp
    integration/OpenAiLlmClient.cpp
    integration/FeishuCapabilities.cpp
    integration/FeishuDateRange.cpp
    integration/LlmErrorText.cpp
    integration/FeishuErrorText.cpp
    integration/FeishuOAuthBackend.cpp
    integration/FeishuConnector.cpp
    integration/DocumentText.cpp
    integration/FeishuDocSearch.cpp
    integration/WebPolicy.cpp
    integration/HtmlToText.cpp
    integration/MarkdownRender.cpp
    integration/SiteSearchFormat.cpp
    integration/ConversationFormat.cpp
    integration/ContextBudget.cpp
    integration/TodoIntent.cpp
    integration/TodoIntentParser.cpp
)
set(DESKMATE_INTEGRATION_HEADERS
    integration/IConnector.h
    integration/IHttpClient.h
    integration/ICredentialStore.h
    integration/IScheduler.h
    integration/Scheduler.h
    integration/HttpClient.h
    integration/MockConnector.h
    integration/WindowsCredentialStore.h
    integration/ILlmClient.h
    integration/OpenAiLlmClient.h
    integration/IFeishuBackend.h
    integration/FeishuCapabilities.h
    integration/FeishuDateRange.h
    integration/LlmErrorText.h
    integration/FeishuErrorText.h
    integration/FeishuOAuthBackend.h
    integration/WebPolicy.h
    integration/HtmlToText.h
    integration/MarkdownRender.h
    integration/SiteSearchFormat.h
    integration/ConversationFormat.h
    integration/ContextBudget.h
    integration/TodoIntent.h
    integration/TodoIntentParser.h
    integration/FeishuConnector.h
    integration/DocumentText.h
    integration/FeishuDocSearch.h
)
set(DESKMATE_FEATURES_SOURCES
    features/workbuddy/WorkBuddyLinkExtension.cpp
    features/workbuddy/ProgressFileReader.cpp
    features/workbuddy/DatabaseSnapshotReader.cpp
    features/workbuddy/IpcClient.cpp
    features/todo/TodoExtension.cpp
    features/conversation/ConversationExtension.cpp
    features/conversation/ConversationMessageModel.cpp
    features/conversation/SessionStore.cpp
    features/conversation/AttachmentIntake.cpp
    features/conversation/ToolLoopController.cpp
    features/conversation/MessageFacade.cpp
    features/conversation/ChatScrollController.cpp
    features/conversation/LocalSkillRouter.cpp
    features/conversation/ConnProbe.cpp
    features/conversation/ConversationLoopGuard.cpp
    features/feishu/FeishuExtension.cpp
    features/manual/FeatureManual.cpp
    features/localfiles/LocalFilesExtension.cpp
    features/rules/RuleMatch.cpp
    features/rules/RulesExtension.cpp
    features/webread/WebReadExtension.cpp
)
set(DESKMATE_FEATURES_HEADERS
    features/workbuddy/WorkBuddyLinkExtension.h
    features/workbuddy/ProgressFileReader.h
    features/workbuddy/DatabaseSnapshotReader.h
    features/workbuddy/IpcClient.h
    features/todo/TodoExtension.h
    features/conversation/ConversationExtension.h
    features/conversation/ConversationMessageModel.h
    features/conversation/SessionStore.h
    features/conversation/AttachmentIntake.h
    features/conversation/ToolLoopController.h
    features/conversation/MessageFacade.h
    features/conversation/ChatScrollController.h
    features/conversation/LocalSkillRouter.h
    features/conversation/ConnProbe.h
    features/feishu/FeishuExtension.h
    features/manual/FeatureManual.h
    features/localfiles/LocalFilesExtension.h
    features/rules/RuleMatch.h
    features/rules/RulesExtension.h
    features/webread/WebReadExtension.h
)

# 兼容旧名（tools 脚本/文档仍引用 PET_QML；源码清单已按层拆分）
set(PET_SOURCES ${DESKMATE_APP_SOURCES} ${DESKMATE_CORE_SOURCES} ${DESKMATE_PLATFORM_SOURCES} ${DESKMATE_INTEGRATION_SOURCES} ${DESKMATE_FEATURES_SOURCES})
set(PET_HEADERS ${DESKMATE_APP_HEADERS} ${DESKMATE_CORE_HEADERS} ${DESKMATE_PLATFORM_HEADERS} ${DESKMATE_INTERFACES_HEADERS} ${DESKMATE_INTEGRATION_HEADERS} ${DESKMATE_FEATURES_HEADERS})

add_library(dm_interfaces STATIC ${DESKMATE_INTERFACES_SOURCES} ${DESKMATE_INTERFACES_HEADERS})
target_link_libraries(dm_interfaces PUBLIC Qt5::Core)
target_include_directories(dm_interfaces PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
set_target_properties(dm_interfaces PROPERTIES LINKER_LANGUAGE CXX)

add_library(dm_platform STATIC ${DESKMATE_PLATFORM_SOURCES} ${DESKMATE_PLATFORM_HEADERS})
target_link_libraries(dm_platform PUBLIC dm_interfaces Qt5::Core Qt5::Gui Qt5::Network)

add_library(dm_core STATIC ${DESKMATE_CORE_SOURCES} ${DESKMATE_CORE_HEADERS})
target_link_libraries(dm_core PUBLIC dm_platform dm_interfaces Qt5::Core Qt5::Gui Qt5::Quick Qt5::Qml)

add_library(dm_integration STATIC ${DESKMATE_INTEGRATION_SOURCES} ${DESKMATE_INTEGRATION_HEADERS})
target_link_libraries(dm_integration PUBLIC dm_core dm_interfaces Qt5::Core Qt5::Network Qt5::Sql Qt5::Concurrent)

add_library(dm_features STATIC ${DESKMATE_FEATURES_SOURCES} ${DESKMATE_FEATURES_HEADERS})
target_link_libraries(dm_features PUBLIC dm_integration dm_core dm_interfaces Qt5::Core Qt5::Gui Qt5::Network Qt5::Sql)

# 可执行文件名 = 产品名 DeskMate（T-287 改名）。
# T-947：exe 只编 app 层（组合根表面），其余各层经静态库链接。
add_executable(DeskMate ${DESKMATE_APP_SOURCES} ${DESKMATE_APP_HEADERS})

target_link_libraries(DeskMate PRIVATE
    dm_features dm_integration dm_core dm_platform dm_interfaces
    Qt5::Core Qt5::Gui Qt5::Quick Qt5::QuickControls2 Qt5::Qml Qt5::Sql Qt5::Network Qt5::Concurrent
)

# Windows 特有设置：系统库 + exe 文件图标（ui/assets/app.rc，图标由 gen-icon.py 生成）
if(WIN32)
    # comdlg32：T-240 用纯 Win32 的 GetOpenFileName 弹选图对话框，零新增体积。
    # （Qt5Widgets 方案只多 5.5MB，并非"安装包翻倍"——那句话是 AI 自己在风险表里写的
    #   评估被误当成用户约束引用，已订正。这里选 Win32 是因为它 0 成本，不是因为禁止 Widgets。）
    target_link_libraries(DeskMate PRIVATE shell32 advapi32 comdlg32 dbghelp ole32)

    # ⚠ T-917 修：**必须显式声明 app.rc 对 deskmate.ico 的依赖**。
    #
    # CMake 不解析 .rc 文件内容，它只知道"这个 .rc 要编"，**不知道 .rc 里
    # `IDI_APPICON ICON "deskmate.ico"` 引用了哪个文件**。于是生成的 ninja 规则是：
    #     build app.rc.res: RC_COMPILER__DeskMate … F:\…\ui\assets\app.rc
    # ——输入只有 app.rc 一个。换图标后 rc.exe **不会重跑**，旧的 .res 被直接链进 exe。
    #
    # 实测后果（2026-12-15）：`deskmate.ico` 21:39 换成新版，
    # `build-ninja/…/app.rc.res` 停在 19:57，exe 22:11 链接完成 —— 
    # 用户从 build-ninja\bin 打开，任务栏/托盘/exe 三处**全是旧图标**，
    # 而自测 24/24 全绿、静态门禁 8 项全过，没有任何一处报警。
    # 这不是"忘了构建"，是构建系统**不知道图标变了**，比忘记构建危险得多。
    #
    # `OBJECT_DEPENDS` 是 CMake 给这种情况的正规入口：只影响该源文件的增量判定。
    set_source_files_properties(ui/assets/app.rc PROPERTIES
        OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/deskmate.ico")
    target_sources(DeskMate PRIVATE ui/assets/app.rc)

    # GUI 子系统（T-217）：CMake 默认给 add_executable 用 CONSOLE 子系统，
    # 双击运行时系统会为它分配一个黑色控制台窗口——用户不需要也关不掉。
    # 设 WIN32_EXECUTABLE 后 PE 头 Subsystem 变为 2(WINDOWS)，不再出现控制台。
    # 代价：stdout 没有控制台承载 → 自测/排查日志改由 --log <file> 落盘（见 app/main.cpp）。
    # 校验方法：python -c "…读 PE 头 0x5c 处 2 字节，应为 2"
    set_target_properties(DeskMate PROPERTIES WIN32_EXECUTABLE TRUE)
endif()

target_include_directories(DeskMate PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/core
    ${CMAKE_CURRENT_SOURCE_DIR}/platform
    ${CMAKE_CURRENT_SOURCE_DIR}/interfaces
    ${CMAKE_CURRENT_SOURCE_DIR}/integration
)

# QML 资源
# QML 源文件清单（供 IDE 索引与增量构建）。
# ⚠ **真正的打包清单是 ui/qml/qml.qrc**，不是这个变量：
# rcc 只读 qrc，这里漏一个文件不会导致构建失败，只会让 IDE 里看不到它。
# 两处必须同步——T-288 删宠物时就是靠 qml.qrc 才发现 ProgressBubble 还挂着。
set(PET_QML
    ui/qml/MainWindow.qml
    ui/qml/pages/ChatPage.qml
    ui/qml/pages/TodoPage.qml
    ui/qml/pages/FeaturesPage.qml
    ui/qml/pages/SettingsPage.qml
    ui/qml/ThemeTokens.qml
    ui/qml/ReminderBubble.qml
    ui/qml/ToggleSwitch.qml
    ui/qml/FormField.qml
    ui/qml/PrimaryButton.qml
    ui/qml/SecondaryButton.qml
    ui/qml/IconButton.qml
    ui/qml/TextButton.qml
    ui/qml/HintIcon.qml
    ui/qml/IconGlyph.qml
    ui/qml/ScrollArea.qml
    ui/qml/AppScrollBar.qml
    ui/qml/ConfirmDialog.qml
    ui/qml/ChatSearchDialog.qml
    ui/qml/ChatSessionPanel.qml
    ui/qml/SettingsRow.qml
    ui/qml/SettingsEditDialog.qml
    ui/qml/settings/SectionGeneral.qml
    ui/qml/settings/SectionAi.qml
    ui/qml/settings/SectionFeishu.qml
    ui/qml/settings/SectionWeb.qml
    ui/qml/settings/SectionStorage.qml
    ui/qml/settings/SectionAbout.qml
    ui/qml/qmldir
)

qt5_add_resources(PET_QRC_SOURCES "ui/qml/qml.qrc")
target_sources(DeskMate PRIVATE ${PET_QRC_SOURCES})

# T-935（修 T-902）：CMake 不解析 .qrc 内容，不知道它引用了哪些 QML 文件。
# 改 QML 后 rcc 不会重跑，旧资源被链进 exe——与 T-917 图标事故同构。
# 照抄 T-917 的 OBJECT_DEPENDS 修法：让 qml.qrc 对全部 QML 文件显式依赖，
# 改任一 QML 即触发 rcc 重编，增量构建产物即更新。
set(_qml_abs "")
foreach(_f ${PET_QML})
    list(APPEND _qml_abs "${CMAKE_CURRENT_SOURCE_DIR}/${_f}")
endforeach()
set_source_files_properties(ui/qml/qml.qrc PROPERTIES
    OBJECT_DEPENDS "${_qml_abs}")

# 非 QML 的 UI 资产（图标字体）。单独一份 qrc：语义上不属于"QML 源文件清单"，
# 混进 qml.qrc 会让"哪些是视图代码、哪些是二进制资产"分不清。
qt5_add_resources(ASSETS_QRC_SOURCES "ui/assets/assets.qrc")
target_sources(DeskMate PRIVATE ${ASSETS_QRC_SOURCES})
# D-112：translate.json 是界面文案的唯一事实源，改了它必须重跑 rcc——
# assets.qrc 若不声明对条目的显式依赖，增量构建会复用旧 assets_qrc.cpp，
# 导致改了文案表但二进制里还是旧值（与 qml.qrc 同款问题，照抄 OBJECT_DEPENDS 修法）。
set_property(SOURCE ui/assets/assets.qrc APPEND PROPERTY OBJECT_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/ui/assets/translate.json")

# ============ 模拟进度工具 ============
add_executable(mock-progress tools/test/mock-progress.cpp)
target_link_libraries(mock-progress PRIVATE Qt5::Core)

# ============ 独立自测 exe（D-120 / T-1003）============
# selftest 移出产品 DeskMate.exe：测试代码物理隔离到 deskmate-selftest.exe。
# 链接同套静态库 + 共享 Bootstrap/Diagnostics/selftest 实现，断言对象是真实组合根，
# E1~E71 进程内断言能力与 CLI 契约（--log/--only，日志行 E<n>+PASS，退出码）不变。
add_executable(deskmate-selftest ${DESKMATE_SELFTEST_SOURCES} ${DESKMATE_SELFTEST_HEADERS})
target_link_libraries(deskmate-selftest PRIVATE
    dm_features dm_integration dm_core dm_platform dm_interfaces
    Qt5::Core Qt5::Gui Qt5::Quick Qt5::QuickControls2 Qt5::Qml Qt5::Sql Qt5::Network Qt5::Concurrent
)
target_include_directories(deskmate-selftest PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/core
    ${CMAKE_CURRENT_SOURCE_DIR}/platform
    ${CMAKE_CURRENT_SOURCE_DIR}/interfaces
    ${CMAKE_CURRENT_SOURCE_DIR}/integration
)
# QML 资源（setupUi 建真实主窗，断言走真实 QML 路径，与产品同源）
qt5_add_resources(SELFTEST_QRC_SOURCES "ui/qml/qml.qrc")
target_sources(deskmate-selftest PRIVATE ${SELFTEST_QRC_SOURCES})
qt5_add_resources(SELFTEST_ASSETS_QRC_SOURCES "ui/assets/assets.qrc")
target_sources(deskmate-selftest PRIVATE ${SELFTEST_ASSETS_QRC_SOURCES})
if(WIN32)
    target_link_libraries(deskmate-selftest PRIVATE shell32 advapi32 comdlg32 dbghelp ole32)
    target_compile_definitions(deskmate-selftest PRIVATE
        WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00)
    # GUI 子系统（与产品一致）：日志经 --log 落盘，无控制台
    set_target_properties(deskmate-selftest PROPERTIES WIN32_EXECUTABLE TRUE)
    # 内嵌品牌图标（与产品同源 app.rc）：E4/E24 断言查 exe 内嵌图标可加载与托盘尺寸，
    # 独立 exe 必须带同一图标资源，否则这两条断言失败（T-1003 实测）。
    target_sources(deskmate-selftest PRIVATE ui/assets/app.rc)
endif()
# T-1023（D-133）：构建输出分层——产品运行目录 bin\ 只放 DeskMate.exe + Qt 运行库/插件，
# 测试/工具 exe 一律进 bin\tools\（与 unit-tests/todo-intent-test 同处）。安装包暂存直接
# 取 bin\ 不含测试程序；selftest.ps1 启动时把 bin\ 加入子进程 PATH 以找到 Qt 运行库/插件。
set_target_properties(deskmate-selftest PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/tools
)

# T-276：待办解析层的独立验证程序。
# 解析是纯函数，缺陷形态是"某句话抽错槽"——写进 --selftest 只能看到整体
# PASS/FAIL，抽错时要翻日志猜是哪条。独立 exe 逐条打印抽到的 title/dueAt，
# 一眼看出错在哪句。关键用例另固化进 --selftest 做回归。
add_executable(todo-intent-test
    tools/test/todo_intent_test.cpp
    integration/TodoIntent.cpp
    integration/TodoIntentParser.cpp
    integration/TodoIntent.h
    integration/TodoIntentParser.h
)
target_link_libraries(todo-intent-test PRIVATE Qt5::Core)

# T-1007：版本号单一事实源 = project(VERSION)，经编译定义注入，禁止手写副本
target_compile_definitions(DeskMate PRIVATE DESKMATE_VERSION="${PROJECT_VERSION}")
target_compile_definitions(deskmate-selftest PRIVATE DESKMATE_VERSION="${PROJECT_VERSION}")

# Windows 特有设置
if(WIN32)
    target_compile_definitions(DeskMate PRIVATE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        _WIN32_WINNT=0x0A00
    )
    target_compile_definitions(mock-progress PRIVATE NOMINMAX)
endif()

# 输出目录
set_target_properties(DeskMate PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
)
# T-1023（D-133）：mock-progress 也收进 bin\tools（原本已是 bin/tools，保留原位并注明分层约定）。
set_target_properties(mock-progress PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/tools
)
set_target_properties(todo-intent-test PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/tools
)

# T-938（架构 P1-4）：单元测试（QTest 随 Qt 自带，零新增依赖）。
# 纯逻辑无头可跑，不依赖 GUI/单实例——CI 与日常快速反馈的第一级。
add_executable(unit-tests
    tools/test/unit_tests.cpp
    features/conversation/ConversationMessageModel.cpp
    features/conversation/ConversationMessageModel.h
    core/SettingsStore.cpp
    core/SettingsStore.h
    core/SiteTemplateDoc.cpp
    core/SiteTemplateDoc.h
    core/IntentResolver.cpp
    core/IntentResolver.h
    core/CapabilityBus.cpp
    core/CapabilityBus.h
    integration/TodoIntent.cpp
    integration/TodoIntentParser.cpp
    integration/TodoIntent.h
    integration/TodoIntentParser.h
    features/rules/RuleMatch.cpp
    features/rules/RuleMatch.h
    integration/FeishuDateRange.cpp
    integration/LlmErrorText.cpp
    integration/FeishuErrorText.cpp
    integration/FeishuDateRange.h
    integration/LlmErrorText.h
    integration/FeishuErrorText.h
    integration/FeishuCapabilities.cpp
    integration/FeishuCapabilities.h
    integration/DocumentText.cpp
    integration/DocumentText.h
    integration/FeishuDocSearch.cpp
    integration/FeishuDocSearch.h
    integration/LlmErrorText.cpp
    integration/LlmErrorText.h
    integration/FeishuErrorText.cpp
    integration/FeishuErrorText.h
    integration/MarkdownRender.cpp
    integration/MarkdownRender.h
    integration/SiteSearchFormat.cpp
    integration/SiteSearchFormat.h
    integration/ConversationFormat.cpp
    integration/ConversationFormat.h
    integration/ContextBudget.cpp
    integration/ContextBudget.h
    features/conversation/ToolLoopController.cpp
    features/conversation/ToolLoopController.h
    platform/DataPaths.cpp
    platform/DataPaths.h
    interfaces/TextCatalog.cpp
    interfaces/TextBridge.cpp
    interfaces/TextBridge.h
    interfaces/TextCatalog.h
)
target_link_libraries(unit-tests PRIVATE Qt5::Core Qt5::Test)
target_include_directories(unit-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
set_target_properties(unit-tests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/tools
    AUTOMOC ON
)

# 复制 design-tokens.json 到运行目录
file(COPY ui/assets/design-tokens.json DESTINATION ${CMAKE_BINARY_DIR}/bin)
