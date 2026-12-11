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
    // T-236：尺寸固定为唯一档。初始值必须是 "small" 而不是历史的 "medium"，
    // 否则启动瞬间 model.sizeId 是 medium，而 setSize() 之后才变 small ——
    // 断言读到哪个值取决于时机，属于"偶发失败"的来源。
    , m_sizeId(QStringLiteral("small"))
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
    // T-236（用户 2026-12-11）："设置页面大小切换这个功能砍掉，我们需要的尺寸就是
    // 最小的尺寸，再小一点"。尺寸档位删除后本方法**不再改变外观**，只是保持接口存在
    // （PetEngine 的 settingsChanged 仍会调它，删掉会牵扯更多无谓改动）。
    // 保留 sizeId 恒为 "small" 的意义：QML 侧若还有按 sizeId 分支的逻辑（如旧缓存），
    // 也不会因为读到 "large" 而突然放大——这是升级用户的保护。
    // 真正的像素尺寸在 ui/qml/Main.qml 的 petSize（110）。
    Q_UNUSED(sizeId);
    if (m_sizeId == QLatin1String("small"))
        return;
    m_sizeId = QStringLiteral("small");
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
