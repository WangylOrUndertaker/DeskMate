import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// 联网查询卡片（D-101 / T-984）。
//
// 用户拍板：联网开关**默认关**（数据外发）；白名单可配多条（host 或 host/path
// 前缀，如 wiki.example.com/wiki/）；全网模式独立开关默认关 + 每日上限；
// 站点令牌（需登录的站点）按域名配置，令牌只存凭据管理器。
//
// 本卡片只做视图与绑定（R8）：全部状态读写走 petSettings 的 Q_INVOKABLE，
// 令牌本体经 conversation 侧的凭据接口（web-token-set 命令通道同款逻辑在 C++）。
// 样式全走 ThemeTokens（R1/R2），输入框 selectByMouse（R10，FormField 自带）。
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
            text: qsTr("联网查询")
            font.pixelSize: theme.fontSectionSpec
            font.weight: Font.Medium
            color: theme.inkPrimary
        }
        Text {
            width: parent.width
            text: qsTr("给一个链接，直接读网页内容交给 AI 分析。默认关闭；开启后仅允许白名单内的域名。")
            font.pixelSize: theme.fontCaptionSpec
            color: theme.inkSecondary
            wrapMode: Text.Wrap
            lineHeight: 1.4
        }

        // 总开关
        RowLayout {
            width: parent.width
            spacing: 10
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text {
                    text: qsTr("允许联网")
                    font.pixelSize: theme.fontOption
                    color: theme.inkPrimary
                }
                Text {
                    Layout.fillWidth: true
                    text: qsTr("关闭时任何网页都不会被抓取")
                    font.pixelSize: theme.fontCaptionSpec
                    color: theme.inkSecondary
                    wrapMode: Text.Wrap
                }
            }
            ToggleSwitch {
                objectName: "setWebEnabled"
                Layout.alignment: Qt.AlignVCenter
                checked: petSettings ? petSettings.webEnabled() : false
                onToggled: if (petSettings) petSettings.setWebEnabled(checked)
            }
        }

        // 白名单（多行，一行一条）
        Text {
            width: parent.width
            text: qsTr("允许访问的域名（一行一条，可带路径前缀）")
            font.pixelSize: theme.fontOption
            color: theme.inkSecondary
        }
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
            text: qsTr("支持 host、host/路径前缀、*.host 通配子域；白名单内不限制次数。")
            font.pixelSize: theme.fontHint
            color: theme.inkTertiary
            wrapMode: Text.Wrap
        }

        // 全网模式 + 每日上限
        RowLayout {
            width: parent.width
            spacing: 10
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text {
                    text: qsTr("允许全网")
                    font.pixelSize: theme.fontOption
                    color: theme.inkPrimary
                }
                Text {
                    Layout.fillWidth: true
                    text: qsTr("白名单外的域名也可抓取，受每日次数上限约束")
                    font.pixelSize: theme.fontCaptionSpec
                    color: theme.inkSecondary
                    wrapMode: Text.Wrap
                }
            }
            ToggleSwitch {
                objectName: "setWebOpenNet"
                Layout.alignment: Qt.AlignVCenter
                checked: petSettings ? petSettings.webOpenNet() : false
                onToggled: if (petSettings) petSettings.setWebOpenNet(checked)
            }
        }
        RowLayout {
            width: parent.width
            spacing: theme.spaceSm
            Text {
                Layout.preferredWidth: 84
                text: qsTr("每日上限")
                font.pixelSize: theme.fontOption
                color: theme.inkSecondary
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
                text: petSettings ? qsTr("今日已用 %1 次（仅全网计数）").arg(petSettings.webUsedToday())
                                  : ""
                font.pixelSize: theme.fontCaptionSpec
                color: theme.inkTertiary
                wrapMode: Text.Wrap
            }
        }

        // ---- 站点令牌（需登录站点）----
        Text {
            width: parent.width
            text: qsTr("站点访问令牌（可选）")
            font.pixelSize: theme.fontOption
            color: theme.inkSecondary
        }
        Text {
            width: parent.width
            text: qsTr("需要登录的站点配一个令牌即可读取。令牌只存 Windows 凭据管理器，不落明文；用途分只读/只写，抓取只用只读令牌。")
            font.pixelSize: theme.fontHint
            color: theme.inkTertiary
            wrapMode: Text.Wrap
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
                Layout.preferredWidth: 140
                model: ["bearer", "token", "private-token", "basic", "cookie"]
                font.pixelSize: theme.fontOption
            }
            ComboBox {
                id: tokenAccess
                objectName: "webTokenAccess"
                Layout.preferredWidth: 90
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
                text: qsTr("保存令牌")
                enabled: tokenHost.text.trim().length > 0 && tokenValue.text.length > 0
                onClicked: {
                    if (typeof webRead === "undefined" || webRead === null) return
                    webRead.saveWebToken(tokenHost.text.trim(),
                                              tokenScheme.currentText,
                                              tokenValue.text,
                                              tokenAccess.currentIndex === 1 ? "write" : "read")
                    tokenValue.text = ""
                }
            }
        }
        // 站点 API 模板（可选）：令牌只对 API 生效的站点，用户自配 URL 映射
        Text {
            width: parent.width
            text: qsTr("站点 API 模板（可选，令牌只对 API 生效时用）")
            font.pixelSize: theme.fontOption
            color: theme.inkSecondary
        }
        RowLayout {
            width: parent.width
            spacing: theme.spaceSm
            FormField {
                id: apiHost
                objectName: "webApiHost"
                Layout.preferredWidth: 160
                placeholderText: qsTr("域名")
            }
            FormField {
                id: apiTpl
                objectName: "webApiTemplate"
                Layout.fillWidth: true
                placeholderText: qsTr("{scheme}://{host}/rest/api/…（占位符 {path} {seg:N} {title}）")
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
            text: qsTr("留空保存=清除该域模板。占位符：{scheme} {host} {path} {query} {seg:N}（路径第N段）{title}（末段标题）。")
            font.pixelSize: theme.fontHint
            color: theme.inkTertiary
            wrapMode: Text.Wrap
        }

        // 已配令牌的域名列表（只显 host 与方式，不显令牌）
        Repeater {
            model: petSettings ? Object.keys(petSettings.webTokenHosts()) : []
            delegate: RowLayout {
                width: col.width
                spacing: theme.spaceSm
                Text {
                    Layout.fillWidth: true
                    text: modelData + "（" + petSettings.webTokenScheme(modelData) + " · " + (petSettings.webTokenAccess(modelData) === "write" ? qsTr("只写") : qsTr("只读")) + "）"
                    font.pixelSize: theme.fontCaptionSpec
                    color: theme.inkSecondary
                    elide: Text.ElideRight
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
}
