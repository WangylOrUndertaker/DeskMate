#ifndef FEISHUEXTENSION_H
#define FEISHUEXTENSION_H

#include <QObject>
#include <QJsonObject>
#include <QJsonValue>
#include <QVariantList>
#include <QStringList>

#include "interfaces/IFeature.h"
#include "integration/IConnector.h"

namespace SpiritPet {

class FeishuConnector;
class ICredentialStore;

// 飞书扩展（REQ-232）：把连接器包装成对用户可见、可配置、可对话的能力。
//
// 与其它扩展一致：本类是 IFeature，经 ExtensionManager 注册；内核只认 IFeature，
// 不认识飞书——删掉 features/feishu 目录不影响其它功能。
// 它承担三件事：
//   ① 设置页展示：连接状态、后端方式、能力清单（含授权状态）、员工号
//   ② 用户操作：连接 / 断开
//   ③ 对话入口：把"查我这周打卡"翻译成一次查询，把原始数据交回对话层
//
// 明确不做：任何工时口径计算。用户问"工时多少"时，本类只返回打卡明细，
// 怎么算由用户在对话里交代、由模型执行（REQ-232 范围外第 1 条）。
class FeishuExtension : public QObject, public IFeature
{
    Q_OBJECT
    Q_PROPERTY(QString stateText READ stateText NOTIFY stateChanged)
    Q_PROPERTY(bool connected READ isConnected NOTIFY stateChanged)
    Q_PROPERTY(bool connecting READ isConnecting NOTIFY stateChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY errorChanged)
    Q_PROPERTY(QString backendName READ backendName NOTIFY stateChanged)
    Q_PROPERTY(QVariantList capabilityList READ capabilityList NOTIFY stateChanged)
    Q_PROPERTY(QString employeeNo READ employeeNo WRITE setEmployeeNo NOTIFY employeeNoChanged)

public:
    explicit FeishuExtension(FeishuConnector *connector,
                             ICredentialStore *creds = nullptr,
                             QObject *parent = nullptr);
    ~FeishuExtension() override;

    // ---- IFeature ----
    FeatureManifest manifest() const override;
    void initialize() override;
    void setEnabled(bool enabled) override;
    bool isEnabled() const override { return m_enabled; }
    void shutdown() override;   // 持有可能被销毁的指针，必须解除（铁律 12）

    // ---- QML 可调用 ----
    Q_INVOKABLE void connectFeishu();
    Q_INVOKABLE void disconnectFeishu();
    // 查询一个能力；返回 {ok, data|error, hint}。hint 是未授权时的授权指引。
    Q_INVOKABLE QVariantMap queryCapability(const QString &capability,
                                            const QString &fromDate = QString(),
                                            const QString &toDate = QString());

    // ---- QML 可读 ----
    QString stateText() const;
    bool isConnected() const;
    bool isConnecting() const;
    QString lastError() const;
    QString backendName() const;
    QVariantList capabilityList() const;
    QString employeeNo() const { return m_employeeNo; }
    void setEmployeeNo(const QString &no);

    // ---- 对话入口（ConversationExtension 调用）----
    // 判断一句话是否在问飞书数据；命中返回能力 id，否则空。
    static QString matchIntent(const QString &text);
    // 执行一次意图查询，返回给模型组织答案用的**原始数据摘要**（JSON 文本）。
    // 失败时 errorOut 为可展示的中文原因（含连接引导 / 授权指引）。
    bool runIntent(const QString &capabilityId,
                   const QString &userText,
                   QString *dataTextOut,
                   QString *errorOut);

    // 供 selftest 直接访问连接器
    FeishuConnector *connector() const { return m_connector; }

signals:
    void stateChanged();
    void errorChanged();
    void employeeNoChanged();

private:
    void refreshStateText();
    // 从用户话里抽日期范围（"这周""上周""这个月"等）；抽不到返回 false 由调用方取默认
    static bool parseDateRange(const QString &text, QString *fromIso, QString *toIso);

    FeishuConnector *m_connector = nullptr;
    ICredentialStore *m_creds = nullptr;
    QString m_employeeNo;
    QString m_stateText;
    bool m_enabled = false;
    bool m_initialized = false;
};

} // namespace SpiritPet

#endif // FEISHUEXTENSION_H
