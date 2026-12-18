import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// 站点令牌卡片（D-101 / T-984，D-104 重构：从联网卡片拆出，多条目清晰化）。
//
// D-104 用户反馈："这部分乱乱的不知道该怎么做""令牌支持添加多个""api模板是干什么的我都不知道"。
// 因此本卡片：
//   · 令牌**列表化**：已配的令牌一行一条（域名+方式+用途+移除），添加表单在下方，可加多个；
//   · API 模板**折叠进高级选项**，默认收起，并用大白话解释用途 + 给示例，不再吓人。
//
// 令牌本体只存 Windows 凭据管理器（R7 不落明文）；本卡片只显域名/方式/用途，不显令牌值。
// 样式全走 ThemeTokens（R1/R2），输入框 selectByMouse（R10，FormField 自带）。
Rectangle {
    id: card

    ThemeTokens { id: theme }

    implicitHeight: col.implicitHeight + theme.cardPadding * 2
    radius: theme.radiusCardSpec
    color: theme.surfaceCard
    border.width: theme.borderWidthCard
    border.color: theme.borderCard

    // 已配令牌的域名列表（host → scheme 元数据）
    function tokenHosts() {
        if (!petSettings) return []
        return Object.keys(petSettings.webTokenHosts())
    }

    Column {
        id: col
        x: theme.cardPadding
        y: theme.cardPadding
        width: parent.width - theme.cardPadding * 2
        spacing: theme.spaceSm

        Text {
            width: parent.width
            text: tr.id("#000046")
            font.pixelSize: theme.fontSectionSpec
            font.weight: Font.Medium
            color: theme.inkPrimary
        }
        Text {
            width: parent.width
            text: tr.id("#000047")
            font.pixelSize: theme.fontCaptionSpec
            color: theme.inkSecondary
            wrapMode: Text.Wrap
            lineHeight: 1.4
        }

        // ---- 已配令牌列表（一行一条，可移除）----
        Repeater {
            model: card.tokenHosts()
            delegate: Rectangle {
                width: col.width
                height: tokenRow.implicitHeight + theme.spaceSm
                radius: theme.radiusSmall
                color: theme.fieldBg
                border.width: 1
                border.color: theme.fieldBorder

                RowLayout {
                    id: tokenRow
                    x: theme.spaceSm
                    y: theme.spaceSm / 2
                    width: parent.width - theme.spaceSm * 2
                    spacing: theme.spaceSm

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            Layout.fillWidth: true
                            text: modelData
                            font.pixelSize: theme.fontOption
                            color: theme.inkPrimary
                            elide: Text.ElideRight
                        }
                        Text {
                            Layout.fillWidth: true
                            text: petSettings.webTokenScheme(modelData) + " · "
                                  + (petSettings.webTokenAccess(modelData) === "write" ? tr.id("#000048") : tr.id("#000049"))
                                  + (petSettings.webApiTemplate(modelData).length > 0 ? tr.id("#000050") : "")
                                  + (petSettings.webTokenAccess(modelData) !== "write"
                                     ? (petSettings.webSearchTemplate(modelData).length > 0 ? tr.id("#000051") : tr.id("#000052"))
                                     : "")
                            font.pixelSize: theme.fontHint
                            color: theme.inkTertiary
                            elide: Text.ElideRight
                        }
                    }
                    TextButton {
                        objectName: "webTokenRemove"
                        text: tr.id("#000053")
                        onClicked: {
                            if (typeof webRead !== "undefined" && webRead !== null)
                                webRead.removeWebToken(modelData)
                        }
                    }
                }
            }
        }
        Text {
            width: parent.width
            visible: card.tokenHosts().length === 0
            text: tr.id("#000054")
            font.pixelSize: theme.fontHint
            color: theme.inkTertiary
        }

        // ---- 添加令牌表单 ----
        Text {
            width: parent.width
            text: tr.id("#000055")
            font.pixelSize: theme.fontOption
            color: theme.inkSecondary
        }
        RowLayout {
            width: parent.width
            spacing: theme.spaceSm
            FormField {
                id: tokenHost
                objectName: "webTokenHost"
                Layout.fillWidth: true
                placeholderText: tr.id("#000056")
            }
            ComboBox {
                id: tokenScheme
                objectName: "webTokenScheme"
                Layout.preferredWidth: 130
                model: ["bearer", "token", "private-token", "basic", "cookie"]
                font.pixelSize: theme.fontOption
            }
            ComboBox {
                id: tokenAccess
                objectName: "webTokenAccess"
                Layout.preferredWidth: 80
                model: [tr.id("#000049"), tr.id("#000048")]
                font.pixelSize: theme.fontOption
            }
        }
        RowLayout {
            width: parent.width
            spacing: theme.spaceSm
            FormField {
                id: tokenValue
                objectName: "webTokenValue"
                Layout.fillWidth: true
                echoMode: TextInput.Password
                placeholderText: tr.id("#000057")
            }
            SecondaryButton {
                objectName: "webTokenSave"
                text: tr.id("#000058")
                enabled: tokenHost.text.trim().length > 0 && tokenValue.text.length > 0
                onClicked: {
                    if (typeof webRead === "undefined" || webRead === null) return
                    webRead.saveWebToken(tokenHost.text.trim(),
                                         tokenScheme.currentText,
                                         tokenValue.text,
                                         tokenAccess.currentIndex === 1 ? "write" : "read")
                    tokenValue.text = ""
                    tokenHost.text = ""
                }
            }
        }

        // ---- 高级选项：API 模板（默认折叠，大白话解释）----
        TextButton {
            objectName: "apiAdvancedToggle"
            text: advanced.open ? tr.id("#000059") : tr.id("#000060")
            onClicked: advanced.open = !advanced.open
        }
        Column {
            id: advanced
            property bool open: false
            visible: open
            width: parent.width
            spacing: theme.spaceSm

            Text {
                width: parent.width
                text: tr.id("#000061")
                font.pixelSize: theme.fontHint
                color: theme.inkTertiary
                wrapMode: Text.Wrap
                lineHeight: 1.4
            }
            RowLayout {
                width: parent.width
                spacing: theme.spaceSm
                FormField {
                    id: apiHost
                    objectName: "webApiHost"
                    Layout.preferredWidth: 150
                    placeholderText: tr.id("#000062")
                }
                FormField {
                    id: apiTpl
                    objectName: "webApiTemplate"
                    Layout.fillWidth: true
                    placeholderText: tr.id("#000456")
                }
                SecondaryButton {
                    objectName: "webApiSave"
                    text: tr.id("#000063")
                    enabled: apiHost.text.trim().length > 0
                    onClicked: {
                        if (petSettings) petSettings.setWebApiTemplate(apiHost.text.trim(), apiTpl.text)
                    }
                }
            }
            Text {
                width: parent.width
                text: tr.id("#000064")
                font.pixelSize: theme.fontHint
                color: theme.inkTertiary
                wrapMode: Text.Wrap
                lineHeight: 1.4
            }

            // ---- 检索模板（D-108；D-109 默认化）：配只读令牌即可搜，模板可选覆盖 ----
            Text {
                width: parent.width
                text: tr.id("#000065")
                font.pixelSize: theme.fontHint
                color: theme.inkTertiary
                wrapMode: Text.Wrap
                lineHeight: 1.4
            }
            RowLayout {
                width: parent.width
                spacing: theme.spaceSm
                FormField {
                    id: searchHost
                    objectName: "webSearchHost"
                    Layout.preferredWidth: 150
                    placeholderText: tr.id("#000062")
                }
                FormField {
                    id: searchTpl
                    objectName: "webSearchTemplate"
                    Layout.fillWidth: true
                    placeholderText: tr.id("#000457")
                }
                SecondaryButton {
                    objectName: "webSearchSave"
                    text: tr.id("#000063")
                    enabled: searchHost.text.trim().length > 0
                    onClicked: {
                        if (petSettings) petSettings.setWebSearchTemplate(searchHost.text.trim(), searchTpl.text)
                    }
                }
            }
        }
    }
}
