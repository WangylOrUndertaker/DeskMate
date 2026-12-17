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

    // D-92：分类图标名。本地技能（id=local）无专属 cat- 字形，映射到已有的
    // doc（文档）字形——语义贴合本地文件，避免硬写不存在的 cat-local 静默返回
    // 空串（IconGlyph 坑）。其余分类按 "cat-" + id 拼（B3 门禁靠这个字面量
    // 识别动态前缀，故保留拼接写法，不改成三元表达式）。
    function catIconName(id) {
        if (id === "local")
            return "doc"
        return "cat-" + id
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

            // ── D-90：分类栏改用统一 ScrollArea ──────────────────────────────
            // 此前是 Flickable + 未样式化 ScrollBar（系统默认粗滚动条，违反 §9.5）。
            // 现在与其余页面同一套滚动条/边界/行为（R9 门禁强制）。
            ScrollArea {
                id: catFlick
                anchors.fill: parent
                anchors.topMargin: 56
                anchors.leftMargin: 10
                anchors.rightMargin: 10
                spacing: 2

                Repeater {
                    model: page.cats

                    delegate: Rectangle {
                        width: catFlick.width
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

                            IconGlyph {
                                Layout.preferredWidth: theme.fontOption
                                Layout.preferredHeight: theme.fontOption
                                Layout.alignment: Qt.AlignVCenter
                                name: page.catIconName(modelData.id)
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

            // T-953：这里原来有一个"功能"大标题，与左侧导航当前项重复，
            // 已删除。分类栏本身（时间提醒/网络查询/飞书办公/对话 AI）就在这个位置，
            // 它自带足够的定位感，不需要再加一个总标题。
        }

        // ---- 条目列表 ----
        // D-90：改用统一 ScrollArea（与其余页面同一套规则，R9 门禁强制）。
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            Layout.topMargin: 56

            ScrollArea {
                id: entryList
                objectName: "featureEntryList"
                anchors.fill: parent
                spacing: 10

                Repeater {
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