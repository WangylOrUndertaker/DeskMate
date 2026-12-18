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
            text: qsTr("站点令牌")
            font.pixelSize: theme.fontSectionSpec
            font.weight: Font.Medium
            color: theme.inkPrimary
        }
        Text {
            width: parent.width
            text: qsTr("有些网页要登录才能看。给那个域名配一个令牌，AI 就能带着令牌去读。可以配多个域名，令牌只存本机凭据管理器，不会明文落盘。")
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
                                  + (petSettings.webTokenAccess(modelData) === "write" ? qsTr("只写") : qsTr("只读"))
                                  + (petSettings.webApiTemplate(modelData).length > 0 ? qsTr(" · 已配API模板") : "")
                                  + (petSettings.webTokenAccess(modelData) !== "write"
                                     ? (petSettings.webSearchTemplate(modelData).length > 0 ? qsTr(" · 自定义检索模板") : qsTr(" · 可搜索"))
                                     : "")
                            font.pixelSize: theme.fontHint
                            color: theme.inkTertiary
                            elide: Text.ElideRight
                        }
                    }
                    TextButton {
                        objectName: "webTokenRemove"
                        text: qsTr("移除")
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
            text: qsTr("还没配令牌。需要登录的站点，在下方添加。")
            font.pixelSize: theme.fontHint
            color: theme.inkTertiary
        }

        // ---- 添加令牌表单 ----
        Text {
            width: parent.width
            text: qsTr("添加令牌")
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
                placeholderText: qsTr("域名，如 wiki.example.com")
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
                model: [qsTr("只读"), qsTr("只写")]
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
                placeholderText: qsTr("令牌内容（保存后清空显示）")
            }
            SecondaryButton {
                objectName: "webTokenSave"
                text: qsTr("添加")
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
            text: advanced.open ? qsTr("收起高级选项 ▲") : qsTr("高级选项：API 模板 ▼")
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
                text: qsTr("什么时候需要它？多数站点不用管。只有当「配了令牌还是读不到、提示要登录」时才需要——因为有些站点的令牌只对它的 API 接口生效，直接抓网页会被挡。这时填一个模板，告诉程序「把这个网页地址换成对应的 API 地址去读」。")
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
                    placeholderText: qsTr("域名")
                }
                FormField {
                    id: apiTpl
                    objectName: "webApiTemplate"
                    Layout.fillWidth: true
                    placeholderText: qsTr("{scheme}://{host}/rest/api/…")
                }
                SecondaryButton {
                    objectName: "webApiSave"
                    text: qsTr("保存")
                    enabled: apiHost.text.trim().length > 0
                    onClicked: {
                        if (petSettings) petSettings.setWebApiTemplate(apiHost.text.trim(), apiTpl.text)
                    }
                }
            }
            Text {
                width: parent.width
                text: qsTr("模板里用占位符代表网页地址的各部分：{scheme}=http/https，{host}=域名，{path}=路径，{seg:N}=路径第N段，{title}=末段标题。例：{scheme}://{host}/rest/api/content?spaceKey={seg:1}&title={title}。留空保存=清除该域模板。")
                font.pixelSize: theme.fontHint
                color: theme.inkTertiary
                wrapMode: Text.Wrap
                lineHeight: 1.4
            }

            // ---- 检索模板（D-108；D-109 默认化）：配只读令牌即可搜，模板可选覆盖 ----
            Text {
                width: parent.width
                text: qsTr("检索模板（可选）：配了只读令牌，AI 默认就能按关键词在这个站点里搜文档，不用你每次贴链接，也不用填模板。只有特殊站点（搜索接口地址不一样）才需要在这里填该站搜索接口地址覆盖默认，用 {query} 代表搜索词。例：{scheme}://{host}/rest/api/search?cql={query}。留空保存=恢复默认。")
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
                    placeholderText: qsTr("域名")
                }
                FormField {
                    id: searchTpl
                    objectName: "webSearchTemplate"
                    Layout.fillWidth: true
                    placeholderText: qsTr("{scheme}://{host}/…?q={query}")
                }
                SecondaryButton {
                    objectName: "webSearchSave"
                    text: qsTr("保存")
                    enabled: searchHost.text.trim().length > 0
                    onClicked: {
                        if (petSettings) petSettings.setWebSearchTemplate(searchHost.text.trim(), searchTpl.text)
                    }
                }
            }
        }
    }
}
