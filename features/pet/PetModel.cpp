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
    // T-279（用户 2026-12-14）：只剩灰蓝一种。
    // 「我根本不需要外观这个功能，我们只支持灰色的就行」——橘猫与樱粉的
    // 素材（ui/assets/pet/orange、pink）与 qrc 注册已一并删除。
    { "grayblue", "#9AA7B5", "#F7F9FB", "#F2A3B5", "#4A90D9" },   // 英短灰蓝 + 蓝围巾
};

PetModel::PetModel(QObject *parent)
    : QObject(parent)
    , m_skinId(QStringLiteral("grayblue"))
    // T-236：尺寸固定为唯一档。初始值必须是 "small" 而不是历史的 "medium"，
    // 否则启动瞬间 model.sizeId 是 medium，而 setSize() 之后才变 small ——
    // 断言读到哪个值取决于时机，属于"偶发失败"的来源。
    , m_sizeId(QStringLiteral("small"))
{
    applySkin();
}

void PetModel::setSkin(const QString &skinId)
{
    // T-279：只剩一种皮肤，setSkin 变为恒等操作。
    // 保留方法是为了不改动 PetEngine 的调用点（settingsChanged / attachWindow）。
    // 非 grayblue 的入参一律忽略——老配置里可能还有 "orange"，而对应素材已删除，
    // 照用会让界面空白。
    Q_UNUSED(skinId);
    if (m_skinId == QLatin1String("grayblue"))
        return;
    m_skinId = QStringLiteral("grayblue");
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
    // T-279：只有一种配色，不再查表。保留本方法是因为 bodyColor/bellyColor
    // 等属性由它发出变更信号，构造时需要它们被设值。
    const SkinPalette &skin = kSkins[0];

    const QColor body(QLatin1String(skin.bodyHex));
    const QColor belly(QLatin1String(skin.bellyHex));
    const QColor accent(QLatin1String(skin.accentHex));
    const QColor scarf(QLatin1String(skin.scarfHex));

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
