import QtQuick 2.15
import QtQuick.Layouts 1.15
import ".."

Column {
    id: sec

    ThemeTokens { id: theme }

    property string searchText: ""
    signal editRequested(string kind)

    function matches(t, d, query) {
        var s = (query === undefined ? searchText : query)
        if (s.length === 0) return true
        var q = s.toLowerCase()
        return t.toLowerCase().indexOf(q) >= 0 || d.toLowerCase().indexOf(q) >= 0
    }
    function matchCount(query) {
        if ((query === undefined ? searchText : query).length === 0) return 0
        var n = 0
        if (matches(tr.id("#000526"), tr.id("#000547"), query)) ++n
        if (matches(tr.id("#000026"), "", query)) ++n
        if (matches(tr.id("#000527"), "", query)) ++n
        return n
    }

    function rowCount() { return 3 }
    spacing: 0

    Rectangle {
        width: parent ? parent.width : 0
        height: abcol.implicitHeight + theme.spaceSm * 2
        radius: theme.radiusCardSpec
        color: theme.surfaceCard
        border.width: theme.borderWidthCard
        border.color: theme.borderCard

        ColumnLayout {
            id: abcol
            height: implicitHeight
            x: theme.spaceSm
            y: theme.spaceSm
            width: parent.width - theme.spaceSm * 2
            spacing: 0

            SettingsRow {
                Layout.fillWidth: true
                visible: sec.matches(tr.id("#000526"), tr.id("#000547"))
                highlighted: sec.searchText.length > 0 && visible
                title: tr.id("#000526")
                desc: tr.id("#000547")
                valueText: Qt.application.version
                showDivider: true
            }
            SettingsRow {
                Layout.fillWidth: true
                visible: sec.matches(tr.id("#000026"), "")
                highlighted: sec.searchText.length > 0 && visible
                title: tr.id("#000026")
                desc: tr.id("#000540")
                valueText: petSettings ? petSettings.saveDir : ""
                actionText: tr.id("#000556")
                showDivider: true
                onActionClicked: if (petSettings) clipboardCopy(petSettings.saveDir)
            }
            SettingsRow {
                Layout.fillWidth: true
                visible: sec.matches(tr.id("#000527"), "")
                highlighted: sec.searchText.length > 0 && visible
                title: tr.id("#000527")
                desc: tr.id("#000540")
                actionText: tr.id("#000528")
                showDivider: false
                onActionClicked: if (appShell) appShell.openLogsDir()
            }
        }
    }

    function clipboardCopy(t) {
        clipboardHelper.text = t
        clipboardHelper.selectAll()
        clipboardHelper.copy()
    }
    TextEdit {
        id: clipboardHelper
        visible: false
        selectByMouse: true
    }
}