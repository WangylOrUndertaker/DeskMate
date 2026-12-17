import QtQuick 2.15
import QtQuick.Layouts 1.15

// D-95 Ph3：/命令富 chip——命令词是"原子对象"，不是普通文本。
//
// 为什么需要它（P7）：旧版 pickSkill 把 "/读取文件 " 当普通文本填进 TextArea，
// 命令词可被误删半个字、无样式区分、无参数提示。富 chip 把命令词整体封装：
//   · 样式区分：accentSoft 底 + accent 字 + radiusSmall 圆角（走令牌，R1/R2）
//   · 原子删除：✕ 点击整体删；光标不可进入 chip 内部
//   · 缺参警示：missing=true 时描边变 warning
//   · 与普通文本边界：chip 外的参数区是普通 TextInput（R10 复制粘贴保持）
//
// 扩展：新命令=新 ToolSpec，chip 自动派生（title/params），编辑器零改动。
Rectangle {
    id: chip

    property string commandTitle: ""     // 命令显示名（如"读取文件"）
    property string commandName: ""      // 工具稳定名（如 read_file）
    property bool missing: false         // 缺必填参数 → warning 描边
    signal removeRequested()             // ✕ 点击 → 整体删除

    ThemeTokens { id: theme }

    implicitWidth: chipRow.implicitWidth + 16
    implicitHeight: 28
    radius: theme.radiusSmall
    color: theme.accentSoft
    border.width: missing ? 1.5 : 0
    border.color: missing ? theme.warning : "transparent"

    RowLayout {
        id: chipRow
        anchors.centerIn: parent
        spacing: 4

        Text {
            text: "/" + chip.commandTitle
            font.pixelSize: theme.fontBody
            font.bold: true
            color: theme.accent
        }
        // ✕ 整体删除（原子对象，不删半个字）
        Text {
            text: "✕"
            font.pixelSize: theme.fontHint
            color: theme.accent
            MouseArea {
                anchors.fill: parent
                anchors.margins: -4
                cursorShape: Qt.PointingHandCursor
                onClicked: chip.removeRequested()
            }
        }
    }
}
