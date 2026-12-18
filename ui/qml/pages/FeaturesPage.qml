import QtQuick 2.15
import QtQuick.Layouts 1.15
import QtQuick.Controls 2.15
// 目录导入：同 ChatPage.qml 的说明。
import ".."

// 功能页（T-286 外壳版；D-100 分类规则重构）
//
// 数据来自 FeatureManual（C++ 注入为 featureManualModel）。
// 左侧分类 + 右侧条目：分类固定五类（待办提醒 / 本地文件 / 飞书办公 / 任务进度 / 网页读取），
// 条目由 C++ 侧按统一规则自动归入（工具注册表 category 字段 + 飞书能力表）。
// 页面本身不写死任何分类 id 或条目文案——加功能只改 C++ 声明，本页零改动。
Item {
    id: page

    ThemeTokens { id: theme }

    // categoriesForUi() / entriesOf() 是 Q_INVOKABLE，调用一次就定住，
    // 必须存快照 + 由 entriesChanged 信号驱动刷新（同 TodoPage 的 todosChanged）。
    property var cats: []
    property string currentCat: ""

    function reload() {
        if (!featureManualModel) return
        cats = featureManualModel.categoriesForUi()
        // 当前选中分类必须仍然存在：分类集合变了（如重命名）时回退到首类，
        // 不能让 currentCat 指着一个已不存在的 id（右侧会永远空白）。
        var stillThere = false
        for (var i = 0; i < cats.length; i++) {
            if (cats[i].id === currentCat) { stillThere = true; break }
        }
        if (!stillThere)
            currentCat = cats.length > 0 ? cats[0].id : ""
    }

    // D-100：分类图标映射（显式字面量，B3 门禁逐个登记落点）。
    // 四个分类 id 与 ICONS.md 的落点一一对应：
    //   todo   → cat-reminder（时间提醒的钟形语义即待办）
    //   files  → doc（文档）
    //   feishu → cat-feishu
    //   task   → calendar（任务/进度）
    //   web    → cat-web（D-101 联网直读）
    function catIconName(id) {
        if (id === "todo") return "cat-reminder"
        if (id === "files") return "doc"
        if (id === "feishu") return "cat-feishu"
        if (id === "task") return "calendar"
        if (id === "web") return "cat-web"
        return "nav-features"
    }

    Component.onCompleted: reload()

    // 工具注册表变化（插件启停）时 C++ 侧发 entriesChanged，这里刷新分类与条目
    Connections {
        target: featureManualModel
        function onEntriesChanged() { page.reload() }
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        // ---- 分类列表 ----
        // 宽度 172 而不是 200：外壳已经有 188 的左导航，这里再来 200
        // 会让「导航 + 分类」占掉近 400px，右侧真正的内容区被挤窄。
        // 分类名都很短（"待办提醒 (4)"），172 足够。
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

            // T-953：这里原来有一个"功能"大标题，与左侧导航当前项重复，已删除。
            // 分类栏本身（待办提醒 / 本地文件 / 飞书办公 / 任务进度）就在这个位置，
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
                        opacity: modelData.available === false ? 0.6 : 1.0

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
                                        text: tr.id("#000085")
                                        font.pixelSize: theme.fontMicro
                                        color: theme.accent
                                    }
                                }

                                // D-100：未实现的能力不得展示成可用（available=false 置灰标「未实现」）
                                Rectangle {
                                    visible: modelData.available === false
                                    width: unavailLabel.implicitWidth + 12
                                    height: 18
                                    radius: theme.radiusSmall
                                    color: theme.fieldBg

                                    Text {
                                        id: unavailLabel
                                        anchors.centerIn: parent
                                        text: tr.id("#000086")
                                        font.pixelSize: theme.fontMicro
                                        color: theme.textTertiary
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
        text: tr.id("#000087")
        font.pixelSize: theme.fontBody
        color: theme.textTertiary
    }
}