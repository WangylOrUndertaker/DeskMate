import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

Popup {
    id: dlg

    ThemeTokens { id: theme }

    property string kind: ""
    property string title: ""
    property bool draftDirty: false
    property var host: null

    property string dUrl: ""
    property string dModel: ""
    property string dKey: ""
    property string dAppId: ""
    property string dAppSecret: ""
    property string dEndpoint: ""
    property string dSearchKey: ""
    property string dTokenHost: ""
    property string dTokenScheme: "bearer"
    property string dTokenAccess: "read"
    property string dTokenValue: ""
    property string dSaveDir: ""
    property string dRuleDir: ""
    property string dUserFilesDir: ""

    readonly property bool valid: {
        if (kind === "ai") return dUrl.trim().length > 0 && dModel.trim().length > 0
        if (kind === "feishu") return dAppId.trim().length > 0
        if (kind === "search") return dEndpoint.trim().length > 0
        if (kind === "token") return dTokenHost.trim().length > 0 && dTokenValue.length > 0
        if (kind === "saveDir") return dSaveDir.trim().length > 0
        if (kind === "ruleDir") return dRuleDir.trim().length > 0
        if (kind === "userFilesDir") return dUserFilesDir.trim().length > 0
        return false
    }

    function openFor(k) {
        kind = k
        draftDirty = false
        if (k === "ai") {
            title = tr.id("#000529")
            dUrl = conversation ? conversation.apiBaseUrl : ""
            dModel = conversation ? conversation.apiModel : ""
            dKey = ""
        } else if (k === "feishu") {
            title = tr.id("#000530")
            dAppId = feishu ? feishu.appId : ""
            dAppSecret = ""
        } else if (k === "search") {
            title = tr.id("#000531")
            dEndpoint = petSettings ? petSettings.webSearchEndpoint : ""
            dSearchKey = ""
        } else if (k === "token") {
            title = tr.id("#000532")
            dTokenHost = ""
            dTokenScheme = "bearer"
            dTokenAccess = "read"
            dTokenValue = ""
        } else if (k === "saveDir") {
            title = tr.id("#000533")
            dSaveDir = petSettings ? petSettings.saveDir : ""
        } else if (k === "ruleDir") {
            title = tr.id("#000534")
            dRuleDir = petSettings ? petSettings.ruleDir : ""
        } else if (k === "userFilesDir") {
            title = tr.id("#000561")
            dUserFilesDir = petSettings ? petSettings.userFilesDir : ""
        }
        open()
    }

    function setDraftForTest(field, value) {
        if (field === "url") dUrl = value
        else if (field === "model") dModel = value
        else if (field === "key") dKey = value
        else if (field === "appId") dAppId = value
        else if (field === "appSecret") dAppSecret = value
        else if (field === "endpoint") dEndpoint = value
        else if (field === "searchKey") dSearchKey = value
        else if (field === "tokenHost") dTokenHost = value
        else if (field === "tokenValue") dTokenValue = value
        else if (field === "saveDir") dSaveDir = value
        else if (field === "ruleDir") dRuleDir = value
        else if (field === "userFilesDir") dUserFilesDir = value
        else return false
        draftDirty = true
        return true
    }

    function saveForTest() {
        if (!valid) return false
        doSave()
        return true
    }

    function cancelForTest() {
        draftDirty = false
        close()
        return true
    }

    function doSave() {
        if (kind === "ai") {
            if (conversation) conversation.saveApiConfig(dUrl, dModel, dKey)
        } else if (kind === "feishu") {
            if (feishu && dAppId.trim().length > 0)
                feishu.saveAppCredentials(dAppId, dAppSecret)
        } else if (kind === "search") {
            if (petSettings) petSettings.setWebSearchEndpoint(dEndpoint)
            if (typeof webRead !== "undefined" && webRead && dSearchKey.length > 0)
                webRead.saveSearchKey(dSearchKey)
        } else if (kind === "token") {
            if (typeof webRead !== "undefined" && webRead)
                webRead.saveWebToken(dTokenHost.trim(), dTokenScheme, dTokenValue, dTokenAccess)
        } else if (kind === "saveDir") {
            if (petSettings) petSettings.setSaveDirAsync(dSaveDir)
        } else if (kind === "ruleDir") {
            if (petSettings) petSettings.setRuleDir(dRuleDir)
        } else if (kind === "userFilesDir") {
            if (petSettings) petSettings.setUserFilesDir(dUserFilesDir)
        }
        draftDirty = false
        close()
    }

    modal: true
    padding: theme.spaceXl
    closePolicy: Popup.CloseOnEscape
    parent: Overlay.overlay
    anchors.centerIn: Overlay.overlay
    width: 480
    height: Math.min(body.implicitHeight + dlg.topPadding + dlg.bottomPadding, 560)

    onClosed: draftDirty = false

    background: Rectangle {
        radius: theme.radiusCardSpec
        color: theme.surfaceCard
        border.width: theme.borderWidthCard
        border.color: theme.borderCard
    }

    contentItem: ColumnLayout {
        id: body
        spacing: theme.spaceMd

        RowLayout {
            Layout.fillWidth: true
            Text {
                Layout.fillWidth: true
                text: dlg.title
                font.pixelSize: theme.fontSectionSpec
                font.weight: Font.Medium
                color: theme.inkPrimary
            }
            IconButton {
                objectName: "settingsEditClose"
                icon: "close"
                onClicked: dlg.cancelForTest()
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: dlg.kind === "ai"
            spacing: theme.spaceSm
            RowLayout {
                Layout.fillWidth: true
                spacing: theme.spaceSm
                Text { Layout.preferredWidth: 84; text: tr.id("#000090"); font.pixelSize: theme.fontOption; color: theme.inkSecondary }
                FormField {
                    objectName: "setBaseUrl"
                    Layout.fillWidth: true
                    text: dlg.dUrl
                    placeholderText: tr.id("#000458")
                    onTextChanged: { dlg.dUrl = text; dlg.draftDirty = true }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: theme.spaceSm
                Text { Layout.preferredWidth: 84; text: tr.id("#000091"); font.pixelSize: theme.fontOption; color: theme.inkSecondary }
                FormField {
                    objectName: "setModel"
                    Layout.fillWidth: true
                    text: dlg.dModel
                    placeholderText: tr.id("#000092")
                    onTextChanged: { dlg.dModel = text; dlg.draftDirty = true }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: theme.spaceSm
                Text { Layout.preferredWidth: 84; text: tr.id("#000093"); font.pixelSize: theme.fontOption; color: theme.inkSecondary }
                FormField {
                    objectName: "setApiKey"
                    Layout.fillWidth: true
                    echoMode: TextInput.Password
                    text: dlg.dKey
                    placeholderText: conversation && conversation.apiKeySet ? tr.id("#000094") : tr.id("#000095")
                    onTextChanged: { dlg.dKey = text; dlg.draftDirty = true }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: theme.spaceSm
                PrimaryButton {
                    objectName: "setTestConnButton"
                    text: conversation && conversation.connChecking ? tr.id("#000096") : tr.id("#000097")
                    Layout.preferredWidth: 96
                    enabled: conversation !== null && conversation !== undefined && !conversation.connChecking
                    onClicked: if (conversation && !conversation.connChecking) conversation.checkModelConnection()
                }
                Text {
                    Layout.fillWidth: true
                    text: conversation ? conversation.connCheckText : ""
                    font.pixelSize: theme.fontCaptionSpec
                    color: theme.inkSecondary
                    wrapMode: Text.Wrap
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: dlg.kind === "feishu"
            spacing: theme.spaceSm
            RowLayout {
                Layout.fillWidth: true
                spacing: theme.spaceSm
                Text { Layout.preferredWidth: 84; text: "App ID"; font.pixelSize: theme.fontOption; color: theme.inkSecondary }
                FormField {
                    objectName: "feishuAppIdField"
                    Layout.fillWidth: true
                    text: dlg.dAppId
                    placeholderText: tr.id("#000012")
                    onTextChanged: { dlg.dAppId = text; dlg.draftDirty = true }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: theme.spaceSm
                Text { Layout.preferredWidth: 84; text: "App Secret"; font.pixelSize: theme.fontOption; color: theme.inkSecondary }
                FormField {
                    objectName: "feishuAppSecretField"
                    Layout.fillWidth: true
                    echoMode: TextInput.Password
                    text: dlg.dAppSecret
                    placeholderText: tr.id("#000013")
                    onTextChanged: { dlg.dAppSecret = text; dlg.draftDirty = true }
                }
            }
            Text {
                objectName: "feishuAppReadyText"
                Layout.fillWidth: true
                visible: feishu !== null && !feishu.appCredentialsReady
                text: tr.id("#000014")
                font.pixelSize: theme.fontCaptionSpec
                color: theme.hintWarnText
                wrapMode: Text.Wrap
            }
            Rectangle {
                Layout.fillWidth: true
                visible: feishu !== null
                implicitHeight: redirectRow.implicitHeight + 12
                radius: theme.radiusControlSpec
                color: theme.hintWarnBg
                border.width: theme.borderWidthCard
                border.color: theme.hintWarnBorder
                RowLayout {
                    id: redirectRow
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    spacing: 6
                    Text {
                        objectName: "feishuRedirectHint"
                        text: tr.id("#000015")
                        font.pixelSize: theme.fontCaptionSpec
                        color: theme.hintWarnText
                    }
                    TextEdit {
                        Layout.fillWidth: true
                        readOnly: true
                        selectByMouse: true
                        text: feishu !== null ? feishu.redirectUriHint : ""
                        font.pixelSize: theme.fontCaptionSpec
                        color: theme.inkPrimary
                        wrapMode: TextEdit.NoWrap
                        selectByKeyboard: true
                        activeFocusOnPress: false
                    }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: theme.spaceSm
                PrimaryButton {
                    objectName: "feishuConnectButton"
                    text: feishu !== null && feishu.connected ? tr.id("#000018")
                          : (feishu !== null && feishu.appCredentialsReady ? tr.id("#000019") : tr.id("#000020"))
                    enabled: feishu !== null && !feishu.connecting && !feishu.authorizing && feishu.appCredentialsReady
                    onClicked: if (feishu !== null) {
                        if (feishu.connected) feishu.connectFeishu()
                        else feishu.startAuthorization()
                    }
                }
                SecondaryButton {
                    objectName: "feishuDisconnectButton"
                    text: tr.id("#000021")
                    Layout.preferredWidth: 88
                    enabled: feishu !== null && (feishu.connected || feishu.connecting)
                    onClicked: if (feishu !== null) feishu.disconnectFeishu()
                }
            }
            Text {
                objectName: "feishuStateText"
                Layout.fillWidth: true
                text: feishu !== null ? feishu.stateText : tr.id("#000004")
                font.pixelSize: theme.fontCaptionSpec
                color: theme.inkSecondary
                wrapMode: Text.Wrap
            }
            Text {
                objectName: "feishuErrorText"
                Layout.fillWidth: true
                visible: text.length > 0
                text: feishu !== null ? feishu.lastError : ""
                font.pixelSize: theme.fontCaptionSpec
                color: theme.hintWarnText
                wrapMode: Text.Wrap
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: dlg.kind === "search"
            spacing: theme.spaceSm
            RowLayout {
                Layout.fillWidth: true
                spacing: theme.spaceSm
                Text { Layout.preferredWidth: 84; text: tr.id("#000043"); font.pixelSize: theme.fontOption; color: theme.inkSecondary }
                FormField {
                    objectName: "setSearchEndpoint"
                    Layout.fillWidth: true
                    text: dlg.dEndpoint
                    placeholderText: tr.id("#000044")
                    onTextChanged: { dlg.dEndpoint = text; dlg.draftDirty = true }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: theme.spaceSm
                Text { Layout.preferredWidth: 84; text: tr.id("#000455"); font.pixelSize: theme.fontOption; color: theme.inkSecondary }
                FormField {
                    objectName: "setSearchKey"
                    Layout.fillWidth: true
                    echoMode: TextInput.Password
                    text: dlg.dSearchKey
                    placeholderText: (typeof webRead !== "undefined" && webRead && webRead.searchKeySet()) ? tr.id("#000040") : tr.id("#000041")
                    onTextChanged: { dlg.dSearchKey = text; dlg.draftDirty = true }
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: dlg.kind === "token"
            spacing: theme.spaceSm
            RowLayout {
                Layout.fillWidth: true
                spacing: theme.spaceSm
                Text { Layout.preferredWidth: 84; text: tr.id("#000554"); font.pixelSize: theme.fontOption; color: theme.inkSecondary }
                FormField {
                    objectName: "webTokenHost"
                    Layout.fillWidth: true
                    text: dlg.dTokenHost
                    placeholderText: tr.id("#000056")
                    onTextChanged: { dlg.dTokenHost = text; dlg.draftDirty = true }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: theme.spaceSm
                Text { Layout.preferredWidth: 84; text: tr.id("#000552"); font.pixelSize: theme.fontOption; color: theme.inkSecondary }
                ComboBox {
                    objectName: "webTokenScheme"
                    Layout.fillWidth: true
                    model: ["bearer", "token", "private-token", "basic", "cookie"]
                    font.pixelSize: theme.fontOption
                    onActivated: { dlg.dTokenScheme = currentText; dlg.draftDirty = true }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: theme.spaceSm
                Text { Layout.preferredWidth: 84; text: tr.id("#000553"); font.pixelSize: theme.fontOption; color: theme.inkSecondary }
                ComboBox {
                    objectName: "webTokenAccess"
                    Layout.fillWidth: true
                    model: [tr.id("#000049"), tr.id("#000048")]
                    font.pixelSize: theme.fontOption
                    onActivated: { dlg.dTokenAccess = currentIndex === 1 ? "write" : "read"; dlg.draftDirty = true }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: theme.spaceSm
                Text { Layout.preferredWidth: 84; text: tr.id("#000551"); font.pixelSize: theme.fontOption; color: theme.inkSecondary }
                FormField {
                    objectName: "webTokenValue"
                    Layout.fillWidth: true
                    echoMode: TextInput.Password
                    text: dlg.dTokenValue
                    placeholderText: tr.id("#000057")
                    onTextChanged: { dlg.dTokenValue = text; dlg.draftDirty = true }
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            visible: dlg.kind === "saveDir" || dlg.kind === "ruleDir" || dlg.kind === "userFilesDir"
            spacing: theme.spaceSm
            RowLayout {
                Layout.fillWidth: true
                spacing: theme.spaceSm
                FormField {
                    objectName: dlg.kind === "saveDir" ? "setSaveDir"
                              : (dlg.kind === "userFilesDir" ? "setUserFilesDir" : "setRuleDir")
                    Layout.fillWidth: true
                    text: dlg.kind === "saveDir" ? dlg.dSaveDir
                        : (dlg.kind === "userFilesDir" ? dlg.dUserFilesDir : dlg.dRuleDir)
                    placeholderText: tr.id("#000027").arg(dlg.kind === "saveDir"
                        ? (petSettings ? petSettings.defaultSaveDir() : "")
                        : (dlg.kind === "userFilesDir"
                            ? (petSettings ? petSettings.defaultUserFilesDir() : "")
                            : (petSettings ? petSettings.defaultRuleDir() : "")))
                    onTextChanged: {
                        if (dlg.kind === "saveDir") dlg.dSaveDir = text
                        else if (dlg.kind === "userFilesDir") dlg.dUserFilesDir = text
                        else dlg.dRuleDir = text
                        dlg.draftDirty = true
                    }
                }
                SecondaryButton {
                    objectName: dlg.kind === "saveDir" ? "saveDirPick"
                              : (dlg.kind === "userFilesDir" ? "userFilesDirPick" : "ruleDirPick")
                    text: tr.id("#000028")
                    onClicked: {
                        if (typeof systemDialog === "undefined" || systemDialog === null) return
                        var cur = dlg.kind === "saveDir" ? dlg.dSaveDir
                                : (dlg.kind === "userFilesDir" ? dlg.dUserFilesDir : dlg.dRuleDir)
                        var p = systemDialog.pickFolder(cur)
                        if (p && p.length > 0) {
                            if (dlg.kind === "saveDir") dlg.dSaveDir = p
                            else if (dlg.kind === "userFilesDir") dlg.dUserFilesDir = p
                            else dlg.dRuleDir = p
                            dlg.draftDirty = true
                        }
                    }
                }
            }
            Text {
                Layout.fillWidth: true
                text: dlg.kind === "saveDir" ? tr.id("#000545")
                    : (dlg.kind === "userFilesDir" ? tr.id("#000560") : tr.id("#000546"))
                font.pixelSize: theme.fontHint
                color: theme.inkTertiary
                wrapMode: Text.Wrap
            }
        }

        Text {
            Layout.fillWidth: true
            visible: !dlg.valid && dlg.draftDirty
            text: tr.id("#000550")
            font.pixelSize: theme.fontCaptionSpec
            color: theme.hintWarnText
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: theme.spaceXs
            spacing: theme.spaceSm
            Item { Layout.fillWidth: true }
            SecondaryButton {
                objectName: "settingsEditCancel"
                Layout.preferredWidth: 88
                text: tr.id("#000002")
                onClicked: dlg.cancelForTest()
            }
            PrimaryButton {
                objectName: "settingsEditSave"
                Layout.preferredWidth: 88
                text: tr.id("#000501")
                enabled: dlg.valid
                onClicked: dlg.doSave()
            }
        }
    }
}