#ifndef BOOTSTRAP_H
#define BOOTSTRAP_H

#include "core/AppCore.h"
#include "integration/Scheduler.h"
#include "integration/WindowsCredentialStore.h"
#include "integration/OpenAiLlmClient.h"
#include "integration/HttpClient.h"
#include "platform/NativeFolderDialog.h"   // D-105：选目录对话框
#include "interfaces/TextBridge.h"         // D-112：界面文案 key 化（tr 上下文）

class QQmlApplicationEngine;
class QWindow;

namespace DeskMate {

class AppShell;

// 装配引导（T-947 从 main.cpp 拆出）：组合根注入 + QML 上下文 + 窗口接线。
// main.cpp 只保留：诊断初始化 → AppBootstrap 装配 → 事件循环。
//
// 成员声明顺序 = 构造顺序；析构为逆序（铁律 12）：
// scheduler/credentialStore/llmClient/httpClient 先于 core 构造 →
// 晚于 core 析构，扩展 shutdown() 解除引用后它们才被销毁，不留悬挂回调。
class AppBootstrap
{
public:
    AppBootstrap();
    ~AppBootstrap();

    // 注入并初始化组合根。false = 已有实例在运行（本实例应退出）。
    bool initialize();

    // QML 上下文注入 + 主窗加载 + 外壳接线 + 待办适配 + 退出信号。
    // 返回主窗 QWindow；加载失败返回 nullptr。
    QWindow *setupUi(QQmlApplicationEngine &engine, bool selfTest);

    AppCore &core() { return m_core; }
    AppShell *shell() const { return m_shell; }

private:
    Scheduler m_scheduler;
    WindowsCredentialStore m_credentialStore;
    OpenAiLlmClient m_llmClient;
    HttpClient m_httpClient;
    NativeFolderDialog m_folderDialog;   // D-105：选目录（QML systemDialog 上下文）
    TextBridge m_textBridge;             // D-112：界面文案表（QML tr / C++ TextBridge::t）
    AppCore m_core;
    AppShell *m_shell = nullptr;
};

} // namespace DeskMate

#endif // BOOTSTRAP_H
