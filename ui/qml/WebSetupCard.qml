import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// 网页白名单卡片（D-101 / T-984，D-104 重构）。
//
// D-104 用户拍板：
//   · 去掉"允许联网"总开关——**白名单里自己配的域名，任何时候都能访问**，配了就是允许；
//   · "允许全网"开关移到对话页按钮（点一下开/关，默认关，hover 提示"联网"），本卡片不再放；
//   · 本卡片只管两件事：① 网页白名单（恒可访问）② 全网模式的每日上限。
//
// 本卡片只做视图与绑定（R8）：状态读写全走 petSettings 的 Q_INVOKABLE。
// 样式全走 ThemeTokens（R1/R2），输入框 selectByMouse（R10）。
Rectangle {
    id: card

    ThemeTokens { id: theme }

    implicitHeight: col.implicitHeight + theme.cardPadding * 2
    radius: theme.radiusCardSpec
    color: theme.surfaceCard
    border.width: theme.borderWidthCard
    border.color: theme.borderCard

    // 白名单编辑态：多行文本，一行一条；失焦即存（与 AI 卡片同口径）
    function allowlistText() {
        if (!petSettings) return ""
        return petSettings.webAllowlist().join("\n")
    }
    function saveAllowlist(text) {
        if (!petSettings) return
        var lines = text.split("\n")
        var out = []
        for (var i = 0; i < lines.length; i++) {
            var t = lines[i].trim()
            if (t.length > 0) out.push(t)
        }
        petSettings.setWebAllowlist(out)
    }

    Column {
        id: col
        x: theme.cardPadding
        y: theme.cardPadding
        width: parent.width - theme.cardPadding * 2
        spacing: theme.spaceSm

        Text {
            width: parent.width
            text: qsTr("网页白名单")
            font.pixelSize: theme.fontSectionSpec
            font.weight: Font.Medium
            color: theme.inkPrimary
        }
        Text {
            width: parent.width
            text: qsTr("这里列出的域名随时可以读取，不需要任何开关。把链接发给 AI，它直接抓正文分析。")
            font.pixelSize: theme.fontCaptionSpec
            color: theme.inkSecondary
            wrapMode: Text.Wrap
            lineHeight: 1.4
        }

        // 白名单（多行，一行一条）
        TextArea {
            id: allowlistArea
            objectName: "setWebAllowlist"
            width: parent.width
            height: 88
            selectByMouse: true
            wrapMode: TextEdit.Wrap
            font.pixelSize: theme.fontOption
            color: theme.fieldText
            placeholderText: qsTr("wiki.example.com\ngit.example.com/wiki/")
            placeholderTextColor: theme.fieldPlaceholder
            text: card.allowlistText()
            onEditingFinished: card.saveAllowlist(text)
            background: Rectangle {
                radius: theme.radiusSmall
                color: theme.fieldBg
                border.width: allowlistArea.activeFocus ? 1.6 : 1
                border.color: allowlistArea.activeFocus ? theme.fieldBorderFocus : theme.fieldBorder
            }
        }
        Text {
            width: parent.width
            text: qsTr("一行一条，支持 host、host/路径前缀、*.host 通配子域；白名单内不限次数。")
            font.pixelSize: theme.fontHint
            color: theme.inkTertiary
            wrapMode: Text.Wrap
        }

        // 全网模式说明 + 每日上限（开关在对话页按钮，这里只调上限）
        Rectangle {
            width: parent.width
            height: netCol.implicitHeight + theme.spaceSm * 2
            radius: theme.radiusSmall
            color: theme.hintWarnBg
            border.width: 1
            border.color: theme.hintWarnBorder

            Column {
                id: netCol
                x: theme.spaceSm
                y: theme.spaceSm
                width: parent.width - theme.spaceSm * 2
                spacing: theme.spaceXs

                Text {
                    width: parent.width
                    text: qsTr("想读白名单外的网页？点对话页输入框内的联网按钮开启全网（默认关）。")
                    font.pixelSize: theme.fontCaptionSpec
                    color: theme.hintWarnText
                    wrapMode: Text.Wrap
                }
                RowLayout {
                    width: parent.width
                    spacing: theme.spaceSm
                    Text {
                        Layout.preferredWidth: 84
                        text: qsTr("每日上限")
                        font.pixelSize: theme.fontOption
                        color: theme.hintWarnText
                    }
                    FormField {
                        id: limitField
                        objectName: "setWebDailyLimit"
                        Layout.preferredWidth: 90
                        text: petSettings ? String(petSettings.webDailyLimit()) : "20"
                        validator: IntValidator { bottom: 1; top: 500 }
                        onEditingFinished: {
                            if (!petSettings) return
                            var n = parseInt(text)
                            if (!isNaN(n)) petSettings.setWebDailyLimit(n)
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        text: petSettings ? qsTr("今日已用 %1 次（仅全网计数，白名单不限）").arg(petSettings.webUsedToday())
                                          : ""
                        font.pixelSize: theme.fontCaptionSpec
                        color: theme.hintWarnText
                        wrapMode: Text.Wrap
                    }
                }
            }
        }
    }
}
