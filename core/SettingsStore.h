#ifndef SETTINGSSTORE_H
#define SETTINGSSTORE_H

#include <QObject>
#include <QJsonObject>
#include <QPointF>

namespace SpiritPet {

// 设置存储：持久化到 ~/.workbuddy/pet3d-state.json（需求单 7.2）。
// 持久化范围：位置、皮肤、设置项、引导完成标记、本地埋点。
// 情绪不持久化——每次启动依据任务数据重新判定。
//
// 说明：所有设置项同时以 Q_PROPERTY（供 QML 绑定显示）+ Q_INVOKABLE setter
// （供 QML 调用修改）暴露；setter 内部持久化并发出变更信号，
// 保证设置面板的开关"即点即生效、重启不丢失"。
class SettingsStore : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString skin READ skin NOTIFY settingsChanged)
    Q_PROPERTY(QString petSize READ petSize NOTIFY settingsChanged)
    Q_PROPERTY(bool autoStart READ autoStart NOTIFY settingsChanged)
    Q_PROPERTY(bool hideOnFullscreen READ hideOnFullscreen NOTIFY settingsChanged)
    Q_PROPERTY(bool taskNotification READ taskNotification NOTIFY settingsChanged)
    Q_PROPERTY(bool onboardingDone READ onboardingDone NOTIFY settingsChanged)
    Q_PROPERTY(QString llmBaseUrl READ llmBaseUrl NOTIFY settingsChanged)
    Q_PROPERTY(QString llmModel READ llmModel NOTIFY settingsChanged)
public:
    explicit SettingsStore(QObject *parent = nullptr);

    // 加载/保存
    void load();
    void save();

    // ---- 基础设置项 ----
    QString skin() const;               // "orange" | "grayblue" | "pink"
    Q_INVOKABLE void setSkin(const QString &skin);

    QString petSize() const;            // "small" | "medium" | "large"
    Q_INVOKABLE void setPetSize(const QString &size);

    bool autoStart() const;             // 开机自启
    Q_INVOKABLE void setAutoStart(bool on);

    bool hideOnFullscreen() const;      // 全屏时自动隐藏
    Q_INVOKABLE void setHideOnFullscreen(bool on);

    bool taskNotification() const;      // 任务完成系统通知
    Q_INVOKABLE void setTaskNotification(bool on);

    // ---- AI 对话配置（T-205）----
    // baseUrl / model 存 state.json（非敏感）；apiKey 只存 Windows 凭据管理器（经 ICredentialStore），
    // 不进入本类。修改后由组合根重新组装 LlmConfig 并注入客户端，立即对下一次请求生效。
    QString llmBaseUrl() const;         // 如 https://ark.cn-beijing.volces.com/api/plan/v3
    Q_INVOKABLE void setLlmBaseUrl(const QString &url);

    QString llmModel() const;           // 如 glm-5.3-flash
    Q_INVOKABLE void setLlmModel(const QString &model);

    // ---- 状态项 ----
    QPointF petPosition() const;        // 宠物窗口位置
    bool hasPetPosition() const;
    Q_INVOKABLE void setPetPosition(const QPointF &pos);

    bool onboardingDone() const;        // 首启引导完成标记
    Q_INVOKABLE void setOnboardingDone(bool done);

    // ---- 扩展启用状态 ----
    bool extensionEnabled(const QString &id, bool defaultVal) const;
    Q_INVOKABLE void setExtensionEnabled(const QString &id, bool enabled);

    // ---- 埋点（仅存本机） ----
    void incrementInteractionCount();
    int interactionCount() const;

    // 重置所有设置
    Q_INVOKABLE void resetAll();

signals:
    void settingsChanged();

private:
    QString configPath() const;
    void touchAndSave();

    QJsonObject m_root;
    bool m_loaded = false;
};

} // namespace SpiritPet

#endif // SETTINGSSTORE_H
