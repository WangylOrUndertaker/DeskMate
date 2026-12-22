import QtQuick 2.15
import QtQuick.Layouts 1.15

Item {
    id: row

    ThemeTokens { id: theme }

    property string title: ""
    property string desc: ""
    property string valueText: ""
    property string actionText: ""
    property bool showSwitch: false
    property bool switchChecked: false
    property string switchObjectName: ""
    property bool showDivider: true
    property bool highlighted: false

    signal actionClicked()
    signal switchToggled(bool on)

    implicitHeight: Math.max(48, body.implicitHeight + theme.spaceMd * 2)
    width: parent ? parent.width : 0

    Rectangle {
        anchors.fill: parent
        color: row.highlighted ? theme.accentSoft : "transparent"
        radius: theme.radiusControlSpec
    }

    RowLayout {
        id: body
        x: theme.spaceMd
        y: theme.spaceMd
        width: parent.width - theme.spaceMd * 2
        spacing: theme.spaceMd

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Text {
                Layout.fillWidth: true
                text: row.title
                font.pixelSize: theme.fontBodySpec
                font.weight: Font.Medium
                color: theme.inkPrimary
                elide: Text.ElideRight
            }
            Text {
                Layout.fillWidth: true
                visible: row.desc.length > 0
                text: row.desc
                font.pixelSize: theme.fontCaptionSpec
                color: theme.inkSecondary
                wrapMode: Text.Wrap
                lineHeight: theme.lineHeightBody
            }
        }

        Text {
            visible: row.valueText.length > 0 && !row.showSwitch
            Layout.maximumWidth: 260
            text: row.valueText
            font.pixelSize: theme.fontBodySpec
            color: theme.inkSecondary
            elide: Text.ElideMiddle
            horizontalAlignment: Text.AlignRight
        }

        TextButton {
            visible: row.actionText.length > 0 && !row.showSwitch
            text: row.actionText
            onClicked: row.actionClicked()
        }

        ToggleSwitch {
            objectName: row.switchObjectName
            visible: row.showSwitch
            checked: row.switchChecked
            onToggled: row.switchToggled(checked)
        }
    }

    Rectangle {
        visible: row.showDivider
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.leftMargin: theme.spaceMd
        anchors.rightMargin: theme.spaceMd
        height: 1
        color: theme.borderCard
    }
}