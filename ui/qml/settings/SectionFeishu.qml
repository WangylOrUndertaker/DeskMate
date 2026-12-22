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
        if (matches(tr.id("#000555"), tr.id("#000542"), query)) ++n
        if (feishu !== null && feishu.lastConnectedAt.length > 0 && matches(tr.id("#000009"), "", query)) ++n
        return n
    }

    function rowCount() { return 1 + ((feishu !== null && feishu.lastConnectedAt.length > 0) ? 1 : 0) }
    spacing: 0

    Rectangle {
        width: parent ? parent.width : 0
        height: fcol.implicitHeight + theme.spaceSm * 2
        radius: theme.radiusCardSpec
        color: theme.surfaceCard
        border.width: theme.borderWidthCard
        border.color: theme.borderCard

        ColumnLayout {
            id: fcol
            height: implicitHeight
            x: theme.spaceSm
            y: theme.spaceSm
            width: parent.width - theme.spaceSm * 2
            spacing: 0

            SettingsRow {
                Layout.fillWidth: true
                visible: sec.matches(tr.id("#000555"), tr.id("#000542"))
                highlighted: sec.searchText.length > 0 && visible
                title: tr.id("#000555")
                desc: tr.id("#000542")
                valueText: feishu !== null ? feishu.stateText : tr.id("#000004")
                actionText: tr.id("#000522")
                showDivider: feishuLastOkRow.visible
                onActionClicked: sec.editRequested("feishu")
            }
            SettingsRow {
                id: feishuLastOkRow
                Layout.fillWidth: true
                visible: feishu !== null && feishu.lastConnectedAt.length > 0
                         && sec.matches(tr.id("#000009"), "")
                title: tr.id("#000009")
                desc: feishu !== null ? feishu.lastConnectedAt.replace("T", " ").substring(0, 16) : ""
                showDivider: false
            }
        }
    }
}