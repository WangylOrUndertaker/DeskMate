cmake_minimum_required(VERSION 3.21)

project(lingchong VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

# Qt5 配置：允许通过 CMAKE_PREFIX_PATH 指定 Qt 位置
find_package(Qt5 5.15 REQUIRED COMPONENTS Core Gui Quick QuickControls2 Quick3D Qml Sql Network)

set(CMAKE_INCLUDE_CURRENT_DIR ON)

# ============ 主程序：灵宠 ============
set(PET_SOURCES
    main.cpp
    core/PetApplication.cpp
    core/PetWindow.cpp
    core/PetEngine.cpp
    core/EmotionStateMachine.cpp
    core/SettingsStore.cpp
    core/AutoStart.cpp
    core/SingleInstanceGuard.cpp
    core/SystemIntegrationWin.cpp
    core/FullscreenDetector.cpp
    core/CapabilityBus.cpp
    core/ExtensionManager.cpp
    features/pet/PetModel.cpp
    features/pet/PetAnimationController.cpp
    features/workbuddy/WorkBuddyLinkExtension.cpp
    features/workbuddy/ProgressFileReader.cpp
    features/workbuddy/DatabaseSnapshotReader.cpp
    features/workbuddy/IpcClient.cpp
)

set(PET_HEADERS
    core/PetApplication.h
    core/PetWindow.h
    core/PetEngine.h
    core/EmotionStateMachine.h
    core/SettingsStore.h
    core/AutoStart.h
    core/SingleInstanceGuard.h
    core/SystemIntegrationWin.h
    core/FullscreenDetector.h
    core/CapabilityBus.h
    core/ExtensionManager.h
    interfaces/IFeature.h
    interfaces/ITaskSource.h
    features/pet/PetModel.h
    features/pet/PetAnimationController.h
    features/workbuddy/WorkBuddyLinkExtension.h
    features/workbuddy/ProgressFileReader.h
    features/workbuddy/DatabaseSnapshotReader.h
    features/workbuddy/IpcClient.h
)

add_executable(lingchong ${PET_SOURCES} ${PET_HEADERS})

target_link_libraries(lingchong PRIVATE
    Qt5::Core Qt5::Gui Qt5::Quick Qt5::QuickControls2 Qt5::Quick3D Qt5::Qml Qt5::Sql Qt5::Network
)

# Windows 系统库：Shell_NotifyIcon（系统通知）+ 注册表（开机自启）
if(WIN32)
    target_link_libraries(lingchong PRIVATE shell32 advapi32)
endif()

target_include_directories(lingchong PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/core
    ${CMAKE_CURRENT_SOURCE_DIR}/interfaces
)

# QML 资源
set(PET_QML
    qml/Main.qml
    qml/PetView.qml
    qml/ProgressBubble.qml
    qml/PetMenu.qml
    qml/SettingsPanel.qml
    qml/OnboardingBubble.qml
    qml/ThemeTokens.qml
    qml/qmldir
)

qt5_add_resources(PET_QRC_SOURCES "qml/qml.qrc")
target_sources(lingchong PRIVATE ${PET_QRC_SOURCES})

# ============ 模拟进度工具 ============
add_executable(mock-progress tools/mock-progress.cpp)
target_link_libraries(mock-progress PRIVATE Qt5::Core)

# Windows 特有设置
if(WIN32)
    target_compile_definitions(lingchong PRIVATE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        _WIN32_WINNT=0x0A00
    )
    target_compile_definitions(mock-progress PRIVATE NOMINMAX)
endif()

# 输出目录
set_target_properties(lingchong PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
)
set_target_properties(mock-progress PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/tools
)

# 复制 design-tokens.json 到运行目录
file(COPY assets/design-tokens.json DESTINATION ${CMAKE_BINARY_DIR}/bin)
