import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import ".."
import "../settings"

Item {
    id: page
    objectName: "settingsPage"

    ThemeTokens { id: theme }

    readonly property var categories: [
        { group: "settings", key: "general", icon: "nav-settings", label: tr.id("#000516"), desc: tr.id("#000535") },
        { group: "features", key: "ai", icon: "cat-ai", label: tr.id("#000088"), desc: tr.id("#000536") },
        { group: "features", key: "feishu", icon: "cat-feishu", label: tr.id("#000555"), desc: tr.id("#000537") },
        { group: "features", key: "web", icon: "cat-web", label: tr.id("#000517"), desc: tr.id("#000538") },
        { group: "data", key: "storage", icon: "doc", label: tr.id("#000518"), desc: tr.id("#000539") },
        { group: "", key: "about", icon: "hint-info", label: tr.id("#000519"), desc: tr.id("#000540") }
    ]
    readonly property var groups: [
        { key: "settings", label: tr.id("#000514") },
        { key: "features", label: tr.id("#000034") },
        { key: "data", label: tr.id("#000515") }
    ]

    property string currentCategory: "general"
    property var collapsedGroups: []
    property string searchText: ""
    property int searchMatchCount: 0
    property bool iconRail: false
    property int navWidthActual: 176
    property string editKind: ""
    property bool editOpen: false
    property bool editDraftDirty: false
    property int visibleRowCount: 0
    readonly property bool cardGridPresent: false

    readonly property var currentMeta: {
        for (var i = 0; i < categories.length; ++i)
            if (categories[i].key === currentCategory) return categories[i]
        return categories[0]
    }

    Component.onCompleted: {
        // 用户拍板：每次打开设置页都回到第一个分类（通用），不恢复上次分类；
        // 组折叠态仍持久化（折叠是布局偏好，不是导航位置）。
        currentCategory = "general"
        if (petSettings)
            collapsedGroups = petSettings.settingsNavCollapsed
        page.iconRail = width < 700
        page.navWidthActual = page.iconRail ? 44 : 176
        countMatches()
    }

    function groupCollapsed(g) {
        return collapsedGroups.indexOf(g) >= 0
    }
    function toggleGroup(g) {
        var arr = collapsedGroups.slice()
        var i = arr.indexOf(g)
        if (i >= 0) arr.splice(i, 1)
        else arr.push(g)
        collapsedGroups = arr
        if (petSettings) petSettings.setSettingsNavCollapsed(arr)
    }
    function selectCategory(k) {
        currentCategory = k
    }
    function selectCategoryForTest(k) { selectCategory(k); return true }
    function toggleGroupForTest(g) { toggleGroup(g); return true }
    function searchForTest(q) { searchText = q; return true }
    function openEditForTest(k) { openEdit(k); return true }

    function openEdit(k) {
        editKind = k
        editDialog.openFor(k)
        editOpen = true
    }

    function categoryMatches(c) {
        if (searchText.length === 0) return true
        if (c.label.toLowerCase().indexOf(searchText.toLowerCase()) >= 0) return true
        var sec = sectionFor(c.key)
        return sec && typeof sec.matchCount === "function" && sec.matchCount(searchText) > 0
    }
    function sectionFor(k) {
        if (k === "general") return secGeneral
        if (k === "ai") return secAi
        if (k === "feishu") return secFeishu
        if (k === "web") return secWeb
        if (k === "storage") return secStorage
        if (k === "about") return secAbout
        return null
    }
    function countMatches() {
        var n = 0
        var rows = 0
        var secs = [secGeneral, secAi, secFeishu, secWeb, secStorage, secAbout]
        var keys = ["general", "ai", "feishu", "web", "storage", "about"]
        for (var i = 0; i < secs.length; ++i) {
            var s = secs[i]
            if (!s || typeof s.matchCount !== "function") continue
            n += s.matchCount(searchText)
            var active = (currentCategory === keys[i]) || (searchText.length > 0 && s.matchCount(searchText) > 0)
            if (active && typeof s.rowCount === "function") rows += s.rowCount()
        }
        searchMatchCount = n
        visibleRowCount = rows
    }
    onSearchTextChanged: countMatches()
    onCurrentCategoryChanged: countMatches()

    Rectangle {
        anchors.fill: parent
        color: theme.surfaceWindow
    }

    RowLayout {
        anchors.fill: parent
        anchors.margins: theme.spaceLg
        spacing: theme.spaceLg

        Rectangle {
            id: navPane
            objectName: "settingsNav"
            Layout.preferredWidth: page.iconRail ? 44 : 176
            Layout.fillHeight: true
            radius: theme.radiusCardSpec
            color: theme.surfaceCard
            border.width: theme.borderWidthCard
            border.color: theme.borderCard

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: theme.spaceSm
                spacing: theme.spaceSm

                FormField {
                    objectName: "settingsSearch"
                    Layout.fillWidth: true
                    visible: !page.iconRail
                    placeholderText: tr.id("#000513")
                    onTextChanged: page.searchText = text
                }
                IconButton {
                    visible: page.iconRail
                    icon: "clear"
                    Layout.alignment: Qt.AlignHCenter
                    onClicked: page.searchText = ""
                }

                ScrollArea {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 2

                    Repeater {
                        model: page.groups
                        delegate: Column {
                            id: groupCol
                            width: parent ? parent.width : 0
                            height: childrenRect.height
                            spacing: 2
                            property var g: modelData
                            property bool collapsed: page.groupCollapsed(g.key)
                            property bool groupHasMatch: {
                                if (page.searchText.length === 0) return true
                                for (var i = 0; i < page.categories.length; ++i) {
                                    var c = page.categories[i]
                                    if (c.group !== g.key) continue
                                    if (page.categoryMatches(c)) return true
                                }
                                return false
                            }
                            visible: page.searchText.length === 0 || groupHasMatch

                            Item {
                                width: groupCol.width
                                height: 22
                                visible: !page.iconRail
                                RowLayout {
                                    anchors.fill: parent
                                    spacing: 4
                                    Text {
                                        Layout.fillWidth: true
                                        text: g.label
                                        font.pixelSize: theme.fontHint
                                        color: theme.inkTertiary
                                    }
                                    Text {
                                        text: collapsed ? "▸" : "▾"
                                        font.pixelSize: theme.fontHint
                                        color: theme.inkTertiary
                                    }
                                }
                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: page.toggleGroup(g.key)
                                }
                            }

                            Repeater {
                                model: page.categories.filter(function(c) { return c.group === g.key })
                                delegate: Rectangle {
                                    id: navItem
                                    objectName: "settingsNavItem_" + modelData.key
                                    property var c: modelData
                                    property bool selected: page.currentCategory === c.key
                                    property bool dimmed: page.searchText.length > 0 && !page.categoryMatches(c)
                                    width: parent ? parent.width : 0
                                    height: 36
                                    visible: !collapsed || page.searchText.length > 0
                                    radius: theme.radiusControlSpec
                                    color: selected ? theme.accentSoft : (navMouse.containsMouse ? theme.hoverOverlay : "transparent")
                                    opacity: dimmed ? 0.45 : 1.0

                                    RowLayout {
                                        anchors.fill: parent
                                        anchors.leftMargin: theme.spaceSm
                                        anchors.rightMargin: theme.spaceSm
                                        spacing: theme.spaceSm
                                        IconGlyph {
                                            name: c.icon
                                            size: 16
                                            color: selected ? theme.accent : theme.inkSecondary
                                        }
                                        Text {
                                            Layout.fillWidth: true
                                            visible: !page.iconRail
                                            text: c.label
                                            font.pixelSize: theme.fontBodySpec
                                            font.bold: selected
                                            color: selected ? theme.accent : theme.inkPrimary
                                            elide: Text.ElideRight
                                        }
                                    }
                                    MouseArea {
                                        id: navMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: page.selectCategory(c.key)
                                    }
                                }
                            }
                        }
                    }

                    Repeater {
                        model: page.categories.filter(function(c) { return c.group === "" })
                        delegate: Rectangle {
                            objectName: "settingsNavItem_" + modelData.key
                            property var c: modelData
                            property bool selected: page.currentCategory === c.key
                            property bool dimmed: page.searchText.length > 0 && !page.categoryMatches(c)
                            width: parent ? parent.width : 0
                            height: 36
                            radius: theme.radiusControlSpec
                            color: selected ? theme.accentSoft : (navMouse2.containsMouse ? theme.hoverOverlay : "transparent")
                            opacity: dimmed ? 0.45 : 1.0
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: theme.spaceSm
                                anchors.rightMargin: theme.spaceSm
                                spacing: theme.spaceSm
                                IconGlyph {
                                    name: c.icon
                                    size: 16
                                    color: selected ? theme.accent : theme.inkSecondary
                                }
                                Text {
                                    Layout.fillWidth: true
                                    visible: !page.iconRail
                                    text: c.label
                                    font.pixelSize: theme.fontBodySpec
                                    font.bold: selected
                                    color: selected ? theme.accent : theme.inkPrimary
                                    elide: Text.ElideRight
                                }
                            }
                            MouseArea {
                                id: navMouse2
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: page.selectCategory(c.key)
                            }
                        }
                    }
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: theme.spaceMd

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Text {
                    text: page.currentMeta.label
                    font.pixelSize: theme.fontPageTitleSpec
                    font.weight: Font.Medium
                    color: theme.inkPrimary
                }
                Text {
                    text: page.currentMeta.desc
                    font.pixelSize: theme.fontCaptionSpec
                    color: theme.inkSecondary
                }
            }

            ScrollArea {
                id: settingsScroll
                objectName: "settingsScroll"
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: theme.spaceMd

                SectionGeneral {
                    id: secGeneral
                    width: settingsScroll.width
                    height: visible ? implicitHeight : 0
                    visible: page.currentCategory === "general" || (page.searchText.length > 0 && secGeneral.matchCount() > 0)
                    searchText: page.searchText
                    onEditRequested: page.openEdit(kind)
                }
                SectionAi {
                    id: secAi
                    width: settingsScroll.width
                    height: visible ? implicitHeight : 0
                    visible: page.currentCategory === "ai" || (page.searchText.length > 0 && secAi.matchCount() > 0)
                    searchText: page.searchText
                    onEditRequested: page.openEdit(kind)
                }
                SectionFeishu {
                    id: secFeishu
                    width: settingsScroll.width
                    height: visible ? implicitHeight : 0
                    visible: page.currentCategory === "feishu" || (page.searchText.length > 0 && secFeishu.matchCount() > 0)
                    searchText: page.searchText
                    onEditRequested: page.openEdit(kind)
                }
                SectionWeb {
                    id: secWeb
                    width: settingsScroll.width
                    height: visible ? implicitHeight : 0
                    visible: page.currentCategory === "web" || (page.searchText.length > 0 && secWeb.matchCount() > 0)
                    searchText: page.searchText
                    onEditRequested: page.openEdit(kind)
                    onRemoveTokenRequested: {
                        removeTokenTarget = host
                        tokenConfirm.open()
                    }
                }
                SectionStorage {
                    id: secStorage
                    width: settingsScroll.width
                    height: visible ? implicitHeight : 0
                    visible: page.currentCategory === "storage" || (page.searchText.length > 0 && secStorage.matchCount() > 0)
                    searchText: page.searchText
                    onEditRequested: page.openEdit(kind)
                }
                SectionAbout {
                    id: secAbout
                    width: settingsScroll.width
                    height: visible ? implicitHeight : 0
                    visible: page.currentCategory === "about" || (page.searchText.length > 0 && secAbout.matchCount() > 0)
                    searchText: page.searchText
                }

                Text {
                    width: settingsScroll.width
                    visible: page.searchText.length > 0 && page.searchMatchCount === 0
                    text: tr.id("#000525")
                    font.pixelSize: theme.fontBodySpec
                    color: theme.inkTertiary
                    horizontalAlignment: Text.AlignHCenter
                }
            }
        }
    }

    property string removeTokenTarget: ""

    SettingsEditDialog {
        id: editDialog
        objectName: "settingsEditDialog"
        host: page
        onOpened: page.editOpen = true
        onClosed: {
            page.editOpen = false
            page.editDraftDirty = false
        }
        onDraftDirtyChanged: page.editDraftDirty = draftDirty
    }

    ConfirmDialog {
        objectName: "settingsTokenConfirm"
        title: tr.id("#000053")
        message: tr.id("#000548")
        confirmText: tr.id("#000053")
        danger: true
        onConfirmed: {
            if (typeof webRead !== "undefined" && webRead && page.removeTokenTarget.length > 0)
                webRead.removeWebToken(page.removeTokenTarget)
            page.removeTokenTarget = ""
        }
        onCancelled: page.removeTokenTarget = ""
    }

    onWidthChanged: {
        page.iconRail = width < 700
        page.navWidthActual = page.iconRail ? 44 : 176
    }
}