import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// 本地路径卡片（D-103 / T-986）。
//
// 用户拍板：「写入路径在设置页配置，交互方式参考现有缓存保存路径配置……
// 默认保存路径在 C:\Users\Admin\AppData\Local\DeskMate，没有目录就创建，
// 有目录就直接写入，但是这个目录需要支持修改。读取目录在
// C:\Users\Admin\AppData\Local\DeskMateRule，也支持配置。」
//
// 交互与 AI 模型卡片同口径（T-982 紧凑布局）：左标签 + 右输入框内联，
// **失焦即自动保存**（onEditingFinished 落盘，无需「保存」按钮）；
// 「恢复默认」文字按钮把该项清回默认值。
//
// 本卡片只做视图与绑定（R8）：路径读写全走 petSettings 的 Q_INVOKABLE，
// 默认值由 C++ SettingsStore::defaultSaveDir/defaultRuleDir 给出（单一事实源）。
// 样式全走 ThemeTokens（R1/R2），输入框 selectByMouse（R10，FormField 自带）。
Rectangle {
    id: card

    ThemeTokens { id: theme }

    implicitHeight: col.implicitHeight + theme.cardPadding * 2
    radius: theme.radiusCardSpec
    color: theme.surfaceCard
    border.width: theme.borderWidthCard
    border.color: theme.borderCard

    Column {
        id: col
        x: theme.cardPadding
        y: theme.cardPadding
        width: parent.width - theme.cardPadding * 2
        spacing: theme.spaceSm

        Text {
            width: parent.width
            text: qsTr("本地路径")
            font.pixelSize: theme.fontSectionSpec
            font.weight: Font.Medium
            color: theme.inkPrimary
        }
        Text {
            width: parent.width
            text: qsTr("保存路径：对话、待办、设置等所有数据的落盘目录（不存在会自动创建）。改路径后已有内容在后台自动迁到新目录（不卡界面），迁完旧路径内容清理，之后的新内容也存新目录。规则目录：工时等业务规则文件所在目录，按文件名匹配后读取解析。")
            font.pixelSize: theme.fontCaptionSpec
            color: theme.inkSecondary
            wrapMode: Text.Wrap
            lineHeight: 1.4
        }

        // 保存路径
        RowLayout {
            width: parent.width
            spacing: theme.spaceSm

            Text {
                Layout.preferredWidth: 84
                text: qsTr("保存路径")
                font.pixelSize: theme.fontOption
                color: theme.inkSecondary
            }
            FormField {
                id: saveField
                objectName: "setSaveDir"
                Layout.fillWidth: true
                placeholderText: qsTr("默认 %1").arg(petSettings ? petSettings.defaultSaveDir() : "")
                text: petSettings ? petSettings.saveDir : ""
                onTextChanged: if (!activeFocus) cursorPosition = 0
                onEditingFinished: if (petSettings) petSettings.setSaveDirAsync(saveField.text)
            }
            // D-105：选择按钮（系统文件夹对话框，免手输）。取消返回空串=不改配置。
            SecondaryButton {
                objectName: "saveDirPick"
                text: qsTr("选择")
                onClicked: {
                    if (typeof systemDialog === "undefined" || systemDialog === null || !petSettings) return
                    var p = systemDialog.pickFolder(saveField.text)
                    if (p && p.length > 0) {
                        petSettings.setSaveDirAsync(p)
                        saveField.text = p
                    }
                }
            }
            TextButton {
                objectName: "saveDirReset"
                text: qsTr("恢复默认")
                neutral: true
                onClicked: {
                    if (petSettings) petSettings.setSaveDirAsync("")
                    saveField.text = petSettings ? petSettings.defaultSaveDir() : ""
                }
            }
        }

        // 规则目录
        RowLayout {
            width: parent.width
            spacing: theme.spaceSm

            Text {
                Layout.preferredWidth: 84
                text: qsTr("规则目录")
                font.pixelSize: theme.fontOption
                color: theme.inkSecondary
            }
            FormField {
                id: ruleField
                objectName: "setRuleDir"
                Layout.fillWidth: true
                placeholderText: qsTr("默认 %1").arg(petSettings ? petSettings.defaultRuleDir() : "")
                text: petSettings ? petSettings.ruleDir : ""
                onTextChanged: if (!activeFocus) cursorPosition = 0
                onEditingFinished: if (petSettings) petSettings.setRuleDir(ruleField.text)
            }
            // D-105：选择按钮（系统文件夹对话框，免手输）。取消返回空串=不改配置。
            SecondaryButton {
                objectName: "ruleDirPick"
                text: qsTr("选择")
                onClicked: {
                    if (typeof systemDialog === "undefined" || systemDialog === null || !petSettings) return
                    var p = systemDialog.pickFolder(ruleField.text)
                    if (p && p.length > 0) {
                        petSettings.setRuleDir(p)
                        ruleField.text = p
                    }
                }
            }
            TextButton {
                objectName: "ruleDirReset"
                text: qsTr("恢复默认")
                neutral: true
                onClicked: {
                    if (petSettings) petSettings.setRuleDir("")
                    ruleField.text = petSettings ? petSettings.ruleDir : ""
                }
            }
        }

        Text {
            width: parent.width
            text: qsTr("改完即存。规则文件用文本格式，文件名含业务关键词（如「工时规则.txt」），对话里说「按规则算工时」即可匹配。")
            font.pixelSize: theme.fontHint
            color: theme.inkTertiary
            wrapMode: Text.Wrap
        }
    }
}
