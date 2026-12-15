import QtQuick 2.15
import QtQuick.Layouts 1.15
import QtQuick.Controls 2.15
// 目录导入：同 ChatPage.qml 的说明。
import ".."

// 功能页（T-286 外壳版）
//
// 数据来自 FeatureManual（C++ 注入为 featureManualModel）。
// 左侧分类 + 右侧条目，与旧 FeatureManual.qml（独立窗口）同一套数据，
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

            ColumnLayout {
                anchors.fill: parent
                anchors.topMargin: 56
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                spacing: 2

                Repeater {
                    model: page.cats

                    delegate: Rectangle {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 36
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

                Item { Layout.fillHeight: true }
            }

            // 页头文字放在分类栏上方
            Text {
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.leftMargin: 20
                anchors.topMargin: 20
                text: qsTr("功能")
                font.pixelSize: theme.fontPageTitle
                font.bold: true
                color: theme.textPrimary
            }
        }

        // ---- 条目列表 ----
        ListView {
            id: entryList
            objectName: "featureEntryList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            Layout.topMargin: 56
            clip: true
            spacing: 10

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

    // 空状态
    Text {
        anchors.centerIn: parent
        visible: page.cats.length === 0
        text: qsTr("功能列表加载中…")
        font.pixelSize: theme.fontBody
        color: theme.textTertiary
    }
}