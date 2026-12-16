// 进程内行为自检（--selftest）：E1~E27 断言。
// T-937 从 app/main.cpp 拆出（架构 P1-1）：main.cpp 收敛为纯装配，
// 自检断言独立编译单元——改断言不再震动装配代码，多 AI 并行不撞车。
//
// 断言契约（selftest.ps1 / check-doc-sync.py 依赖，改动须同步）：
//   · 编号必须进输出行（E<n>），行尾必须带 "PASS" 字样（机器判据，不是 ✅ 图标）
//   · 编号连续 E1~E27，少一条即「中途断了」，与 FAIL 同样不通过
//   · 退出码 0=全 PASS，非 0=缺陷
#include "selftest.h"

#include <QGuiApplication>
#include <QTimer>
#include <QJsonObject>
#include <QJsonValue>
#include <QDateTime>
#include <QDebug>
#include <QWindow>
#include <windows.h>

#include "core/AppCore.h"
#include "core/AppShell.h"
#include "core/CapabilityBus.h"
#include "core/SettingsStore.h"
#include "Diagnostics.h"

namespace DeskMate {

// ---- 自检模式（--selftest）：进程内行为断言 ----
    // T-288 步骤 3：这里现在是**唯一**一套自测。原来的 E1~E28 全部建立在
    // 「根窗口是宠物窗、petEngine 附着其上」这个前提上，宠物删掉后
    // 它们一条都不成立。按用户拍板的方案 A 重写：
    //
    //   「外壳断言扩到覆盖原有业务能力（窗口置顶/隐藏、托盘往返、
    //     提醒往返、待办往返、页面切换、截图核验），总数可能从 28 降到 20 左右」
    //
    // 编号仍是 E<n> 且连续到 E27——tools/dev/selftest.ps1 与 check-doc-sync.py
    // 按 `E<n>\b` 从日志里抓编号（铁律 17）。门禁不能变，所以要改的是
    // 断言本身，不是它读日志的方式。
    //
    // 为什么敢从 28 降到 20：原来那 28 条里有 11 条只对宠物有意义
    //（情绪叠加态、帧动画、拖拽、点击穿透、皮肤、尺寸、气泡窗几何）。
    // 覆盖它们的是"宠物没了"这个事实本身，再断言只是给已删除的东西写墓碑。
    // 真正要守住的是**用户每天会用到的动作**，那些一条没少。

void runSelfTest(QGuiApplication &app, AppShell *shell, AppCore &core)
{
    QTimer::singleShot(1200, &app, [shell, &app, &core]() {
    int pass = 0, fail = 0;
    // ⚠ 编号必须进输出行。selftest.ps1 用 `E$e\b` 抓行判 PASS；
    //    只写名字不写编号时，门禁会认为"E1 未 PASS"而整体失败，
    //    而那其实是"编号不存在"。两种失败长得一样，必须避免。
    //
    // ⚠⚠ 行尾必须带 "PASS" 字样。门禁的判据是这一行里 `-match 'PASS'`，
    //    不是看 ✅ 图标——图标是人看的，PASS 是机器看的。
    //    第一版只写了 "✅ E1 主窗默认可见"，20 条全绿、退出码 0，
    //    门禁却报「E1~E20 未 PASS」，因为那行里没有 PASS 这两个字母。
    //    这类失败最费时间：产品是对的，报告说全错。
    auto check = [&](int no, bool cond, const char *name) {
        const QString tag = QStringLiteral("E%1").arg(no);
        if (cond) {
            ++pass;
            qInfo().noquote() << "  ✅" << tag << name << "PASS";
        } else {
            ++fail;
            qWarning().noquote() << "  ❌" << tag << name << "FAILED";
        }
    };

    qInfo().noquote() << "[DeskMate][selftest] 主窗行为断言（E1~E27）：";

    // ---- 窗口与托盘（E1~E5）----------------------------------
    check(1, shell->isWindowVisible(), "主窗默认可见");
    check(2, shell->isTrayCreated(), "托盘图标已创建");
    // 托盘提示是用户唯一能在图形界面里看到产品名的地方。
    // isTrayCreated() 只证明 NIM_ADD 成功，提示文本可以是旧品牌名、
    // 空串或乱码都不影响它返回 true——所以必须单独断言。
    check(3, shell->trayTip() == QStringLiteral("DeskMate"),
          "托盘提示=DeskMate");
    // 内嵌图标能否加载：hIcon 失败会退回系统默认图标，
    // 表现为"托盘里是个空白方块"。这条在 T-287 首次运行时真的红过，
    // 暴露了托盘一直用系统默认图标的既有 bug。
    // ⚠ 用名称 L"IDI_APPICON"（app.rc 里没 #define，被编成字符串名），
    // 不是 MAKEINTRESOURCEW(1)：后者查 RT_GROUP_ICON 永远失败。
    check(4, static_cast<HICON>(LoadImageW(GetModuleHandle(nullptr),
                                          L"IDI_APPICON", IMAGE_ICON,
                                          0, 0, LR_DEFAULTSIZE | LR_SHARED))
                != nullptr,
          "exe 内嵌品牌图标可加载");

    // ---- 窗口图标 / 任务栏可见（T-917）-----------------------------
    // E4 只查"exe 里有没有图标资源"，**不查窗口有没有用它**。
    // 两件事完全不同：不设 QWindow::setIcon 时 E4 照样 PASS，
    // 而任务栏显示的是通用默认图标。
    QWindow *mw = shell->window();
    HWND mainHwnd = mw ? reinterpret_cast<HWND>(mw->winId()) : nullptr;
    check(21, mainHwnd
                  && SendMessageW(mainHwnd, WM_GETICON, ICON_BIG, 0) != 0,
          "窗口大图标已设置（标题栏/任务栏）");
    check(22, mainHwnd
                  && SendMessageW(mainHwnd, WM_GETICON, ICON_SMALL, 0) != 0,
          "窗口小图标已设置（Alt+Tab）");
    // 任务栏可见的判据是**没有** WS_EX_TOOLWINDOW：
    // Tool 窗口是"辅助浮窗"，Windows 不给它任务栏按钮。
    // 宠物形态用 Qt::Tool 是对的（那时是贴桌面小窗），
    // 换成常驻主窗后必须去掉，否则用户切走就找不回来。
    check(23, mainHwnd
                  && (GetWindowLongW(mainHwnd, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) == 0,
          "任务栏可见（无 WS_EX_TOOLWINDOW）");
    // 托盘图标尺寸（T-917）。这条挡的是"图标在、但尺寸错"——
    // LR_DEFAULTSIZE 会取 32×32（窗口图标度量），而托盘要的是
    // SM_CXSMICON（16/20/24）。传 32 进去 Explorer 会缩到 16，
    // **缩放必然发虚**，而 E2「托盘图标已创建」照样 PASS。
    // 判据写成"等于系统小图标度量"，与机器 DPI 无关，换屏也成立。
    check(24, shell->trayIconWidth() == GetSystemMetrics(SM_CXSMICON),
          "托盘图标尺寸=系统小图标度量（不发虚）");
    // 托盘显隐往返：关窗=收进托盘、再点回来。这是"常驻主窗"形态的
    // 核心交互（用户决策：关窗不退出，托盘常驻）。
    shell->hideToTray();
    const bool hidden = !shell->isWindowVisible();
    shell->showWindow();
    const bool shownBack = shell->isWindowVisible();
    check(5, hidden && shownBack, "托盘往返：收进托盘→再唤回");

    // ---- 页面切换（E6~E9）------------------------------------
    check(6, shell->pages().size() == 4, "导航 4 页");
    check(7, shell->currentPage() == QStringLiteral("chat"), "默认页=对话");
    shell->setCurrentPage(QStringLiteral("todo"));
    check(8, shell->currentPage() == QStringLiteral("todo"), "切页生效");
    // 非法页名必须**被拒绝**而不是静默置成空串：静默接受会让
    // currentPage 变成不存在的值，QML 的 Loader 拿到空 source、
    // 内容区一片空白，而 status 里看着"有 page 字段"。
    shell->setCurrentPage(QStringLiteral("__no_such_page__"));
    check(9, shell->currentPage() == QStringLiteral("todo"),
          "非法页名被拒绝（沿用原页）");

    // ---- 待办往返（E10~E14）----------------------------------
    const QString id = shell->addTodo(QStringLiteral("__selftest__"),
                                      QDateTime::currentDateTime().addSecs(3600));
    check(10, !id.isEmpty(), "新增待办返回 id");
    auto hasTodo = [shell](const QString &tid) {
        for (const QVariant &v : shell->todos())
            if (v.toMap().value(QStringLiteral("id")).toString() == tid)
                return true;
        return false;
    };
    check(11, hasTodo(id), "新增后出现在列表");
    check(12, shell->completeTodo(id), "完成待办");
    check(13, !hasTodo(id), "完成后从列表移除");
    // 删除是**另一条命令**，只验 complete 的话"删除按钮没接上"
    // 会一直漏着（两个按钮长得一样，用户分不出哪个坏了）。
    const QString id2 = shell->addTodo(QStringLiteral("__selftest_del__"),
                                       QDateTime::currentDateTime().addSecs(3600));
    check(14, !id2.isEmpty() && shell->removeTodo(id2) && !hasTodo(id2),
          "删除待办从列表移除");

    // ---- 提醒与通知（E15~E17）--------------------------------
    // 提醒是**业务不是宠物**：到点了必须弹，不管宿主长什么样。
    // 这条链路是删宠物时最容易断的——没人订阅 bus 的 reminderPosted 时，
    // 待办照常存盘、命令照常回 ok，但气泡永远不弹（数据全对、界面全空）。
    //
    // ⚠ T-926 重写 E15；T-934 改走**总线真实链路**。
    //   历史版本是常量断言（从不调用 notify()，标志初值 false 恒真）。
    //   T-926 改为直接调 shell->notify() 验两态；T-934 接通通知链路后
    //   改为经 CapabilityBus::notify() 发信号 → 外壳订阅 → 抑制规则，
    //   验的是产品真实路径（订阅断了这条就红），不是直调副本。
    bool e15Ok = false;
    if (DeskMate::SettingsStore *st = core.settings()) {
        const bool saved = st->taskNotification();
        // ① 关掉 → 必须被抑制
        st->setTaskNotification(false);
        core.bus()->notify(QStringLiteral("selftest"),
                             QStringLiteral("selftest"), QStringLiteral("should be suppressed"));
        const bool offSuppressed = shell->lastNotificationSuppressed();
        // ② 打开 → 不得被抑制
        st->setTaskNotification(true);
        core.bus()->notify(QStringLiteral("selftest"),
                             QStringLiteral("selftest"), QStringLiteral("should pass"));
        const bool onSuppressed = shell->lastNotificationSuppressed();
        // ③ 还原用户原值，自测不能改用户的设置
        st->setTaskNotification(saved);
        e15Ok = offSuppressed && !onSuppressed;
    }
    check(15, e15Ok, "任务通知开关：关掉被抑制、打开放行（两态都验，走总线）");
    // dismissReminder 必须能在"当前没有提醒"时安全调用。
    // QML 的气泡按钮直接连它，用户连点两下就会走到这个状态。
    shell->dismissReminder();
    check(16, !shell->reminderVisible(), "无提醒时收起是空操作");
    // statusJson 是命令通道与所有脚本的共同事实来源。
    // 这里断言它是**合法 JSON 且含 shell 段**——外壳没接上时
    // 会缺整段，而缺段在 JSON 里不报错，只是少了几个键。
    const QJsonObject st = shell->statusJson();
    check(17, st.contains(QStringLiteral("shell"))
                  && st.value(QStringLiteral("shell")).toObject()
                         .value(QStringLiteral("trayTip")).toString()
                     == QStringLiteral("DeskMate"),
          "statusJson 报告外壳状态");

    // ---- 提醒往返的真链路（E18~E20）--------------------------
    // 加一条**立即到点**的待办 → 调度器触发 → bus 发信号 →
    // 外壳记下 → reminderVisible 变 true → 完成后隐藏。
    // 这是唯一需要跨事件循环的断言：addTodo 里"已过期即立即到期"
    // 走的是直接调用，但仍要等一次事件循环把通知投递出去。
    const QString rid = shell->addTodo(
        QStringLiteral("__selftest_reminder__"),
        QDateTime::currentDateTime().addMSecs(-1000));
    check(18, !rid.isEmpty() && shell->reminderVisible(),
          "到点待办弹出提醒");
    // 提醒里带的 id 必须是这一条：拿错 id 的话按「完成」
    // 会把**别的**待办标记完成，而气泡内容看着完全正常。
    check(19, shell->reminderId() == rid, "提醒指向正确的待办");
    // 完成后：气泡收起，且待办真的不在列表里（不是只收了气泡）。
    shell->completeReminder();
    check(20, !shell->reminderVisible() && !hasTodo(rid),
          "完成后收起气泡且待办已完成");

    // ---- 任务完成通知的真链路（E25，T-934）--------------------
    // 判据：完成一条待办 → 总线 notificationPosted → 外壳放行 →
    // lastNotificationTitle 等于该待办标题。只验 suppressed 标志
    // 验不到「触发点接没接上」——那正是 T-288~T-933 的半成品状态。
    // 开关临时打开（自测不改用户设置，验完还原）。
    bool e25Ok = false;
    if (DeskMate::SettingsStore *st = core.settings()) {
        const bool saved = st->taskNotification();
        st->setTaskNotification(true);
        const QString nid = shell->addTodo(QStringLiteral("__selftest_notify__"),
                                           QDateTime::currentDateTime().addSecs(3600));
        shell->completeTodo(nid);
        e25Ok = !nid.isEmpty()
                && shell->lastNotificationTitle() == QStringLiteral("__selftest_notify__")
                && !shell->lastNotificationSuppressed();
        st->setTaskNotification(saved);
    }
    check(25, e25Ok, "完成待办触发任务完成通知（总线真链路）");

    // ---- 可观测性基建（E26，T-948）----
    // 判据：崩溃处理器已安装 + 默认日志目录就绪 + 当前会话日志路径非空。
    // 守的是「双击运行也有日志、崩溃能取证」——原来日志仅 --log 参数下生效，
    // 用户端故障完全不可追溯（架构 P2-3）。minidump 真落盘由 crash_probe.py 验。
    const bool e26Ok = crashHandlerInstalled() && defaultLogDirReady()
                       && !currentLogPath().isEmpty();
    check(26, e26Ok, "可观测性基建：崩溃处理器已装+默认日志通道就绪");

    // ---- 任务查询真链路（E27，T-946）----
    // 判据：「我有什么任务」经任务查询桥 handled=true 且回复含任务列表语义；
    // 无关话（「今天天气不错」）handled=false（不误拦，交模型）。
    // 走 handleCommandForTest → 对话里同一份 m_taskQueryBridge（真实链路）。
    bool e27Ok = false;
    {
        const QJsonObject hit = core.handleCommandForTest(
            QStringLiteral("tasks-say"), QStringLiteral("我有什么任务"));
        const QJsonObject miss = core.handleCommandForTest(
            QStringLiteral("tasks-say"), QStringLiteral("今天天气不错"));
        e27Ok = hit.value(QStringLiteral("ok")).toBool()
                && hit.value(QStringLiteral("handled")).toBool()
                && !hit.value(QStringLiteral("reply")).toString().isEmpty()
                && miss.value(QStringLiteral("ok")).toBool()
                && !miss.value(QStringLiteral("handled")).toBool();
    }
    check(27, e27Ok, "任务查询真链路：我有什么任务→程序列任务，无关话不误拦");

    qInfo().noquote() << QStringLiteral("[DeskMate][selftest] 结果：%1 PASS / %2 FAIL")
                             .arg(pass).arg(fail);
    app.exit(fail == 0 ? 0 : 1);
    });
}

} // namespace DeskMate
