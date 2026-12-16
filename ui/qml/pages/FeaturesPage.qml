import QtQuick 2.15
import QtQuick.Layouts 1.15
import QtQuick.Controls 2.15
// 目录导入：同 ChatPage.qml 的说明。
import ".."

// 功能页（T-286 外壳版）
//
// 数据来自 FeatureManual（C++ 注入为 featureManualModel）。
// 左侧分类 + 右侧条目，数据来自 features/manual/FeatureManual（C++），
// 但改为嵌入式布局：外壳已有导航，这里不再需要自己画分类切换的大按钮。
Item {
    id: page

    ThemeTokens { id: theme }

    // categoriesForUi() 是 Q_INVOKABLE，同样需要存快照 + 手动刷新
    property var cats: []
    property string currentCat: ""

    function reload() {
        if (!featureManualModel) return
        cats = featureManualModel.categoriesForUi()
        if (currentCat === "" && cats.length > 0)
            currentCat = cats[0].id
    }

    Component.onCompleted: reload()

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // ---- 分类列表 ----
        // 宽度 172 而不是 200：外壳已经有 188 的左导航，这里再来 200
        // 会让「导航 + 分类」占掉近 400px，右侧真正的内容区被挤窄。
        // 分类名都很短（"时间提醒 (2)"），172 足够。
        Item {
            Layout.preferredWidth: 172
            Layout.fillHeight: true

            Rectangle {
                width: 1
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                color: theme.cardBorder
            }

            // ── T-969：分类栏必须能滚动 ──────────────────────────────
            // 原来是 ColumnLayout 直铺，分类一多（或窗口一矮）就直接**溢出被裁掉**，
            // 底部几个分类永远点不到，也没有任何滚动条提示。
            // 换 Flickable + Column：行高固定 36、间距 2，contentHeight 可以精确算，
            // 不用 ListView 是因为分类是**等宽单列的小列表**，没有复用收益，
            // 而且 ColumnLayout 里的 Layout.preferredHeight 在 ListView delegate 中
            // 不生效（会全部塌成 0 高），改用 Column 的显式 height 更稳。
            Flickable {
                id: catFlick
                anchors.fill: parent
                anchors.topMargin: 56
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                clip: true
                contentWidth: width
                contentHeight: catCol.implicitHeight
                boundsBehavior: Flickable.StopAtBounds
                // 内容装得下就不拦截滚轮，让外层（如果有）接管
                interactive: contentHeight > height

                ScrollBar.vertical: ScrollBar {
                    policy: catFlick.contentHeight > catFlick.height
                            ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
                }

                Column {
                    id: catCol
                    width: catFlick.width
                    spacing: 2

                    Repeater {
                        model: page.cats

                        delegate: Rectangle {
                            width: catCol.width
                            height: 36
                            radius: theme.radiusSmall
                            readonly property bool sel: page.currentCat === modelData.id
                            color: sel ? theme.accentSoft
                                 : (catHover.hovered ? theme.fieldBg : "transparent")

                            HoverHandler { id: catHover; cursorShape: Qt.PointingHandCursor }

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 10
                                anchors.rightMargin: 10
                                spacing: 8

                                // T-917：分类图标。modelData.id 是 C++ 表里的分类 id
                                // （reminder / web / feishu / ai），与字体码点表里
                                // cat-* 一一对应，所以按前缀拼即可，不写死 4 个分支。
                                IconGlyph {
                                    Layout.preferredWidth: theme.fontOption
                                    Layout.preferredHeight: theme.fontOption
                                    Layout.alignment: Qt.AlignVCenter
                                    name: "cat-" + modelData.id
                                    size: theme.fontOption
                                    color: sel ? theme.accent : theme.inkSecondary
                                }
                                Text {
                                    Layout.fillWidth: true
                                    text: modelData.title + " (" + modelData.count + ")"
                                    font.pixelSize: theme.fontOption
                                    font.bold: sel
                                    color: sel ? theme.accent : theme.textPrimary
                                    elide: Text.ElideRight
                                }
                            }

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: page.currentCat = modelData.id
                            }
                        }
                    }
                }
            }

            // T-953：这里原来有一个"功能"大标题，与左侧导航当前项重复，
            // 已删除。分类栏本身（时间提醒/网络查询/飞书办公/对话 AI）就在这个位置，
            // 它自带足够的定位感，不需要再加一个总标题。
        }

        // ---- 条目列表 ----
        // ⚠ T-969：必须用 Item 包住、ListView 走 anchors.fill，
        // 不能让 ListView 直接做 ColumnLayout 的子项——后者滚轮收不到。
        // 完整实测与原理见 TodoPage.qml 列表处的注释（那边踩得更细）。
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            Layout.topMargin: 56

            ListView {
                id: entryList
                objectName: "featureEntryList"
                anchors.fill: parent
                clip: true
                spacing: 10

                // 兜底：Flickable 已能滚时不抢事件
                WheelHandler {
                    onWheel: function(event) {
                        if (entryList.contentHeight > entryList.height) {
                            var step = event.angleDelta.y / 120 * 60
                            entryList.contentY = Math.max(0,
                                Math.min(entryList.contentHeight - entryList.height,
                                         entryList.contentY - step))
                            event.accepted = true
                        }
                    }
                }

            // entriesOf 是 Q_INVOKABLE：每次 currentCat 变化重新取
            model: page.currentCat !== "" && featureManualModel
                   ? featureManualModel.entriesOf(page.currentCat) : []

            delegate: Rectangle {
                width: entryList.width
                height: entryCol.implicitHeight + 28
                radius: theme.radiusMedium
                color: theme.cardBg
                border.width: 1
                border.color: theme.cardBorder

                ColumnLayout {
                    id: entryCol
                    anchors.fill: parent
                    anchors.margins: 14
                    spacing: 6

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Text {
                            text: modelData.name
                            font.pixelSize: theme.fontBody
                            font.bold: true
                            color: theme.textPrimary
                        }

                        // 需要先配置的条目给出明确提示：用户照着做才能用，
                        // 不标出来会让他点了没反应而在别处找原因。
                        Rectangle {
                            visible: modelData.needsSetup === true
                            width: setupLabel.implicitWidth + 12
                            height: 18
                            radius: theme.radiusSmall
                            color: theme.accentSoft

                            Text {
                                id: setupLabel
                                anchors.centerIn: parent
                                text: qsTr("需配置")
                                font.pixelSize: theme.fontMicro
                                color: theme.accent
                            }
                        }

                        Item { Layout.fillWidth: true }
                    }

                    Text {
                        Layout.fillWidth: true
                        text: modelData.summary
                        font.pixelSize: theme.fontOption
                        color: theme.textSecondary
                        wrapMode: Text.Wrap
                        lineHeight: 1.4
                    }

                    // 示例说法：这是功能页最有价值的部分——
                    // 用户真正想知道的是"我该怎么跟它说"，而不是功能简介。
                    Repeater {
                        model: modelData.examples || []

                        delegate: Text {
                            Layout.fillWidth: true
                            text: "· " + modelData
                            font.pixelSize: theme.fontHint
                            color: theme.textTertiary
                            wrapMode: Text.Wrap
                        }
                    }
                }
            }
            }
        }
    }

    // 空状态
    Text {
        anchors.centerIn: parent
        visible: page.cats.length === 0
        text: qsTr("功能列表加载中…")
        font.pixelSize: theme.fontBody
        color: theme.textTertiary
    }
}