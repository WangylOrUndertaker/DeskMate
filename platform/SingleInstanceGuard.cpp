#include "SingleInstanceGuard.h"

#include <QLocalSocket>
#ifdef Q_OS_WIN
#include <windows.h>
#include <aclapi.h>
#include <sddl.h>
#endif

namespace DeskMate {

// T-1011：把已监听管道的 DACL 收紧为「仅当前用户」，堵本机其它进程/低权限进程
// 连接命令通道改写配置/窃密钥的路径。Qt 默认管道 DACL 较宽，这里显式重建。
static void restrictPipeToCurrentUser(QLocalServer &server)
{
#ifdef Q_OS_WIN
    const HANDLE h = reinterpret_cast<HANDLE>(server.socketDescriptor());
    if (h == INVALID_HANDLE_VALUE)
        return;
    HANDLE tok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok))
        return;
    DWORD len = 0;
    GetTokenInformation(tok, TokenUser, nullptr, 0, &len);
    if (len) {
        QByteArray buf(int(len), Qt::Uninitialized);
        if (GetTokenInformation(tok, TokenUser, buf.data(), len, &len)) {
            const auto *tu = reinterpret_cast<const TOKEN_USER *>(buf.constData());
            PACL dacl = nullptr;
            EXPLICIT_ACCESSW ea{};
            ea.grfAccessPermissions = GENERIC_ALL;
            ea.grfAccessMode = SET_ACCESS;
            ea.grfInheritance = NO_INHERITANCE;
            ea.Trustee.TrusteeForm = TRUSTEE_IS_SID;
            ea.Trustee.TrusteeType = TRUSTEE_IS_USER;
            ea.Trustee.ptstrName = static_cast<LPWSTR>(tu->User.Sid);
            if (SetEntriesInAclW(1, &ea, nullptr, &dacl) == ERROR_SUCCESS) {
                SetSecurityInfo(h, SE_KERNEL_OBJECT,
                                DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                                nullptr, nullptr, dacl, nullptr);
                LocalFree(dacl);
            }
        }
    }
    CloseHandle(tok);
#else
    Q_UNUSED(server);
#endif
}

// 单实例管道名（与产品名一致）。
//
// T-294：T-287 改名时这里曾保留旧名 "SpiritPet-pet3d" 作为第二个探测目标，
// 用于覆盖"开着旧版装新版"的升级场景。按用户指示删除（没有老用户）。
// 现行只有下面这一个名字，tryLock() 只探测它。
static constexpr const char *kServerName = "DeskMate-app";

SingleInstanceGuard::SingleInstanceGuard(QObject *parent)
    : QObject(parent)
{
    connect(&m_server, &QLocalServer::newConnection,
            this, &SingleInstanceGuard::onNewConnection);
}

QString SingleInstanceGuard::serverNameStatic()
{
    return QString::fromLatin1(kServerName);
}

QString SingleInstanceGuard::serverName() const
{
    return serverNameStatic();
}

bool SingleInstanceGuard::tryLock()
{
    // ⚠ 这里绝对不能用 QLocalServer::removeServer() 来"清理残留管道"。
    //
    // 实测结论（2026-12-10，T-220）：
    //   · Qt 5.15 在 Windows 上的 removeServer() 是**空实现**（qlocalserver_win.cpp:236
    //     直接 return true），完全不清管道；
    //   · 而 addListener() 创建命名管道时用的是 **PIPE_UNLIMITED_INSTANCES**，
    //     同名管道的多个实例可以同时存在。
    // 所以"先 removeServer 再 listen"从来不会失败——第二个实例照样能 listen 成功，
    // 单实例机制形同虚设。旧代码写 removeServer() 是照着 Unix 语义抄的，在 Windows 上无效。
    //
    // 正确做法：用"能否连上既有管道"来判断是否已有实例在运行。
    //   ① 能连上 → 旧实例活着 → 发激活消息，返回 false（本实例退出）；
    //   ② 连不上 → 没有活实例（管道不存在，或上次崩溃留下孤儿管道）→ 直接 listen。
    // 注意不要在"连不上"时调用 removeServer：它本来就不做事，写了反而误导后来者。
    {
        QLocalSocket probe;
        probe.connectToServer(serverName());
        if (probe.waitForConnected(500)) {
            // 已有实例在运行：发激活消息，让旧实例把窗口提到前面
            probe.write("activate\n");
            probe.flush();
            probe.waitForBytesWritten(500);
            probe.disconnectFromServer();
            return false;
        }
        probe.abort();
    }

    if (m_server.listen(serverName())) {
        restrictPipeToCurrentUser(m_server);   // T-1011：管道仅当前用户可连
        return true;    // 本实例为首个实例
    }

    // listen 失败通常是权限问题（极少数是管道名被占），上报原因便于排查
    qWarning() << "[DeskMate] 单实例管道监听失败：" << m_server.errorString();
    return false;
}

void SingleInstanceGuard::onNewConnection()
{
    QLocalSocket *client = m_server.nextPendingConnection();
    if (!client)
        return;

    // 连接后由事件循环读取内容；断开时自动销毁
    connect(client, &QLocalSocket::disconnected, client, &QLocalSocket::deleteLater);

    // 按行解析命令：每读到一行就转发给命令处理方；由处理方决定是否写回响应。
    // 协议简单（测试工具用），不做分帧校验：一行 = 一条命令。
    connect(client, &QLocalSocket::readyRead, this, [this, client]() {
        while (client->canReadLine()) {
            const QByteArray line = client->readLine().trimmed();
            if (line.isEmpty())
                continue;
            emit commandReceived(QString::fromUtf8(line), client);
        }
    });
}

} // namespace DeskMate
