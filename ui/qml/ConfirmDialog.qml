import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// 共享确认弹窗（T-982 / D-99）。
//
// 为什么抽成组件：待办页「删除所选」与对话页「清空聊天」两处确认框
// 原先各自复制一份 Popup（同构结构 + 同一套缺陷）：
//   ① background.implicitHeight = 内容高 + 40，内容 Column 自己又 padding: 20
//      → 底部多出一大块空白；
//   ② 按钮行 Row 在 Column 定位器里 anchors.right 不生效 → 按钮贴左、
//      与正文宽度脱节；
//   ③ 按钮是手搓 Rectangle（无悬停/按下/聚焦环），不是封装层 Primary/SecondaryButton；
//   ④ 正文写死 width: 280，不随弹窗宽度走。
// 抽成一个组件后：新增确认框直接复用，样式与交互只有一处事实源。
//
// 用法：
//   ConfirmDialog {
//       objectName: "xxxConfirm"
//       title: qsTr("……？")
//       message: qsTr("……")
//       confirmText: qsTr("删除")
//       danger: true
//       onConfirmed: doIt()
//       onCancelled: dialogState = false
//   }
//   打开 / 关闭由调用方 open() / close() 驱动（不要把 visible 绑到外部状态：
//   Esc 内部关闭会把 visible 绑定打断，下次再赋 true 就弹不出来了）。
Popup {
    id: dialog

    ThemeTokens { id: theme }

    property string title: ""
    property string message: ""
    property string confirmText: tr.id("#000001")
    property string cancelText: tr.id("#000002")

    // 破坏性操作语义标记：仅标识用途。
    // 视觉上确认按钮**保持品牌橙**（D-99 用户拍板），不为 danger 另造红色按钮。
    property bool danger: false

    signal confirmed()
    signal cancelled()

    // 上次关闭的"决定"："" = 未决（Esc / 外部关闭 → 按取消处理）
    property string _decision: ""

    function accept() { dialog._decision = "ok"; dialog.close() }
    function reject() { dialog._decision = "cancel"; dialog.close() }

    modal: true
    padding: theme.spaceXl
    closePolicy: Popup.CloseOnEscape
    parent: Overlay.overlay
    anchors.centerIn: Overlay.overlay

    width: 360
    // 高度由内容自然累加（旧写法 +40 与 Column padding 叠加导致底部空一大块）
    height: body.implicitHeight + dialog.topPadding + dialog.bottomPadding

    background: Rectangle {
        radius: theme.radiusCardSpec
        color: theme.surfaceCard
        border.width: theme.borderWidthCard
        border.color: theme.borderCard
    }

    contentItem: ColumnLayout {
        id: body
        spacing: theme.spaceMd

        Text {
            Layout.fillWidth: true
            text: dialog.title
            font.pixelSize: theme.fontSectionSpec
            font.weight: Font.Medium
            color: theme.inkPrimary
            wrapMode: Text.Wrap
        }

        Text {
            Layout.fillWidth: true
            text: dialog.message
            font.pixelSize: theme.fontBodySpec
            color: theme.inkSecondary
            wrapMode: Text.Wrap
            lineHeight: theme.lineHeightBody
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: theme.spaceXs
            spacing: theme.spaceSm

            Item { Layout.fillWidth: true }

            SecondaryButton {
                objectName: (dialog.objectName.length > 0 ? dialog.objectName : "confirmDialog") + "Cancel"
                Layout.preferredWidth: 88
                text: dialog.cancelText
                onClicked: dialog.reject()
            }
            PrimaryButton {
                objectName: (dialog.objectName.length > 0 ? dialog.objectName : "confirmDialog") + "Ok"
                Layout.preferredWidth: 88
                text: dialog.confirmText
                onClicked: dialog.accept()
            }
        }
    }

    onClosed: {
        var d = _decision
        _decision = ""
        if (d === "ok") dialog.confirmed()
        else dialog.cancelled()
    }
}
