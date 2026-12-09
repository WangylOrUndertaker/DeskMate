#ifndef PETMODEL_H
#define PETMODEL_H

#include <QObject>
#include <QColor>

namespace SpiritPet {

// 宠物 3D 模型的 C++ 数据侧描述（features/pet 模块，需求单 4.1）。
//
// 设计约定：QML 只做视图层。模型由 C++ PetModel 描述（配色方案），
// QML 依据本对象提供的属性用程序化几何构建 QQ 宠物风格的企鹅形象。
// 后续替换为 glb 资产时，仅需让此模型类提供资产 URL，QML 侧改动极小。
class PetModel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QColor bodyColor READ bodyColor NOTIFY bodyColorChanged)
    Q_PROPERTY(QColor bellyColor READ bellyColor NOTIFY paletteChanged)
    Q_PROPERTY(QColor accentColor READ accentColor NOTIFY paletteChanged)
    Q_PROPERTY(QColor scarfColor READ scarfColor NOTIFY paletteChanged)
    Q_PROPERTY(QString skinId READ skinId NOTIFY skinChanged)
    Q_PROPERTY(QString sizeId READ sizeId NOTIFY sizeChanged)
public:
    explicit PetModel(QObject *parent = nullptr);

    QColor bodyColor() const { return m_bodyColor; }
    QColor bellyColor() const { return m_bellyColor; }
    QColor accentColor() const { return m_accentColor; }
    QColor scarfColor() const { return m_scarfColor; }
    QString skinId() const { return m_skinId; }
    QString sizeId() const { return m_sizeId; }

    // 供 QML 查询：当前是否使用程序化占位形象（P0 阶段恒为 true）
    Q_INVOKABLE bool isPlaceholder() const { return true; }

public slots:
    void setSkin(const QString &skinId);
    void setSize(const QString &sizeId);

signals:
    void bodyColorChanged();
    void paletteChanged();
    void skinChanged();
    void sizeChanged();

private:
    void applySkin();

    QString m_skinId;
    QString m_sizeId;
    QColor m_bodyColor;
    QColor m_bellyColor;
    QColor m_accentColor;
    QColor m_scarfColor;
};

} // namespace SpiritPet

#endif // PETMODEL_H
