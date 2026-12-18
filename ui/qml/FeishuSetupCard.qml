import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// 飞书配置卡片（T-277：从 SettingsPanel 整体迁入功能手册）。
//
// 为什么整块搬出来而不是复制一份：
//   用户要求"飞书接入让在我说的第二个功能手册里面"，如果只是复制到手册页、
//   设置页那份还留着，就会出现两处能改同一份凭证——改了一处另一处不刷新，
//   用户会以为"没保存成功"。所以这里做的是**搬家**，设置页那段已删除。
//
// 为什么做成独立组件而不是内联在 FeatureManual.qml 里：
//   本卡片 200+ 行，混在手册页里会让"手册的表格结构"淹没在配置细节中。
//   而且它是唯一一个 needsSetup 的配置，以后如果再出现第二个（比如网络查询要填
//   API key），FeatureManual 里只需换 sourceComponent，结构不动。
//
// 本组件与设置页版本的**唯一差别**：
//   HintIcon 的 host 由写死 settingsPanel 改为可注入的 host 属性。
//   其余控件、objectName、状态绑定一律原样保留——它们已通过 E2E 与真机验证，
//   改名或改结构等于把已验证的东西重新引入风险。
//
// objectName 保留原名（feishuAppIdField / feishuConnectButton …）：
//   这些名字被 docs/test/DELIVERY.md 与截图脚本引用，改名会让文档失效。
//
// ── T-982（D-99）：紧凑布局 + 凭证自动保存 ──────────────────────────
// 用户原话：「设置页面控件占用很大，其实可以优化下组合方式，处理逻辑不需要变」，
// 且「保存凭证这个功能不需要点击，自己保存就好了」。
// 改动：
//   ① 标题、状态点、状态文字、提示图标合并为一行；「上次连接成功」只在有值时占一行；
//   ② 凭证两栏改成「左标签 + 右输入框」内联行（与 AI 模型卡片同一套规则）；
//   ③ 删除「保存凭证」按钮：输入框失焦即自动保存（非空才写，空串不覆盖旧值）；
//   ④ 重定向 URL 提示压成单行（标签 + 可复制地址 + 提示图标）；
//   ⑤ 底部一行：主按钮（连接/重新检查连接）+ 次按钮（断开）。
Rectangle {
    id: setupCard

    // 宿主面板（FeatureManual），供 HintIcon 弹出提示气泡。
    // 必须显式传入：Positioner/Repeater 里的隐式作用域查找不可靠（T-239 教训）。
    property var host: null

    color: theme.surfaceCard
    radius: theme.radiusCardSpec
    border.width: theme.borderWidthCard
    border.color: theme.borderCard
    implicitHeight: fsCol.implicitHeight + theme.cardPadding * 2

    ThemeTokens { id: theme }

    ColumnLayout {
        id: fsCol
        anchors.fill: parent
        anchors.margins: theme.cardPadding
        spacing: theme.spaceSm

        // 首行：标题 + 状态灯 + 状态文字 + 提示图标
        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            Text {
                text: "开通飞书"
                font.pixelSize: theme.fontSectionSpec
                font.weight: Font.Medium
                color: theme.inkPrimary
            }
            Rectangle {
                width: 8; height: 8; radius: width / 2
                Layout.alignment: Qt.AlignVCenter
                color: feishu === null ? theme.inkTertiary
                       : (feishu.connected ? theme.accent
                          : (feishu.connecting ? theme.hintWarnText
                                               : theme.inkTertiary))
            }
            Text {
                objectName: "feishuStateText"
                text: feishu !== null ? feishu.stateText : "不可用"
                font.pixelSize: theme.fontBodySpec
                color: theme.inkPrimary
            }
            Item { Layout.fillWidth: true }
            HintIcon {
                objectName: "hintFeishu"
                Layout.alignment: Qt.AlignVCenter
                host: setupCard.host
                // 这段话原来是一行常驻正文（"当前方式：xxx"），但它解释的是
                // "这个连接是干什么用的"，属于说明类，不是状态。
                hint: feishu !== null
                      ? ("接入方式：" + feishu.backendName + "\n"
                         + "连上之后可以在对话里直接问飞书已授权的数据（考勤/待办/日历等）。\n"
                         + "凭证存进 Windows 凭据管理器，不进代码、不进配置文件。")
                      : "飞书连接组件未加载，该功能不可用。"
            }
        }

        // T-243：上次成功连接的时间。用户要的是"我上次连成功过没有"，
        // 这与"此刻通不通"是两件事——只有此刻的状态，用户没法判断
        // 是从来没配好还是临时断网。有值才占行，没值不占高度。
        Text {
            objectName: "feishuLastOk"
            Layout.fillWidth: true
            visible: feishu !== null && feishu.lastConnectedAt.length > 0
            text: feishu !== null && feishu.lastConnectedAt.length > 0
                  ? ("上次连接成功：" + feishu.lastConnectedAt.replace("T", " ").substring(0, 16))
                  : ""
            font.pixelSize: theme.fontCaptionSpec
            color: theme.inkSecondary
            wrapMode: Text.WordWrap
        }

        // 应用凭证（D-33）：DeskMate 自己发起 OAuth，用户填一次即可长期有效。
        // 凭证存进 Windows 凭据管理器，不进代码、不进配置文件。
        // T-982：左标签 + 右输入框内联；失焦即自动保存（无需「保存凭证」按钮）。
        RowLayout {
            Layout.fillWidth: true
            spacing: theme.spaceSm

            RowLayout {
                Layout.preferredWidth: 84
                spacing: 4
                Text {
                    text: "App ID"
                    font.pixelSize: theme.fontOption
                    color: theme.inkSecondary
                }
                HintIcon {
                    objectName: "hintFeishuCred"
                    host: setupCard.host
                    hint: "在飞书开放平台 → 你的企业自建应用 → 「凭证与基础信息」里可以拿到。\n"
                          + "填一次即可长期有效，凭证存进本机 Windows 凭据管理器。"
                }
            }

            FormField {
                id: feishuAppIdField
                objectName: "feishuAppIdField"
                Layout.fillWidth: true
                placeholderText: "cli_ 开头"
                text: feishu !== null ? feishu.appId : ""
                // 失焦即保存：App Secret 框为空时只更新 App ID（后端空串不覆盖旧 secret）
                onEditingFinished: if (feishu !== null && feishuAppIdField.text.length > 0) {
                    feishu.saveAppCredentials(feishuAppIdField.text, feishuAppSecretField.text)
                    feishuAppSecretField.text = ""
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: theme.spaceSm

            Text {
                Layout.preferredWidth: 84
                text: "App Secret"
                font.pixelSize: theme.fontOption
                color: theme.inkSecondary
            }

            FormField {
                id: feishuAppSecretField
                objectName: "feishuAppSecretField"
                Layout.fillWidth: true
                echoMode: TextInput.Password
                placeholderText: "只存本机凭据管理器"
                // 失焦即保存：App ID 与 Secret 都非空才写入，保存后清空输入框
                onEditingFinished: if (feishu !== null && feishuAppSecretField.text.length > 0
                                       && feishuAppIdField.text.length > 0) {
                    feishu.saveAppCredentials(feishuAppIdField.text, feishuAppSecretField.text)
                    feishuAppSecretField.text = ""
                }
            }
        }

        Text {
            objectName: "feishuAppReadyText"
            Layout.fillWidth: true
            visible: feishu !== null && !feishu.appCredentialsReady
            text: "还没保存凭证：填完两项、离开输入框即自动保存"
            font.pixelSize: theme.fontCaptionSpec
            color: theme.hintWarnText
            wrapMode: Text.WordWrap
        }

        // 这一步必须让用户看见：飞书要求回调地址事先登记，否则授权页直接报
        // 20029 redirect_uri 请求不合法。地址端口固定，所以可以提前展示。
        //
        // T-257 的判断依据：**要复制的文本永远不进 hover**。
        // T-982：标签 + 地址压成同一行（地址仍可选中复制），路径进 hover。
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
                    text: "授权前登记重定向 URL"
                    font.pixelSize: theme.fontCaptionSpec
                    color: theme.hintWarnText
                }
                // 地址可选中复制。
                //
                // ⚠ T-257 踩坑（这条注释必须留着，否则下一轮会再踩）：
                // TextEdit 是**基础类型**（QtQuick），没有 `background` / `padding` 属性
                // ——那是 QtQuick.Controls 的 TextArea 才有的。写成 `background: null`
                // 会让整个面板 **加载失败**，而构建完全成功、退出码 0，
                // 只有日志里有一行 load failed，症状是"打开没反应"。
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
                HintIcon {
                    objectName: "hintFeishuRedirect"
                    Layout.alignment: Qt.AlignVCenter
                    host: setupCard.host
                    hint: "在飞书开放平台 → 你的应用 → 安全设置 → 重定向 URL 里添加左边那条地址。\n"
                          + "不登记的话，点「连接飞书」后授权页会直接报 20029（redirect_uri 请求不合法）。"
                }
            }
        }

        // 底部一行：主按钮（连接 / 重新检查连接）+ 次按钮（断开）
        // T-982 第二轮：主按钮按文字取常规宽度（不再 fillWidth 拉满整卡）；
        // 按钮都贴左，右侧留白由卡片宽度承担。
        RowLayout {
            Layout.fillWidth: true
            spacing: theme.spaceSm

            PrimaryButton {
                objectName: "feishuConnectButton"
                // 未授权 → 发起授权（开浏览器）；已授权 → 重新探测连接
                text: feishu !== null && feishu.connected ? "重新检查连接"
                      : (feishu !== null && feishu.appCredentialsReady ? "连接飞书（去授权）"
                                                                     : "连接飞书")
                // 常规宽度：随文字自适应（PrimaryButton implicitWidth = max(88, 文字+32)），
                // 但不超过卡片内宽，避免加载中态文字变短时宽度跳变。
                Layout.preferredWidth: Math.min(implicitWidth, setupCard.width - theme.cardPadding * 2)
                enabled: feishu !== null && !feishu.connecting && !feishu.authorizing
                         && feishu.appCredentialsReady
                onClicked: if (feishu !== null) {
                    if (feishu.connected) feishu.connectFeishu()
                    else feishu.startAuthorization()
                }
            }
            SecondaryButton {
                objectName: "feishuDisconnectButton"
                text: "断开"
                Layout.preferredWidth: 88
                enabled: feishu !== null && (feishu.connected || feishu.connecting)
                onClicked: if (feishu !== null) feishu.disconnectFeishu()
            }
            Item { Layout.fillWidth: true }
        }

        // 失败原因：必须可见。飞书这边最常见的失败就是"缺权限"，
        // 直接把原因和授权指引摆在界面上，用户才能自己解决。
        Text {
            objectName: "feishuErrorText"
            Layout.fillWidth: true
            visible: text.length > 0
            text: feishu !== null ? feishu.lastError : ""
            font.pixelSize: theme.fontCaptionSpec
            color: theme.hintWarnText
            wrapMode: Text.WordWrap
        }

        // T-277：原「可查询的内容」纯文本清单已删除。
        // 理由：它现在由手册页的分类表格承担，而且是**动态生成**
        //（FeatureManual::feishuEntries() 直接读 feishuCapabilities()）。
        // 留在这里就是第二份事实源，改一处漏一处的老问题会立刻复发。
    }
}
