import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// 全网搜索服务卡片（D-109 / T-992）。
//
// 用户拍板：「既然是免费的搜索服务」——接入免费全网搜索（每月 1500 次免费额度），
// 不给链接也能直接说「搜一下某事」查全网实时信息。
//
// 本卡片只管两件事：① 搜索 API Key（只进凭据管理器，不显值，失焦即存）；
// ② 搜索服务地址（可配，默认内置；失焦即存 + 恢复默认）。
// 交互与 AI 模型卡片/本地路径卡片同口径：失焦即自动保存，无需「保存」按钮。
//
// 本卡片只做视图与绑定（R8）：Key 读写走 webRead 的 Q_INVOKABLE（saveSearchKey/
// searchKeySet），地址读写走 petSettings（webSearchEndpoint/setWebSearchEndpoint）。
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
            text: qsTr("全网搜索")
            font.pixelSize: theme.fontSectionSpec
            font.weight: Font.Medium
            color: theme.inkPrimary
        }
        Text {
            width: parent.width
            text: qsTr("不给链接也能搜全网实时信息（新闻/天气/价格等），每月 1500 次免费额度。填一次搜索服务的 API Key 即可，Key 只存本机凭据管理器，不会明文落盘。")
            font.pixelSize: theme.fontCaptionSpec
            color: theme.inkSecondary
            wrapMode: Text.Wrap
            lineHeight: 1.4
        }

        // ---- API Key（密码框，失焦即存，不显值）----
        RowLayout {
            width: parent.width
            spacing: theme.spaceSm

            Text {
                Layout.preferredWidth: 84
                text: qsTr("API Key")
                font.pixelSize: theme.fontOption
                color: theme.inkSecondary
            }
            FormField {
                id: keyField
                objectName: "setSearchKey"
                Layout.fillWidth: true
                echoMode: TextInput.Password
                placeholderText: (typeof webRead !== "undefined" && webRead && webRead.searchKeySet())
                                 ? qsTr("已配置（输入新值可覆盖）") : qsTr("填入搜索服务的 API Key")
                onEditingFinished: {
                    if (typeof webRead !== "undefined" && webRead && keyField.text.length > 0) {
                        webRead.saveSearchKey(keyField.text)
                        keyField.text = ""
                    }
                }
            }
            TextButton {
                objectName: "clearSearchKey"
                text: qsTr("清除")
                neutral: true
                visible: typeof webRead !== "undefined" && webRead && webRead.searchKeySet()
                onClicked: if (typeof webRead !== "undefined" && webRead) webRead.saveSearchKey("")
            }
        }

        // ---- 搜索服务地址（可配，失焦即存 + 恢复默认）----
        RowLayout {
            width: parent.width
            spacing: theme.spaceSm

            Text {
                Layout.preferredWidth: 84
                text: qsTr("服务地址")
                font.pixelSize: theme.fontOption
                color: theme.inkSecondary
            }
            FormField {
                id: endpointField
                objectName: "setSearchEndpoint"
                Layout.fillWidth: true
                placeholderText: qsTr("默认搜索服务地址")
                text: petSettings ? petSettings.webSearchEndpoint : ""
                onTextChanged: if (!activeFocus) cursorPosition = 0
                onEditingFinished: if (petSettings) petSettings.setWebSearchEndpoint(endpointField.text)
            }
            TextButton {
                objectName: "resetSearchEndpoint"
                text: qsTr("恢复默认")
                neutral: true
                onClicked: {
                    if (petSettings) {
                        petSettings.setWebSearchEndpoint("")
                        endpointField.text = petSettings.webSearchEndpoint
                    }
                }
            }
        }
        Text {
            width: parent.width
            text: qsTr("一般不用改服务地址。只有换用其它搜索服务时才填它的接口地址（需兼容相同的请求格式）。")
            font.pixelSize: theme.fontHint
            color: theme.inkTertiary
            wrapMode: Text.Wrap
            lineHeight: 1.4
        }
    }
}