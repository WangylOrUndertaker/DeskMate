import QtQuick 2.15
import QtQuick.Layouts 1.15
import QtQuick.Controls 2.15
// 目录导入：同 ChatPage.qml 的说明。
import ".."

// 设置页（T-286 外壳版）
//
// 当前只搬入用户明确要求的两项：
//   ① 自定义模型（接口地址 / 模型 / 密钥 / 连接自检）
//   ② 基础项（开机自启）
// 皮肤、宠物尺寸等「宠物形态专属」设置随宠物一起删除（T-288），
// 不再出现在这里——留着它们等于给已经不存在的宠物留配置项。
Item {
    id: page

    ThemeTokens { id: theme }

    ScrollView {
        anchors.fill: parent
        anchors.leftMargin: 24
        anchors.rightMargin: 24
        anchors.topMargin: 20
        anchors.bottomMargin: 20
        clip: true

        // ⚠ 这一行不能删。
        // ScrollView 的 contentItem 是 Flickable，它的宽度默认绑定到
        // **内容的 implicitWidth**；而里面 ColumnLayout 又写 width: parent.width
        // → 互相依赖成环，QML 静默放弃绑定，整张卡片被压成最小宽度。
        // 实测症状：卡片只有 ~60px 宽，输入框里的地址/模型名全被截断
        // （截图里显示成 "atiible-mode/v1"、"eek-v4.1-flash"），
        // 而 11 项断言依然全绿——它们不检查像素。
        //
        // 正解：把 contentWidth 钉到可视宽度，环就断了。
        // 与 T-280「QML 循环绑定 → 160×160 透明方块」是同一类坑。
        contentWidth: availableWidth
        // T-969：内容高度也必须显式给（理由见下方 settingsCol 上方注释）。
        // 用 ColumnLayout 的 implicitHeight：Layout 会把子项首选高度累加成
        // implicitHeight，这是唯一可靠的"我到底多高"来源。
        contentHeight: settingsCol.implicitHeight

        // ── T-970：为什么"滚到上面会自己弹下来"（用户报的）────────────
        // 用户原话：「我感觉设置页滚动到上面，会自己弹下来」。
        //
        // 实测（像素级差分，间隔 2s/4s/7s 连续采样）：
        //   到顶后 0~2s 静止，2~4s 跳一次（0.148），4~7s 又跳一次（0.125）。
        //   不是抖动，是**内容高度变大把 contentY 往下推**。
        //
        // 机理：Flickable 在 contentHeight 增大时，会按比例把 contentY
        // 往下带（保持"看的是内容的相对位置"）。这页的 contentHeight 是
        // `settingsCol.implicitHeight`，而它**分多次才长到真实高度**：
        //   ① 飞书卡片是 Loader，item 就绪前 implicitHeight 为 0；
        //   ② 卡片里"上次连接成功: 2026-..."这类文本是异步拿到的；
        //   ③ 模型卡片高度是 modelCol.implicitHeight + 32，随换行数变。
        // 于是用户滚到顶之后，每当高度再长一点，contentY 就被按比例推下去
        // —— 表现就是"自己往下滑/弹下来"。
        //
        // 修法：**只在内容变高时把 contentY 按像素补偿回去**，
        // 保住用户当前看到的绝对位置。用 delta 补偿而不是"恢复旧值"，
        // 因为内容变高可能同时带来合法位移，硬恢复会和用户操作打架。
        //
        // ⚠ 为什么不用 `boundsBehavior: Flickable.StopAtBounds`：
        //   那只管越界回弹，管不了"高度变化导致 contentY 漂移"。
        property real lastContentHeight: 0

        onContentHeightChanged: {
            var now = contentHeight
            // ⚠ 这里踩过：直接写 `atYEnd` 会抛
            //     ReferenceError: atYEnd is not defined
            // 因为 atYEnd 是 **Flickable** 的属性，ScrollView 本身没有——
            // 它在 ScrollView.contentItem（一个 Flickable）上。
            // 而这个异常会让**整个 handler 中断**：`lastContentHeight`
            // 也不更新了，补偿一次都没执行，症状与"没写这段代码"完全一样，
            // 只在日志里留一行 WARN。QML 的这类静默失败是本项目反复踩的坑。
            var fl = contentItem
            var atEnd = fl ? (fl.contentY >= fl.contentHeight - fl.height - 1) : false
            // 只在"用户不在底部、且内容变高"时补偿。
            // 在底部时应当继续贴住底部（新内容在下方是合理的）。
            if (lastContentHeight > 0 && now > lastContentHeight && !atEnd)
                contentY = Math.max(0, contentY - (now - lastContentHeight))
            lastContentHeight = now
        }

        ColumnLayout {
            id: settingsCol
            width: parent.width
            // 在 Flickable 里，内容项的 height 必须自己长开，否则它只有可视高度，
            // implicitHeight 也就停在可视高度上，contentHeight 一样滚不动。
            height: implicitHeight
            spacing: 16

            // ── T-969：为什么设置页滚不动 ────────────────────────────
            // ScrollView 只给了 contentWidth，**没给 contentHeight**。
            // contentItem 是 Flickable，它的 contentHeight 默认绑定
            // contentItem 的 implicitHeight；而里面这个 ColumnLayout 是
            // **anchors 无关的 width: parent.width 布局**，在 Flickable 里
            // 不会把自己的 implicitHeight 反向喂给 Flickable——
            // 结果 contentHeight 恒等于可视高度，`contentHeight > height`
            // 永远为假，Flickable 认为"没有可滚内容" → 滚轮完全无效。
            // 症状正是用户说的"页面不能滚动"：内容明明超出屏幕（底部"基础项"
            // 被裁掉），但滚不动。
            // 修法：显式把 contentHeight 钉到 ColumnLayout 的实际高度。
            // 这与上面 contentWidth 那条注释是同一类问题（Flickable 的内容尺寸
            // 必须显式给），只是宽度那次已经踩过、高度这次漏了。

            // ---- 飞书连接卡片（T-923 恢复）----
            //
            // ⚠ 这块**必须**出现在设置页，不要再搬走。
            //
            // 历史：T-277 把它从设置页整体搬进了「功能手册」页（当时的意图是
            // 「飞书接入放在第二个功能手册里面」）。但 T-286 把外壳换成主窗+
            // 四页之后，功能手册那个**独立窗口已经没有实例化点**（T-919），
            // 于是这张卡片跟着一起变成了孤儿——界面上没有任何路径能打开它。
            // 后果不是"少个配置项"，而是：填不了 App ID/Secret → 飞书能力
            // 一条都用不了，而交付清单里它是"已交付"（T-918 记录了这件事）。
            //
            // 用户 2026-12-15 的原话：「目前连接飞书这个功能没有了，不知道在哪去配置」。
            //
            // 为什么放设置页而不是功能页：
            //   它是**凭证配置**，不是功能本身。用户找"在哪填 App ID"时，
            //   第一反应是设置页；功能页的语义是"我有哪些能力"。
            //   这也与 AI 模型配置（同样在设置页）一致——两类"要先配才能用"的东西
            //   待在一起，用户只需要记住一个地方。
            //
            // 组件本身原样复用 FeishuSetupCard.qml（objectName 全部保留，
            // E2E 与截图脚本引用的名字不变）。它的 host 属性是可选的
            //（只用于 HintIcon 弹气泡），不传也能正常工作。
            Loader {
                id: feishuCardLoader
                Layout.fillWidth: true
                // 高度由卡片自身的 implicitHeight 决定。Loader 默认不传递
                // implicitHeight，必须显式接上，否则会被压扁成 0。
                Layout.preferredHeight: item ? item.implicitHeight : 0
                source: "qrc:/qml/FeishuSetupCard.qml"
                // 飞书未注入时不加载，避免卡片里读 feishu.xxx 报 undefined
                active: typeof feishu !== "undefined" && feishu !== null
            }

            // ---- 模型卡片 ----
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: modelCol.implicitHeight + 32
                radius: theme.radiusLarge
                color: theme.cardBg
                border.width: 1
                border.color: theme.cardBorder

                ColumnLayout {
                    id: modelCol
                    anchors.fill: parent
                    anchors.margins: 16
                    spacing: 12

                    Text {
                        text: qsTr("AI 模型")
                        font.pixelSize: theme.fontSection
                        font.bold: true
                        color: theme.textPrimary
                    }
                    Text {
                        Layout.fillWidth: true
                        text: qsTr("不填也能用：默认通道免费且无需配置。想换成自己的模型时，打开下面的开关并填入地址、模型名与密钥。")
                        font.pixelSize: theme.fontHint
                        color: theme.textSecondary
                        wrapMode: Text.Wrap
                        lineHeight: 1.5
                    }

                    // 自定义接口开关
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        Text {
                            Layout.fillWidth: true
                            text: qsTr("使用自定义接口")
                            font.pixelSize: theme.fontOption
                            color: theme.textPrimary
                        }

                        Rectangle {
                            width: 40
                            height: 22
                            radius: height / 2
                            color: conversation && conversation.customEnabled ? theme.accent : theme.fieldBorder

                            Rectangle {
                                width: 18
                                height: 18
                                radius: height / 2
                                y: 2
                                x: conversation && conversation.customEnabled ? parent.width - width - 2 : 2
                                color: theme.cardBg
                                Behavior on x { NumberAnimation { duration: 120 } }
                            }

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: if (conversation)
                                    conversation.setCustomEnabled(!conversation.customEnabled)
                            }
                        }
                    }

                    // 三个字段：未开启自定义时置灰且不可编辑。
                    // 置灰而不是隐藏——用户需要看到"这里有什么可填"，
                    // 隐藏会让他以为不支持自定义模型。
                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.topMargin: 4
                        spacing: 8
                        enabled: conversation !== null && conversation.customEnabled
                        opacity: enabled ? 1.0 : 0.45

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 40
                            radius: theme.radiusSmall
                            color: theme.fieldBg
                            border.width: 1
                            border.color: urlField.activeFocus ? theme.fieldBorderFocus : theme.fieldBorder

                            TextInput {
                                id: urlField
                                objectName: "setBaseUrl"
                                anchors.fill: parent
                                anchors.leftMargin: 11
                                anchors.rightMargin: 11
                                anchors.topMargin: 6
                                anchors.bottomMargin: 6
                                verticalAlignment: TextInput.AlignVCenter
                                font.pixelSize: theme.fontOption
                                color: theme.fieldText
                                // T-926：**必须 clip**。接口地址是典型的长串
                                // （https://ark.cn-beijing.volces.com/api/v3 已经 44 字符），
                                // 默认 clip=false 时文字会画到圆角边框外面，
                                // 用户看到的就是"输入框文字超出区域、贴住描边"。
                                // 用户就是这么报的，截图实测文字横向铺满 786px。
                                clip: true
                                text: conversation ? conversation.apiBaseUrl : ""
                                onEditingFinished: if (conversation)
                                    conversation.saveApiConfig(text, modelField.text, keyField.text)
                            }
                            // Qt5 的 TextInput 没有 placeholderText（Qt6 才有），
                            // 用兄弟 Text 自绘占位符。
                            Text {
                                anchors.left: parent.left
                                anchors.leftMargin: 11
                                anchors.verticalCenter: parent.verticalCenter
                                visible: urlField.text === ""
                                text: qsTr("接口地址，如 https://ark.cn-beijing.volces.com/api/v3")
                                font.pixelSize: theme.fontOption
                                color: theme.fieldPlaceholder
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 40
                            radius: theme.radiusSmall
                            color: theme.fieldBg
                            border.width: 1
                            border.color: modelField.activeFocus ? theme.fieldBorderFocus : theme.fieldBorder

                            TextInput {
                                id: modelField
                                objectName: "setModel"
                                anchors.fill: parent
                                anchors.leftMargin: 11
                                anchors.rightMargin: 11
                                anchors.topMargin: 6
                                anchors.bottomMargin: 6
                                verticalAlignment: TextInput.AlignVCenter
                                font.pixelSize: theme.fontOption
                                color: theme.fieldText
                                clip: true   // T-926：同 urlField，长模型名不许画到框外
                                text: conversation ? conversation.apiModel : ""
                                onEditingFinished: if (conversation)
                                    conversation.saveApiConfig(urlField.text, text, keyField.text)
                            }
                            Text {
                                anchors.left: parent.left
                                anchors.leftMargin: 11
                                anchors.verticalCenter: parent.verticalCenter
                                visible: modelField.text === ""
                                text: qsTr("模型名称，如 glm-5-3-flash")
                                font.pixelSize: theme.fontOption
                                color: theme.fieldPlaceholder
                            }
                        }

                        Rectangle {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 40
                            radius: theme.radiusSmall
                            color: theme.fieldBg
                            border.width: 1
                            border.color: keyField.activeFocus ? theme.fieldBorderFocus : theme.fieldBorder

                            TextInput {
                                id: keyField
                                objectName: "setApiKey"
                                anchors.fill: parent
                                anchors.leftMargin: 11
                                anchors.rightMargin: 11
                                anchors.topMargin: 6
                                anchors.bottomMargin: 6
                                verticalAlignment: TextInput.AlignVCenter
                                echoMode: TextInput.Password
                                font.pixelSize: theme.fontOption
                                color: theme.fieldText
                                // T-926：密码框最容易溢出——密钥通常 40~200 字符，
                                // 圆点窄，一屏能铺上百个，不 clip 就直接压到描边上。
                                clip: true
                                onEditingFinished: if (conversation && text.length > 0) {
                                    conversation.saveApiConfig(urlField.text, modelField.text, text)
                                    text = ""
                                }
                            }
                            // 密钥的占位文字随状态变化（已保存/未保存），
                            // 这一点必须保留：用户需要知道"留空会怎样"。
                            Text {
                                anchors.left: parent.left
                                anchors.leftMargin: 11
                                anchors.verticalCenter: parent.verticalCenter
                                visible: keyField.text === ""
                                text: conversation && conversation.apiKeySet
                                      ? qsTr("密钥已保存（留空则不变）") : qsTr("接口密钥")
                                font.pixelSize: theme.fontOption
                                color: theme.fieldPlaceholder
                            }
                        }
                    }

                    // 连接自检 + 结果
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        Rectangle {
                            width: 84
                            height: 32
                            radius: theme.radiusSmall
                            color: testHover.hovered ? theme.accentHover : theme.accent
                            opacity: conversation && !conversation.connChecking ? 1.0 : 0.5

                            HoverHandler { id: testHover; cursorShape: Qt.PointingHandCursor }

                            Text {
                                anchors.centerIn: parent
                                text: conversation && conversation.connChecking
                                      ? qsTr("检测中…") : qsTr("测试连接")
                                font.pixelSize: theme.fontHint
                                color: theme.textOnAccent
                            }

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: if (conversation && !conversation.connChecking)
                                    conversation.checkModelConnection()
                            }
                        }

                        Text {
                            Layout.fillWidth: true
                            text: conversation ? conversation.connCheckText : ""
                            font.pixelSize: theme.fontHint
                            color: theme.textSecondary
                            wrapMode: Text.Wrap
                        }
                    }
                }
            }

            // ---- 基础项（T-926 补回）----
            // ⚠ 为什么必须在这里：本文件开头注释原本就写着「② 基础项（开机自启）」，
            //   但实现只搬进了 AI 模型一项。而 README 第 19 行与 DELIVERY D2 都把
            //   「任务通知 / 开机自启」记为**可用功能**（D2 的验证方法甚至指向
            //   旧 SettingsPanel.qml 已删 T-935）——文档说有、界面没有，
            //   用户找不到开关，是比"少了功能"更难自查的缺陷。
            //   这一条由外部 AI 读 AI_WORK_GUIDE 时发现（补充清单第 3 条），
            //   属于"文档宣称与实际不符"，不是新需求。
            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: baseCol.implicitHeight + 40
                radius: theme.radiusCardSpec
                color: theme.cardBg

                ColumnLayout {
                    id: baseCol
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.top: parent.top
                    anchors.margins: 20
                    spacing: 14

                    Text {
                        Layout.fillWidth: true
                        text: qsTr("基础项")
                        font.pixelSize: theme.fontSection
                        color: theme.textPrimary
                    }

                    // 任务通知：到点提醒时是否弹系统通知
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Text {
                                text: qsTr("任务通知")
                                font.pixelSize: theme.fontOption
                                color: theme.textPrimary
                            }
                            Text {
                                Layout.fillWidth: true
                                text: qsTr("待办到点时弹出系统通知；关闭后只在应用内提醒")
                                font.pixelSize: theme.fontHint
                                color: theme.textSecondary
                                wrapMode: Text.Wrap
                            }
                        }

                        ToggleSwitch {
                            objectName: "setTaskNotification"
                            // 这里的开关**不带文字**（说明在左侧 ColumnLayout 里），
                            // 而 ToggleSwitch 默认给滑块预留了 leftPadding=switchW+10，
                            // 会把它整个往右推、看起来悬在行外。无 text 时该内边距
                            // 没有意义，显式归零，让滑块贴住行的右端。
                            leftPadding: 0
                            rightPadding: 0
                            text: ""
                            checked: petSettings ? petSettings.taskNotification : true
                            onToggled: if (petSettings) petSettings.setTaskNotification(checked)
                        }
                    }

                    // 开机自启
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Text {
                                text: qsTr("开机自启")
                                font.pixelSize: theme.fontOption
                                color: theme.textPrimary
                            }
                            Text {
                                Layout.fillWidth: true
                                text: qsTr("登录 Windows 后自动启动 DeskMate")
                                font.pixelSize: theme.fontHint
                                color: theme.textSecondary
                                wrapMode: Text.Wrap
                            }
                        }

                        ToggleSwitch {
                            objectName: "setAutoStart"
                            leftPadding: 0
                            rightPadding: 0
                            text: ""
                            checked: petSettings ? petSettings.autoStart : false
                            onToggled: if (petSettings) petSettings.setAutoStart(checked)
                        }
                    }
                }
            }
        }
    }
}