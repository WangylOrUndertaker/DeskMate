#include "PetModel.h"

namespace SpiritPet {

// 三款皮肤（需求单 9.2 皮肤系统），猫咪毛色方案：
//   body  = 主体毛色
//   belly = 肚皮/口吻部浅色
//   accent= 内耳/鼻头的粉色
//   scarf = 围巾颜色（区分皮肤的主视觉）
struct SkinPalette {
    const char *id;
    const char *bodyHex;
    const char *bellyHex;
    const char *accentHex;
    const char *scarfHex;
};

static const SkinPalette kSkins[] = {
    { "orange",   "#EF9648", "#FFF4E4", "#F27992", "#E64340" },   // 橘猫 + 红围巾（默认）
    { "grayblue", "#9AA7B5", "#F7F9FB", "#F2A3B5", "#4A90D9" },   // 英短灰蓝 + 蓝围巾
    { "pink",     "#EFA8BC", "#FFF6F8", "#E8708F", "#D95C7A" },   // 樱粉猫 + 深粉围巾
};

PetModel::PetModel(QObject *parent)
    : QObject(parent)
    , m_skinId(QStringLiteral("orange"))
    , m_sizeId(QStringLiteral("medium"))
{
    applySkin();
}

void PetModel::setSkin(const QString &skinId)
{
    if (m_skinId == skinId)
        return;
    m_skinId = skinId;
    applySkin();
    emit skinChanged();
}

void PetModel::setSize(const QString &sizeId)
{
    if (m_sizeId == sizeId)
        return;
    m_sizeId = sizeId;
    emit sizeChanged();
}

void PetModel::applySkin()
{
    QColor body(QStringLiteral("#EF9648"));
    QColor belly(QStringLiteral("#FFF4E4"));
    QColor accent(QStringLiteral("#F27992"));
    QColor scarf(QStringLiteral("#E64340"));

    for (const auto &skin : kSkins) {
        if (m_skinId == QLatin1String(skin.id)) {
            body = QColor(QLatin1String(skin.bodyHex));
            belly = QColor(QLatin1String(skin.bellyHex));
            accent = QColor(QLatin1String(skin.accentHex));
            scarf = QColor(QLatin1String(skin.scarfHex));
            break;
        }
    }

    if (m_bodyColor != body) {
        m_bodyColor = body;
        emit bodyColorChanged();
    }
    m_bellyColor = belly;
    m_accentColor = accent;
    m_scarfColor = scarf;
    emit paletteChanged();
}

} // namespace SpiritPet
