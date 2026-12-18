import QtQuick 2.15
import QtQuick.Layouts 1.15
import QtQuick.Controls 2.15
// 目录导入：同 ChatPage.qml 的说明。
import ".."

// 设置页（T-286 外壳版）
//
// 当前只搬入用户明确要求的两项：
//   ① 自定义模型（接口地址 / 模型 / 密钥 / 连接自检）
//   ② 基础项（任务通知 / 开机自启）
// 皮肤、宠物尺寸等「宠物形态专属」设置随宠物一起删除（T-288），
// 不再出现在这里——留着它们等于给已经不存在的宠物留配置项。
//
// ── T-982（D-99）：紧凑布局，处理逻辑不变 ──────────────────────────
// 用户原话：「设置页面控件占用很大，其实可以优化下组合方式，处理逻辑不需要变」，
// 第二轮又指出：「编辑框和按钮目前过长，占用空间不必要……设置界面都是多个小卡片，
// 每个小卡片一个功能，一行可以根据宽度展示几个小卡片」。
// 因此本页是**响应式小卡片栅格**：每个功能一张卡片（连接飞书 / AI 模型 / 任务通知 /
// 开机自启），宽度够时一行两张，不够自动退成一列。统一规则：
//   · 卡片：surfaceCard + radiusCardSpec + 1px borderCard 描边 + 内边距 16 + 间距 8；
//   · 卡片自身有最大宽度 520，宽屏上不会被拉成横条，输入框长度随卡片封顶；
//   · 字段：「左标签 84px + 右输入框」内联一行，输入框只占卡片剩余宽度；
//   · 按钮按文字取常规宽度（不再 fillWidth 拉满整卡）；
//   · 输入框失焦即自动保存（onEditingFinished 落盘，无需「保存」按钮）。
Item {
    id: page

    ThemeTokens { id: theme }

    // 布局常数（4 的倍数，规范 §5.1）。
    // 卡片最大宽度 520：内容区两列上限 = 520 * 2 + 16 = 1056，窗口再宽也不再拉伸。
    readonly property int maxCardWidth: 520
    readonly property int gridGap: 16
    readonly property int maxContentWidth: maxCardWidth * 2 + gridGap
    // 一行两张卡片的最小栅格宽度：低于它时「标签 84 + 输入框」会被挤到放不下一个地址，
    // 自动退成单列（最小窗 820 宽时内容区约 584，走单列；默认 1080 宽时内容区 844，走两列）。
    readonly property int twoColMinWidth: 760

    // D-90：改用统一 ScrollArea（Flickable+Column）。此前是 ScrollView +
    // 手写 contentHeight 漂移补偿；现在"内容增高保持视口"由 ScrollArea 统一处理，
    // 滚动条/边界/行为与其余三页一致（R9 门禁强制）。
    ScrollArea {
        objectName: "settingsScroll"
        anchors.fill: parent
        anchors.leftMargin: 24
        anchors.rightMargin: 24
        anchors.topMargin: 20
        anchors.bottomMargin: 20
        spacing: 16

        // T-982（第二轮）：卡片栅格。ScrollArea 的内容列是 Column，parent.width 即
        // 可用宽度；超过内容上限后整体水平居中（x 由这里给，Column 只管 y）。
        GridLayout {
            id: cardGrid
            width: Math.min(parent.width, page.maxContentWidth)
            x: Math.max(0, (parent.width - width) / 2)
            columns: width >= page.twoColMinWidth ? 2 : 1
            columnSpacing: page.gridGap
            rowSpacing: page.gridGap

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
                Layout.maximumWidth: page.maxCardWidth
                // 顶对齐、按各自内容取自然高度（不互相拉齐，避免矮卡片底部空一截）
                Layout.alignment: Qt.AlignHCenter | Qt.AlignTop
                // 高度由卡片自身的 implicitHeight 决定。Loader 默认不传递
                // implicitHeight，必须显式接上，否则会被压扁成 0。
                Layout.preferredHeight: item ? item.implicitHeight : 0
                source: "qrc:/qml/FeishuSetupCard.qml"
                // 飞书未注入时不加载，避免卡片里读 feishu.xxx 报 undefined
                active: typeof feishu !== "undefined" && feishu !== null
            }

            // ---- AI 模型卡片 ----
            // D-90：内部用普通 Column（非 ColumnLayout）。ColumnLayout 锚定 parent
            // 左右后宽度依赖 Rectangle，而 Rectangle 高度又读其 implicitHeight → 绑定环。
            // Column 的 implicitHeight 纯由子项累加、不反向依赖 parent，环从根上断开。
            Rectangle {
                Layout.fillWidth: true
                Layout.maximumWidth: page.maxCardWidth
                Layout.alignment: Qt.AlignHCenter | Qt.AlignTop
                implicitHeight: modelCol.implicitHeight + theme.cardPadding * 2
                radius: theme.radiusCardSpec
                color: theme.surfaceCard
                border.width: theme.borderWidthCard
                border.color: theme.borderCard

                Column {
                    id: modelCol
                    x: theme.cardPadding
                    y: theme.cardPadding
                    width: parent.width - theme.cardPadding * 2
                    spacing: theme.spaceSm

                    Text {
                        width: parent.width
                        text: qsTr("AI 模型")
                        font.pixelSize: theme.fontSectionSpec
                        font.weight: Font.Medium
                        color: theme.inkPrimary
                    }
                    Text {
                        width: parent.width
                        text: qsTr("OpenAI 兼容接口：地址、模型名与密钥，填齐即生效；未配置时对话页给引导，输入 / 仍可用本地技能。")
                        font.pixelSize: theme.fontCaptionSpec
                        color: theme.inkSecondary
                        wrapMode: Text.Wrap
                        lineHeight: 1.4
                    }

                    // D-92：免费通道与"使用自定义接口"开关已删除——配置齐全即生效。
                    // 三个字段常开可编辑。T-982：左标签 + 右输入框内联一行，输入框只
                    // 占卡片剩余宽度（不再整页拉满）；失焦即保存，无需单独「保存」按钮。
                    RowLayout {
                        width: parent.width
                        spacing: theme.spaceSm

                        Text {
                            Layout.preferredWidth: 84
                            text: qsTr("接口地址")
                            font.pixelSize: theme.fontOption
                            color: theme.inkSecondary
                        }
                        FormField {
                            id: urlField
                            objectName: "setBaseUrl"
                            Layout.fillWidth: true
                            placeholderText: qsTr("https://…/api/v3")
                            text: conversation ? conversation.apiBaseUrl : ""
                            // T-982：卡片缩短后长网址放不下整行，未聚焦时把光标归零，
                            // 让可见的是「https://域名…」而不是被滚到末尾只剩路径尾巴。
                            onTextChanged: if (!activeFocus) cursorPosition = 0
                            onEditingFinished: if (conversation)
                                conversation.saveApiConfig(urlField.text, modelField.text, keyField.text)
                        }
                    }

                    RowLayout {
                        width: parent.width
                        spacing: theme.spaceSm

                        Text {
                            Layout.preferredWidth: 84
                            text: qsTr("模型名称")
                            font.pixelSize: theme.fontOption
                            color: theme.inkSecondary
                        }
                        FormField {
                            id: modelField
                            objectName: "setModel"
                            Layout.fillWidth: true
                            placeholderText: qsTr("如 glm-5-3-flash")
                            text: conversation ? conversation.apiModel : ""
                            onEditingFinished: if (conversation)
                                conversation.saveApiConfig(urlField.text, modelField.text, keyField.text)
                        }
                    }

                    RowLayout {
                        width: parent.width
                        spacing: theme.spaceSm

                        Text {
                            Layout.preferredWidth: 84
                            text: qsTr("接口密钥")
                            font.pixelSize: theme.fontOption
                            color: theme.inkSecondary
                        }
                        FormField {
                            id: keyField
                            objectName: "setApiKey"
                            Layout.fillWidth: true
                            echoMode: TextInput.Password
                            placeholderText: conversation && conversation.apiKeySet
                                             ? qsTr("已保存（留空则不变）") : qsTr("填写接口密钥")
                            onEditingFinished: if (conversation && keyField.text.length > 0) {
                                conversation.saveApiConfig(urlField.text, modelField.text, keyField.text)
                                keyField.text = ""
                            }
                        }
                    }

                    // 连接自检 + 结果：主按钮按文字取常规宽度（不拉伸）+ 右侧结果文字同一行。
                    RowLayout {
                        width: parent.width
                        spacing: theme.spaceSm

                        PrimaryButton {
                            objectName: "setTestConnButton"
                            text: conversation && conversation.connChecking
                                  ? qsTr("检测中…") : qsTr("测试连接")
                            Layout.preferredWidth: 96
                            enabled: conversation !== null && conversation !== undefined
                                     && !conversation.connChecking
                            onClicked: if (conversation && !conversation.connChecking)
                                conversation.checkModelConnection()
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
            }

            // ---- 基础项：拆成两张一张卡一件事（T-926 补回 / T-982 拆分）----
            // ⚠ 为什么必须在这里：本文件开头注释原本就写着「② 基础项（开机自启）」，
            //   但实现只搬进了 AI 模型一项。而 README 第 19 行与 DELIVERY D2 都把
            //   「任务通知 / 开机自启」记为**可用功能**（D2 的验证方法甚至指向
            //   旧 SettingsPanel.qml 已删 T-935）——文档说有、界面没有，
            //   用户找不到开关，是比"少了功能"更难自查的缺陷。
            //   这一条由外部 AI 读 AI_WORK_GUIDE 时发现（补充清单第 3 条），
            //   属于"文档宣称与实际不符"，不是新需求。

            // 任务通知：到点提醒时是否弹系统通知
            Rectangle {
                Layout.fillWidth: true
                Layout.maximumWidth: page.maxCardWidth
                Layout.alignment: Qt.AlignHCenter | Qt.AlignTop
                implicitHeight: taskRow.implicitHeight + theme.cardPadding * 2
                radius: theme.radiusCardSpec
                color: theme.surfaceCard
                border.width: theme.borderWidthCard
                border.color: theme.borderCard

                RowLayout {
                    id: taskRow
                    x: theme.cardPadding
                    y: theme.cardPadding
                    width: parent.width - theme.cardPadding * 2
                    spacing: 10

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            text: qsTr("任务通知")
                            font.pixelSize: theme.fontOption
                            color: theme.inkPrimary
                        }
                        Text {
                            Layout.fillWidth: true
                            text: qsTr("待办到点时弹出系统通知；关闭后只在应用内提醒")
                            font.pixelSize: theme.fontCaptionSpec
                            color: theme.inkSecondary
                            wrapMode: Text.Wrap
                        }
                    }

                    // T-982：不再清零 padding/text——ToggleSwitch 自己给出
                    // implicitWidth（≥ switchW），从根上消除右侧裁切。
                    ToggleSwitch {
                        objectName: "setTaskNotification"
                        Layout.alignment: Qt.AlignVCenter
                        checked: petSettings ? petSettings.taskNotification : true
                        onToggled: if (petSettings) petSettings.setTaskNotification(checked)
                    }
                }
            }

            // 开机自启
            Rectangle {
                Layout.fillWidth: true
                Layout.maximumWidth: page.maxCardWidth
                Layout.alignment: Qt.AlignHCenter | Qt.AlignTop
                implicitHeight: autoStartRow.implicitHeight + theme.cardPadding * 2
                radius: theme.radiusCardSpec
                color: theme.surfaceCard
                border.width: theme.borderWidthCard
                border.color: theme.borderCard

                RowLayout {
                    id: autoStartRow
                    x: theme.cardPadding
                    y: theme.cardPadding
                    width: parent.width - theme.cardPadding * 2
                    spacing: 10

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Text {
                            text: qsTr("开机自启")
                            font.pixelSize: theme.fontOption
                            color: theme.inkPrimary
                        }
                        Text {
                            Layout.fillWidth: true
                            text: qsTr("登录 Windows 后自动启动 DeskMate")
                            font.pixelSize: theme.fontCaptionSpec
                            color: theme.inkSecondary
                            wrapMode: Text.Wrap
                        }
                    }

                    ToggleSwitch {
                        objectName: "setAutoStart"
                        Layout.alignment: Qt.AlignVCenter
                        checked: petSettings ? petSettings.autoStart : false
                        onToggled: if (petSettings) petSettings.setAutoStart(checked)
                    }
                }
            }

            // ---- 全网搜索服务（D-109 / T-992）----
            // 免费搜索 API Key（只进凭据管理器）+ 服务地址（可配）。网页随时可访问，
            // 原白名单卡片已移除（D-109 用户拍板）。
            Loader {
                id: searchServiceCardLoader
                Layout.fillWidth: true
                Layout.maximumWidth: page.maxCardWidth
                Layout.alignment: Qt.AlignHCenter | Qt.AlignTop
                Layout.preferredHeight: item ? item.implicitHeight : 0
                source: "qrc:/qml/SearchServiceCard.qml"
            }

            // ---- 站点令牌（D-104 从联网卡片拆出，多条目列表化）----
            // 已配令牌一行一条可移除；添加表单可加多个；API 模板折叠进高级选项。
            Loader {
                id: siteTokenCardLoader
                Layout.fillWidth: true
                Layout.maximumWidth: page.maxCardWidth
                Layout.alignment: Qt.AlignHCenter | Qt.AlignTop
                Layout.preferredHeight: item ? item.implicitHeight : 0
                source: "qrc:/qml/SiteTokenCard.qml"
                active: typeof webRead !== "undefined" && webRead !== null
            }

            // ---- 本地路径（D-103 / T-986）----
            // 保存路径（write_file 落盘目录）+ 规则目录（外部业务规则）。
            // 交互与 AI 卡片同口径：失焦即存 + 恢复默认。
            Loader {
                id: localPathCardLoader
                Layout.fillWidth: true
                Layout.maximumWidth: page.maxCardWidth
                Layout.alignment: Qt.AlignHCenter | Qt.AlignTop
                Layout.preferredHeight: item ? item.implicitHeight : 0
                source: "qrc:/qml/LocalPathCard.qml"
            }
        }
    }
}
