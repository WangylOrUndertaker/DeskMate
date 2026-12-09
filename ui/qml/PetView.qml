import QtQuick 2.15
import QtQuick3D 1.15

// 灵宠形象：Q 版坐姿猫（默认橘猫，另有灰蓝/樱粉毛色）。
// 结构：大圆头 + 尖耳朵(粉色内耳) + 大眼睛(带高光) + 粉鼻头 + 白口吻 + 胡须
//       + 小身子 + 奶白肚皮 + 前爪 + 上翘的尾巴 + 红围巾。
// 教训备忘：
//   1. 贴面部件（眼睛/鼻子）z 值必须凸出头部球面，否则会埋进头里消失
//   2. Qt Quick 3D 材质颜色按线性空间解释，sRGB 色值必须先转线性，
//      否则橘色会渲染成惨淡的淡黄色（上一版的根因之一）
Node {
    id: root


    readonly property real sizeScale: {
        if (!petModel) return 1.0;
        switch (petModel.sizeId) {
        case "small":  return 0.7;
        case "large":  return 1.3;
        default:       return 1.0;
        }
    }

    readonly property string baseAnim: petEngine ? petEngine.currentAnimation : "breathing"
    readonly property string overlayAnim: petEngine ? petEngine.overlayAnimation : ""

    // 毛色方案（由 C++ PetModel 提供）：
    //   bodyColor  = 主体毛色     bellyColor = 肚皮/口吻部浅色
    //   accentColor= 内耳/鼻头粉  scarfColor = 围巾
    // 注意：必须直接使用 C++ 传来的 QColor。
    // 曾尝试在 QML 里做 sRGB->线性转换，结果整只猫渲染成黑色剪影
    //（PrincipledMaterial.baseColor 期待的输入就是 sRGB QColor，不要再转换）。
    readonly property color bodyColor: petModel ? petModel.bodyColor : Qt.rgba(0.937, 0.588, 0.282, 1)
    readonly property color bellyColor: petModel ? petModel.bellyColor : Qt.rgba(1, 0.957, 0.894, 1)
    readonly property color accentColor: petModel ? petModel.accentColor : Qt.rgba(0.949, 0.475, 0.573, 1)
    readonly property color scarfColor: petModel ? petModel.scarfColor : Qt.rgba(0.902, 0.263, 0.251, 1)

    // 身体总成：所有动画作用于此节点
    Node {
        id: rig
        scale: Qt.vector3d(root.sizeScale, root.sizeScale, root.sizeScale)

        // ---- 呼吸（Idle）----
        NumberAnimation on scale.y {
            running: root.baseAnim === "breathing" && root.overlayAnim === ""
            loops: Animation.Infinite
            duration: 2400
            from: root.sizeScale; to: root.sizeScale * 1.02
            easing.type: Easing.InOutQuad
        }

        // ---- 敲键盘（Working）----
        NumberAnimation on rotation.x {
            running: root.baseAnim === "keyboard" && root.overlayAnim === ""
            loops: Animation.Infinite
            duration: 300
            from: -2; to: 2
            easing.type: Easing.InOutQuad
        }

        // ---- 打哈欠（Sleepy）----
        NumberAnimation on rotation.x {
            running: root.baseAnim === "yawn" && root.overlayAnim === ""
            loops: Animation.Infinite
            duration: 2000
            from: 0; to: -10
            easing.type: Easing.InOutQuad
        }

        // ---- 蜷缩入睡（Sleep）----
        NumberAnimation on position.y {
            running: root.baseAnim === "curlSleep" && root.overlayAnim === ""
            loops: 1
            duration: 1500
            to: -20
            easing.type: Easing.InOutQuad
        }

        // ---- 拖拽惊恐（Dragged）----
        NumberAnimation on rotation.z {
            running: root.overlayAnim === "drag"
            loops: Animation.Infinite
            duration: 200
            from: -8; to: 8
            easing.type: Easing.InOutQuad
        }

        // ---- 欢呼庆祝（Celebrate）----
        NumberAnimation on position.y {
            running: root.overlayAnim === "celebrate"
            loops: 3
            duration: 400
            from: 0; to: 25
            easing.type: Easing.OutBack
        }

        // ---- 开心弹跳（Happy）----
        NumberAnimation on position.y {
            running: root.overlayAnim === "happy"
            loops: 2
            duration: 300
            from: 0; to: 12
            easing.type: Easing.OutQuad
        }

        // ---- 困惑歪头（Confused）----
        NumberAnimation on rotation.z {
            running: root.overlayAnim === "confused"
            loops: 3
            duration: 600
            from: -6; to: 6
            easing.type: Easing.InOutQuad
        }

        // ================= 部件 =================

        // ---- 身体（坐姿梨形）----
        Model {
            source: "#Sphere"
            position: Qt.vector3d(0, -8, 0)
            scale: Qt.vector3d(0.80, 0.92, 0.74)
            materials: DefaultMaterial { diffuseColor: root.bodyColor }
        }

        // ---- 肚皮（奶白，微微凸出身体正面，不做成"贴纸"）----
        Model {
            source: "#Sphere"
            position: Qt.vector3d(0, -16, 24)
            scale: Qt.vector3d(0.42, 0.50, 0.26)
            materials: DefaultMaterial { diffuseColor: root.bellyColor }
        }

        // ---- 前爪（奶白，从肚皮下方探出，z 靠前保证可见）----
        Model {
            source: "#Sphere"
            position: Qt.vector3d(-20, -50, 34)
            scale: Qt.vector3d(0.14, 0.17, 0.13)
            materials: DefaultMaterial { diffuseColor: root.bellyColor }
        }
        Model {
            source: "#Sphere"
            position: Qt.vector3d(20, -50, 34)
            scale: Qt.vector3d(0.14, 0.17, 0.13)
            materials: DefaultMaterial { diffuseColor: root.bellyColor }
        }

        // ---- 尾巴（从身侧向右上翘起，奶白尾尖）----
        Model {
            source: "#Cylinder"
            position: Qt.vector3d(55, -14, -8)
            eulerRotation: Qt.vector3d(0, 0, -37)
            scale: Qt.vector3d(0.12, 0.65, 0.12)
            materials: DefaultMaterial { diffuseColor: root.bodyColor }
        }
        Model {
            source: "#Sphere"
            position: Qt.vector3d(75, 12, -8)
            scale: Qt.vector3d(0.13, 0.13, 0.13)
            materials: DefaultMaterial { diffuseColor: root.bellyColor }
        }

        // ---- 围巾（贴住脖子：头底 y≈49、身顶 y≈38，围巾环卡在中间）----
        Model {
            source: "#Cylinder"
            position: Qt.vector3d(0, 44, 0)
            scale: Qt.vector3d(0.55, 0.13, 0.50)
            materials: DefaultMaterial { diffuseColor: root.scarfColor }
        }
        // 围巾垂角
        Model {
            source: "#Cube"
            position: Qt.vector3d(16, 28, 24)
            eulerRotation: Qt.vector3d(4, 0, 8)
            scale: Qt.vector3d(0.10, 0.26, 0.05)
            materials: DefaultMaterial { diffuseColor: root.scarfColor }
        }

        // ---- 头（大圆头，Q 版比例）----
        Model {
            source: "#Sphere"
            position: Qt.vector3d(0, 92, 0)
            scale: Qt.vector3d(0.94, 0.86, 0.88)
            materials: DefaultMaterial { diffuseColor: root.bodyColor }
        }

        // ---- 耳朵（尖耳 + 粉色内耳，内耳向前凸出）----
        Model {
            source: "#Cone"
            position: Qt.vector3d(-42, 144, 0)
            eulerRotation: Qt.vector3d(-4, 0, 14)
            scale: Qt.vector3d(0.32, 0.44, 0.22)
            materials: DefaultMaterial { diffuseColor: root.bodyColor }
        }
        Model {
            source: "#Cone"
            position: Qt.vector3d(-41, 141, 10)
            eulerRotation: Qt.vector3d(-4, 0, 14)
            scale: Qt.vector3d(0.18, 0.26, 0.11)
            materials: DefaultMaterial { diffuseColor: root.accentColor }
        }
        Model {
            source: "#Cone"
            position: Qt.vector3d(42, 144, 0)
            eulerRotation: Qt.vector3d(-4, 0, -14)
            scale: Qt.vector3d(0.32, 0.44, 0.22)
            materials: DefaultMaterial { diffuseColor: root.bodyColor }
        }
        Model {
            source: "#Cone"
            position: Qt.vector3d(41, 141, 10)
            eulerRotation: Qt.vector3d(-4, 0, -14)
            scale: Qt.vector3d(0.18, 0.26, 0.11)
            materials: DefaultMaterial { diffuseColor: root.accentColor }
        }

        // ---- 眼睛（大黑眼 + 白高光）----
        Model {
            source: "#Sphere"
            position: Qt.vector3d(-20, 98, 42)
            scale: Qt.vector3d(0.13, 0.16, 0.07)
            materials: DefaultMaterial { diffuseColor: "#2A2E33" }
        }
        Model {
            source: "#Sphere"
            position: Qt.vector3d(-24, 102, 47)
            scale: Qt.vector3d(0.042, 0.052, 0.02)
            materials: DefaultMaterial { diffuseColor: "#FFFFFF" }
        }
        Model {
            source: "#Sphere"
            position: Qt.vector3d(20, 98, 42)
            scale: Qt.vector3d(0.13, 0.16, 0.07)
            materials: DefaultMaterial { diffuseColor: "#2A2E33" }
        }
        Model {
            source: "#Sphere"
            position: Qt.vector3d(16, 102, 47)
            scale: Qt.vector3d(0.042, 0.052, 0.02)
            materials: DefaultMaterial { diffuseColor: "#FFFFFF" }
        }

        // ---- 口吻部（奶白，鼻子的落脚处）----
        Model {
            source: "#Sphere"
            position: Qt.vector3d(0, 78, 38)
            scale: Qt.vector3d(0.26, 0.16, 0.11)
            materials: DefaultMaterial { diffuseColor: root.bellyColor }
        }

        // ---- 鼻头（粉色小圆）----
        Model {
            source: "#Sphere"
            position: Qt.vector3d(0, 84, 47)
            scale: Qt.vector3d(0.06, 0.045, 0.04)
            materials: DefaultMaterial { diffuseColor: root.accentColor }
        }

        // ---- 腮红 ----
        Model {
            source: "#Sphere"
            position: Qt.vector3d(-38, 80, 32)
            scale: Qt.vector3d(0.10, 0.065, 0.04)
            materials: DefaultMaterial { diffuseColor: "#F5A8A0" }
        }
        Model {
            source: "#Sphere"
            position: Qt.vector3d(38, 80, 32)
            scale: Qt.vector3d(0.10, 0.065, 0.04)
            materials: DefaultMaterial { diffuseColor: "#F5A8A0" }
        }

        // ---- 胡须（每侧三根，水平微斜）----
        Repeater3D {
            model: 6
            Model {
                source: "#Cylinder"
                // index 0~2 左侧，3~5 右侧；每侧三根呈扇形展开
                readonly property bool left: index < 3
                readonly property int row: index % 3
                position: Qt.vector3d(left ? -47 : 47, 76 + (row - 1) * 4, 30)
                eulerRotation: Qt.vector3d(0, left ? 12 : -12, 90 + (row - 1) * 10)
                scale: Qt.vector3d(0.022, 0.34, 0.022)
                materials: DefaultMaterial { diffuseColor: "#E8E0D0" }
            }
        }
    }
}
