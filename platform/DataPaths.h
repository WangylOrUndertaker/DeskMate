#ifndef DATAPATHS_H
#define DATAPATHS_H

#include <QString>

#include <atomic>
#include <condition_variable>
#include <mutex>

namespace DeskMate {

// 存储根唯一事实源（D-111 / T-994，用户铁律）。
//
// 用户原话：「我们程序所需的内容一定要在我们项目路径下……如果是运行生成的
// 内容或者配置，需要在我们软件配置的保存路径下。这是铁律。」
//
// 背景：旧实现把设置/对话/待办/学习表/连接状态/日志全写在 ~/.workbuddy/ 下
//（宠物改名遗留），与 WorkBuddy 自身目录重名碰撞，且文件名仍是 pet3d/pet- 旧名。
//
// 新口径（三层）：
//   ① 程序自身资源（代码/QML/图标）→ 项目路径（编译进 exe/qrc，本就不落用户目录）；
//   ② 运行时生成的内容与配置 → **用户在设置页配的保存根目录**（默认 %LOCALAPPDATA%/DeskMate）；
//   ③ 凭据（密钥/token）→ Windows 凭据管理器（R7/D-108 既有，操作系统加密，非普通文件）。
//
// 「鸡生蛋」问题：保存根本身存在设置里，而设置文件又要落在保存根下。
// 解法：一个**固定位置的引导文件** %LOCALAPPDATA%/DeskMate/data-root.json 只记
// 「保存根在哪」，其余全部运行时文件跟着保存根走。引导文件是唯一的固定锚点。
//
// 本类是纯静态工具（无 QObject），platform 层，供 core/features/app 各层取路径。
// 所有产品代码取运行时路径**必须经本类**，不得自行拼 homePath()/.workbuddy（门禁 B14）。
class DataPaths
{
public:
    // 固定引导目录：%LOCALAPPDATA%/DeskMate（环境变量缺失回落 home/AppData/Local）。
    // 这是唯一不随用户配置变化的锚点，只放引导文件。
    static QString bootstrapDir();

    // 用户配置的保存根（运行时文件/配置的落盘根）。
    // 读引导文件 data-root.json 的 saveRoot；未配/空/损坏 → 默认 bootstrapDir()。
    // 设置页「保存路径」改的就是它（经 setSaveRoot 写引导文件）。
    static QString saveRoot();

    // 写保存根（设置页改保存路径时调）。空串=恢复默认（删引导键，回落 bootstrapDir）。
    // 只写引导文件，不搬数据（搬数据由 relocate 负责）。
    static void setSaveRoot(const QString &dir);

    // 保存根变更迁移（D-111 用户确认「改了保存路径，目录下内容要迁到新目录，
    // 新增内容也存新目录」+「迁移完成旧路径内容删掉」）：把旧根的全部运行时
    // 内容（六文件+logs/crash/images/cache/conversations）搬到新根，**复制成功后删除旧文件**。
    // 目标已存在（新数据）不覆盖、旧文件保留（避免丢新数据）。
    // 返回搬动的文件数。须在 setSaveRoot 写引导文件**之前**调（此时 saveRoot()
    // 仍指旧根）。旧根==新根时直接返回 0。
    static int relocate(const QString &newRoot);

    // 运行时文件路径（全部在 saveRoot() 下，文件名去宠物旧名）：
    static QString settingsFile();      // settings.json（原 pet3d-state.json）
    static QString conversationFile();  // conversation.json（原 pet-conversation.json）
    static QString todosFile();         // todos.json（原 pet-todos.json）
    static QString intentLearnFile();   // intent-learn.json（原 deskmate-intent-learn.json）
    static QString connStateFile();     // conn-state.json（原 pet-conn-state.json）
    static QString feishuSessionFile(); // feishu-session.json（同名，位置改）
    static QString logsDir();           // logs/
    static QString crashDir();          // crash/
    static QString imagesDir();         // images/（贴图/回复图临时文件，原系统 temp）
    static QString cacheDir();          // cache/（QML 编译缓存等运行时缓存，原 Qt 默认系统缓存目录）
    // 多会话存储（D-118 / T-914）：conversations/ 目录下 index.json 只存会话元数据，
    // sessions/<id>.json 存单个会话的消息（只加载当前激活会话，其余按需读后释放）。
    static QString conversationsDir();       // conversations/
    static QString conversationsIndexFile(); // conversations/index.json
    static QString conversationSessionsDir();// conversations/sessions/

    // 规则目录默认值：saveRoot() 的**同级** DeskMateRule（用户可在设置页单独改）。
    // 与保存根分开（规则是用户放入的业务文件，不是程序运行时生成），但默认同地盘。
    static QString defaultRuleDir();

    // D-137（T-1032）：用户文件目录固定为 saveRoot() 下「用户文件」子目录（唯一事实源，不可配置）。
    // 与程序运行时数据（会话/设置/日志）分开；write_file 纯文件名落此目录并按类别分子文件夹；
    // list_dir 省略 path 时列此目录。设置页不提供配置项。
    static QString defaultUserFilesDir();

    // 一次性迁移（D-111 用户拍板「一次性自动迁移」+「迁移完成旧路径内容删掉」）：
    // 把 ~/.workbuddy/ 下的旧运行时文件搬到 saveRoot() 新名，**复制成功后删除旧文件**
    //（不留底）。幂等：已迁移过则跳过。返回迁移的文件数（0=无旧数据或已迁移）。
    static int migrateLegacy();

    // D-111：迁移放后台线程（用户「不要卡界面」）。migrateLegacyAsync 把
    // migrateLegacy 丢到 std::thread 跑（detached，进程退出兜底）；
    // waitMigration 供 SettingsStore::load 读设置前等迁移完成（通常亚毫秒）。
    static void migrateLegacyAsync();
    static void waitMigration();
    // 最近一次 migrateLegacy 搬动的文件数（供启动迁移完成通知）。
    static int lastMigrationMoved();

    // 测试模式（--selftest 专用）：bootstrapDir 改指临时目录，自测的
    // setSaveRoot/relocate/migrateLegacy 全部与用户真实引导文件隔离——
    // 修「自测中途被杀→真实引导留空→用户下次启动回落默认C盘」。
    // 须在 AppCore::initialize 之前调（main.cpp selfTest 分支）。
    static void setTestMode(const QString &testBootstrapDir);

    // 自测隔离入口（--selftest 专用）：在系统 temp 下建按进程号区分的隔离
    // 引导目录并进入测试模式。QDir::tempPath() 只出现在本文件（B14 整文件
    // 豁免），app/main.cpp 不直接摸系统 temp（D-112 随 T-995 修 B14）。
    static void enableSelfTestIsolation();

    // 旧目录（仅迁移用，产品代码不得再往这里写）：~/.workbuddy
    static QString legacyDir();
};

} // namespace DeskMate

#endif // DATAPATHS_H