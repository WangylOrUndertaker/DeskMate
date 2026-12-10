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
    // 同一叠加态再次触发的计数（T-908）：变化时重播叠加动画，否则"再点一次没反应"
    readonly property int retrigger: petEngine ? petEngine.overlayRetriggerCount : 0

    onRetriggerChanged: {
        if (overlayAnim === "happy") happyAnim.restart()
        else if (overlayAnim === "celebrate") celebrateAnim.restart()
        else if (overlayAnim === "confused") confusedAnim.restart()
    }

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

    // 身体总成：整机动画作用于此节点
    Node {
        id: rig
        scale: Qt.vector3d(root.sizeScale, root.sizeScale, root.sizeScale)

        // ================= 基础层动画（持续，互斥由 baseAnim 决定）=================
        // 注意：Node 的旋转必须用 eulerRotation（欧拉角 vector3d），不能用 rotation（四元数）。
        // 旧版写的是 "NumberAnimation on rotation.x"——那是四元数的 x 分量，不是俯仰角，
        // 所以敲键盘/打哈欠/歪头动画实际上从未正确播放过（T-909 根因之一）。

        // ---- 呼吸（Idle）：胸腔缓慢起伏，幅度加大到 4% 让人一眼看出"活着" ----
        NumberAnimation on scale.y {
            running: root.baseAnim === "breathing" && root.overlayAnim === ""
            loops: Animation.Infinite
            duration: 1800
            from: root.sizeScale; to: root.sizeScale * 1.04
            easing.type: Easing.InOutQuad
        }

        // ---- 敲键盘（Working）：身体快速小幅前倾点动 ----
        NumberAnimation on eulerRotation.x {
            running: root.baseAnim === "keyboard" && root.overlayAnim === ""
            loops: Animation.Infinite
            duration: 260
            from: 2; to: 9
            easing.type: Easing.InOutQuad
        }

        // ---- 打哈欠（Sleepy）：头向后仰再缓缓回正，每 4 秒一次 ----
        SequentialAnimation on eulerRotation.x {
            running: root.baseAnim === "yawn" && root.overlayAnim === ""
            loops: Animation.Infinite
            NumberAnimation { duration: 900; from: 0; to: -16; easing.type: Easing.OutQuad }
            NumberAnimation { duration: 600; to: -16; easing.type: Easing.InOutQuad }
            NumberAnimation { duration: 1200; to: 0; easing.type: Easing.InOutQuad }
            PauseAnimation { duration: 1400 }
        }

        // ---- 蜷缩入睡（Sleep）：整体下沉 + 前倾，保持不动 ----
        NumberAnimation on position.y {
            running: root.baseAnim === "curlSleep" && root.overlayAnim === ""
            loops: 1
            duration: 1200
            to: -18
            easing.type: Easing.InOutQuad
        }
        NumberAnimation on eulerRotation.x {
            running: root.baseAnim === "curlSleep" && root.overlayAnim === ""
            loops: 1
            duration: 1200
            to: 16
            easing.type: Easing.InOutQuad
        }

        // ================= 叠加层动画（临时，用独立 Animation 对象以便 restart）=================
        // 旧版用 "NumberAnimation on property" 行为：属性绑定无法 restart，同一叠加态
        // 再次触发时 running 绑定不变化，动画不重播（T-908 根因之一）。

        // ---- 开心弹跳（Happy）：跳 3 次，每次 30px ----
        NumberAnimation {
            id: happyAnim
            target: rig; property: "position.y"
            from: 0; to: 30
            duration: 280
            loops: 3
            easing.type: Easing.OutQuad
            running: root.overlayAnim === "happy"
            onRunningChanged: if (!running && root.overlayAnim !== "happy") rig.position.y = 0
        }

        // ---- 欢呼庆祝（Celebrate）：大跳 4 次 + 左右摇摆 ----
        NumberAnimation {
            id: celebrateAnim
            target: rig; property: "position.y"
            from: 0; to: 45
            duration: 350
            loops: 4
            easing.type: Easing.OutBack
            running: root.overlayAnim === "celebrate"
            onRunningChanged: if (!running && root.overlayAnim !== "celebrate") rig.position.y = 0
        }
        NumberAnimation on eulerRotation.z {
            running: root.overlayAnim === "celebrate"
            loops: Animation.Infinite
            duration: 300
            from: -10; to: 10
            easing.type: Easing.InOutQuad
        }

        // ---- 困惑歪头（Confused）：左右大幅摆 4 次 ----
        NumberAnimation {
            id: confusedAnim
            target: rig; property: "eulerRotation.z"
            from: -14; to: 14
            duration: 500
            loops: 4
            easing.type: Easing.InOutQuad
            running: root.overlayAnim === "confused"
            onRunningChanged: if (!running && root.overlayAnim !== "confused") rig.eulerRotation.z = 0
        }

        // ---- 拖拽惊恐（Dragged）：快速左右抖 ----
        NumberAnimation on eulerRotation.z {
            running: root.overlayAnim === "drag"
            loops: Animation.Infinite
            duration: 150
            from: -12; to: 12
            easing.type: Easing.InOutQuad
        }

        // ================= 部件级动画（T-909：让"情绪"肉眼可见）=================

        // ---- 眨眼：待机时每 3~5 秒眨一次，眼睛纵向压扁再弹回 ----
        // 两个黑眼珠共用同一个计时器，保证同步
        Timer {
            id: blinkTimer
            interval: 3200 + Math.random() * 1800
            running: root.overlayAnim === "" && root.baseAnim !== "curlSleep"
            repeat: true
            onTriggered: {
                blinkAnim.restart()
                interval = 3200 + Math.random() * 1800
            }
        }
        ParallelAnimation {
            id: blinkAnim
            SequentialAnimation {
                NumberAnimation { target: eyeL; property: "scale.y"; to: 0.003; duration: 90; easing.type: Easing.InQuad }
                NumberAnimation { target: eyeL; property: "scale.y"; to: 0.16; duration: 110; easing.type: Easing.OutQuad }
            }
            SequentialAnimation {
                NumberAnimation { target: eyeR; property: "scale.y"; to: 0.003; duration: 90; easing.type: Easing.InQuad }
                NumberAnimation { target: eyeR; property: "scale.y"; to: 0.16; duration: 110; easing.type: Easing.OutQuad }
            }
        }

        // ---- 尾巴摇摆：持续小幅摆动（有生命感），工作时更快 ----
        NumberAnimation on eulerRotation.z {
            target: tail
            running: true
            loops: Animation.Infinite
            duration: root.baseAnim === "keyboard" ? 500 : 1100
            from: -37; to: -20
            easing.type: Easing.InOutQuad
        }

        // ---- 耳朵抖动：Happy/Celebrate 时快速抖，平时每 6 秒偶发抖一下 ----
        NumberAnimation on eulerRotation.z {
            target: earL
            from: 14; to: 26
            duration: 120
            loops: 6
            running: root.overlayAnim === "happy" || root.overlayAnim === "celebrate"
            onRunningChanged: if (!running) earL.eulerRotation.z = 14
        }
        NumberAnimation on eulerRotation.z {
            target: earR
            from: -14; to: -26
            duration: 120
            loops: 6
            running: root.overlayAnim === "happy" || root.overlayAnim === "celebrate"
            onRunningChanged: if (!running) earR.eulerRotation.z = -14
        }
        Timer {
            id: earTimer
            interval: 6000
            running: root.overlayAnim === "" && root.baseAnim !== "curlSleep"
            repeat: true
            onTriggered: earIdleAnim.restart()
        }
        SequentialAnimation {
            id: earIdleAnim
            NumberAnimation { target: earL; property: "eulerRotation.z"; to: 20; duration: 100 }
            NumberAnimation { target: earL; property: "eulerRotation.z"; to: 14; duration: 100 }
            NumberAnimation { target: earL; property: "eulerRotation.z"; to: 20; duration: 100 }
            NumberAnimation { target: earL; property: "eulerRotation.z"; to: 14; duration: 100 }
        }

        // ---- 睡眠：眼睛闭成一条线，保持到醒来 ----
        NumberAnimation {
            target: eyeL; property: "scale.y"; to: 0.003
            duration: 800
            running: root.baseAnim === "curlSleep"
        }
        NumberAnimation {
            target: eyeR; property: "scale.y"; to: 0.003
            duration: 800
            running: root.baseAnim === "curlSleep"
        }
        // 醒来时眼睛睁开（否则闭眼状态会一直残留）
        NumberAnimation {
            target: eyeL; property: "scale.y"; to: 0.16
            duration: 300
            running: root.baseAnim !== "curlSleep" && eyeL.scale.y < 0.1
        }
        NumberAnimation {
            target: eyeR; property: "scale.y"; to: 0.16
            duration: 300
            running: root.baseAnim !== "curlSleep" && eyeR.scale.y < 0.1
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
            id: tail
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
            id: earL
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
            id: earR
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
            id: eyeL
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
            id: eyeR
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
