import QtQuick 2.15

// DeskMate形象（T-215 视觉改造）：逐帧图片驱动的 Q 版坐姿猫。
//
// 素材：ui/assets/pet/grayblue/<state>.png —— 横向 sprite sheet，
//       每帧 512x512，角色居中、四周留安全边距。T-279 起只有灰蓝一套。
// 播放：本文件自带帧时钟（frameTimer + frameIndex），不依赖 QtQuick.Multimedia，
//       按"当前应显示的状态"选表、推进帧、裁剪当前帧。
//
// 接口契约（与改造前一致，C++ 侧无感知）：
//   petEngine.currentAnimation      8 个基础动画之一
//   petEngine.overlayAnimation      ""/dragged/confused/celebrate/happy
//   petEngine.overlayRetriggerCount 同一叠加态再次触发计数，变化必须重播
//   petModel.sizeId                 T-236 起尺寸固定为单一档，sizeId 恒为 "small"
//   petModel.skinId                 T-279 起恒为 "grayblue"（只剩一种毛色）
//   petModel.bodyColor 等           毛色（图片素材已按皮肤烘焙，仅兜底读取）
Item {
    id: root

    // T-256（R1）：宠物兜底色收进令牌，不在视图里写字面量。
    // 原来这四处是 `petModel ? petModel.bodyColor : theme.petFallbackBody` 的形式，
    // 被规范 §10.1 记为「R1 的合法例外」——但"合法例外清单"是本项目已经栽过的坑
    // （例外会随人换、随时间腐化）。改成令牌后 R1 可以零例外地硬判。
    ThemeTokens { id: theme }

    // ---- 对外只读属性（沿用旧 PetView 的名字，供 Main/其它视图按需绑定）----
    // T-236：尺寸档位删除后缩放恒为 1.0（宠物区像素由 Main.qml 的 petSize 决定，
    // 原来 small=0.7 的额外缩小会让宠物在 110px 的框里更小，与"再小一点"矛盾）。
    readonly property real sizeScale: 1.0
    readonly property string baseAnim: petEngine ? petEngine.currentAnimation : "breathing"
    readonly property string overlayAnim: petEngine ? petEngine.overlayAnimation : ""
    // 同一叠加态再次触发的计数（T-908）：变化时重播叠加动画，否则"再点一次没反应"
    readonly property int retrigger: petEngine ? petEngine.overlayRetriggerCount : 0

    // 毛色仍读 C++（保持接口语义）；实际颜色已烘焙进三套素材，这里仅在皮肤缺失时兜底
    readonly property color bodyColor: petModel ? petModel.bodyColor : theme.petFallbackBody
    readonly property color bellyColor: petModel ? petModel.bellyColor : theme.petFallbackBelly
    readonly property color accentColor: petModel ? petModel.accentColor : theme.petFallbackAccent
    readonly property color scarfColor: petModel ? petModel.scarfColor : theme.petFallbackScarf

    // ---- 状态定义：state -> [帧数, 每帧毫秒, 是否一次性(播放一次后挂最后帧/回基础)] ----
    // 帧参数必须与 ui/assets/pet/tools/generate_pet_assets.py 的 STATES 完全一致。
    readonly property var stateDefs: ({
        "breathing": [8, 240],
        "keyboard":  [6, 200],
        "yawn":      [6, 260],
        "curlSleep": [4, 380],
        "drag":      [6, 130],
        "confused":  [8, 150],
        "celebrate": [10, 130],
        "happy":     [8, 150]
    })

    // 叠加态 -> 使用的素材表。注意：叠加层 "dragged" 对应基础 "drag" 的被拎起帧表。
    function sheetFor(state) {
        var key = state === "dragged" ? "drag" : state;
        if (!stateDefs[key])
            key = "breathing";
        // T-279：只剩灰蓝一种皮肤，素材路径固定。原先按 skinId 拼路径并做三档
        // 兜底（orange/grayblue/pink），皮肤删除后橘与粉的目录已不存在，
        // 再拼出来就是一张空白图——所以这里不读 petModel.skinId。
        return "qrc:/qml/pet/grayblue/" + key + ".png";
    }
    function framesOf(state) {
        var key = state === "dragged" ? "drag" : state;
        return stateDefs[key] ? stateDefs[key][0] : 8;
    }
    function frameMsOf(state) {
        var key = state === "dragged" ? "drag" : state;
        return stateDefs[key] ? stateDefs[key][1] : 240;
    }

    // 当前实际显示的状态：叠加态优先，否则基础态
    readonly property string activeState: {
        if (overlayAnim === "dragged" || overlayAnim === "drag")
            return "dragged";
        if (overlayAnim === "confused" || overlayAnim === "celebrate" || overlayAnim === "happy")
            return overlayAnim;
        return baseAnim && stateDefs[baseAnim] ? baseAnim : "breathing";
    }

    // ---- 帧播放（独立组件式对象，可 restart）----
    property int frameIndex: 0
    property string playingState: ""

    // 一次性的叠加情绪：播完保持最后一帧，直到 overlay 清空（由 C++ 定时收回）
    readonly property bool oneShot: activeState === "confused"
                                  || activeState === "celebrate"
                                  || activeState === "happy"

    Timer {
        id: frameTimer
        interval: frameMsOf(root.activeState)
        repeat: true
        onTriggered: {
            var n = framesOf(root.activeState);
            if (root.frameIndex < n - 1) {
                root.frameIndex += 1;
            } else {
                if (root.oneShot) {
                    frameTimer.stop();      // 停在最后一帧，等叠加态结束
                } else {
                    root.frameIndex = 0;    // 循环
                }
            }
        }
    }

    function restartPlayback() {
        frameIndex = 0;
        frameTimer.interval = frameMsOf(activeState);
        frameTimer.restart();
    }

    // 切状态：重新从第 0 帧播放（基础态之间互斥切换也要重置，避免跳帧）
    onActiveStateChanged: restartPlayback()

    // 同一叠加态再次触发：retrigger 计数 +1，强制重播（T-908 的核心诉求）
    onRetriggerChanged: {
        if (overlayAnim === "happy" || overlayAnim === "celebrate" || overlayAnim === "confused")
            restartPlayback();
    }

    Component.onCompleted: restartPlayback()

    // ---- 渲染：素材在宠物区正方形内完整显示 ----
    // 物理尺寸已由 Main.qml 的 petArea 按 130/160/200 控制（交接书 2.4），
    // 这里不再二次乘 sizeScale（否则 large 会溢出、small 会过小）。
    // sizeScale 属性仍按契约读取并暴露，仅不参与 2D 缩放。
    Item {
        id: stage
        anchors.fill: parent

        // Qt 5.15 的 Image 没有 sourceRect（Qt6 才有），用「clip 视口 + 平移」实现切帧：
        // 视口是一个正方形、clip:true；Image 宽度 = 视口宽 * 帧数，整体左移，
        // 使当前帧落在视口内。素材 512x512/帧、PreserveAspectFit 等比缩放，绝不溢出。
        Item {
            id: viewport
            anchors.fill: parent
            clip: true

            Image {
                id: sprite
                anchors.verticalCenter: parent.verticalCenter
                height: viewport.height
                width: viewport.width * root.framesOf(root.activeState)
                fillMode: Image.PreserveAspectFit
                source: root.sheetFor(root.activeState)
                sourceSize.width: 512 * root.framesOf(root.activeState)
                sourceSize.height: 512
                smooth: true
                x: -root.frameIndex * viewport.width
            }
        }
    }
}
