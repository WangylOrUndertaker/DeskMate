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

    // 修「选完路径又跳回默认」：输入框不再实时绑定 petSettings.saveDir。
    // 异步迁移期间 saveDir 仍是旧值，任何 settingsChanged 都会把绑定拉回
    // 旧值（默认锚点），失焦还会把拉回的旧值当新路径再迁一次。改为：
    // 初始值一次性写入 + 迁移完成（saveDirChanged）显式写回 + 用户输入优先。
    Component.onCompleted: {
        saveField.text = petSettings ? petSettings.saveDir : ""
        ruleField.text = petSettings ? petSettings.ruleDir : ""
    }
    Connections {
        target: petSettings
        function onSaveDirChanged(moved) { saveField.text = petSettings.saveDir }
    }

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
            text: tr.id("#000024")
            font.pixelSize: theme.fontSectionSpec
            font.weight: Font.Medium
            color: theme.inkPrimary
        }
        Text {
            width: parent.width
            text: tr.id("#000025")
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
                text: tr.id("#000026")
                font.pixelSize: theme.fontOption
                color: theme.inkSecondary
            }
            FormField {
                id: saveField
                objectName: "setSaveDir"
                Layout.fillWidth: true
                placeholderText: tr.id("#000027").arg(petSettings ? petSettings.defaultSaveDir() : "")
                onTextChanged: if (!activeFocus) cursorPosition = 0
                // 空串不触发迁移（恢复默认走专用按钮），防失焦把空值当新路径
                onEditingFinished: if (petSettings && saveField.text.trim().length > 0) petSettings.setSaveDirAsync(saveField.text)
                // 兜底：按钮抢焦时 editingFinished 可能不触发，失焦即提交（async 内部去重）
                onActiveFocusChanged: if (!activeFocus && petSettings && text.trim().length > 0) petSettings.setSaveDirAsync(text)
            }
            // D-105：选择按钮（系统文件夹对话框，免手输）。取消返回空串=不改配置。
            SecondaryButton {
                objectName: "saveDirPick"
                text: tr.id("#000028")
                onClicked: {
                    if (typeof systemDialog === "undefined" || systemDialog === null || !petSettings) return
                    var p = systemDialog.pickFolder(saveField.text)
                    if (p && p.length > 0) {
                        // 直接提交迁移——不依赖失焦触发（字段未持焦时
                        // focus=false 不产生 editingFinished，会漏迁）。
                        petSettings.setSaveDirAsync(p)
                        saveField.text = p
                    }
                }
            }
            TextButton {
                objectName: "saveDirReset"
                text: tr.id("#000029")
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
                text: tr.id("#000030")
                font.pixelSize: theme.fontOption
                color: theme.inkSecondary
            }
            FormField {
                id: ruleField
                objectName: "setRuleDir"
                Layout.fillWidth: true
                placeholderText: tr.id("#000027").arg(petSettings ? petSettings.defaultRuleDir() : "")
                onTextChanged: if (!activeFocus) cursorPosition = 0
                onEditingFinished: if (petSettings) petSettings.setRuleDir(ruleField.text)
            }
            // D-105：选择按钮（系统文件夹对话框，免手输）。取消返回空串=不改配置。
            SecondaryButton {
                objectName: "ruleDirPick"
                text: tr.id("#000028")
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
                text: tr.id("#000029")
                neutral: true
                onClicked: {
                    if (petSettings) petSettings.setRuleDir("")
                    ruleField.text = petSettings ? petSettings.ruleDir : ""
                }
            }
        }

        Text {
            width: parent.width
            text: tr.id("#000031")
            font.pixelSize: theme.fontHint
            color: theme.inkTertiary
            wrapMode: Text.Wrap
        }
    }
}
