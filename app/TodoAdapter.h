#ifndef TODOADAPTER_H
#define TODOADAPTER_H

namespace DeskMate {

class AppCore;
class AppShell;

// 待办展示适配（T-947 从 main.cpp 拆出，架构 P1-1 收尾）。
//
// 职责：把能力层（TodoExtension）的命令语义接口适配成待办页要的列表形状——
// ISO 时间转人话（今天/明天/后天/已逾期）、overdue 布尔、自然语言解析回调。
//
// 为什么放 app/ 而不是 core/AppShell：parseFn 依赖 features/todo/TodoIntent，
// core 层不允许依赖 features（check-deps 物理拦截）。app 层是组合根表面，
// 允许见到具体扩展——适配逻辑放这里，core 的 AppShell 仍只持 std::function。
void attachTodoAdapter(AppCore &core, AppShell *shell);

} // namespace DeskMate

#endif // TODOADAPTER_H
