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
        return matches(tr.id("#000088"), tr.id("#000541"), query) ? 1 : 0
    }

    function rowCount() { return 1 }
    spacing: 0

    Rectangle {
        width: parent ? parent.width : 0
        height: acol.implicitHeight + theme.spaceSm * 2
        radius: theme.radiusCardSpec
        color: theme.surfaceCard
        border.width: theme.borderWidthCard
        border.color: theme.borderCard

        ColumnLayout {
            id: acol
            height: implicitHeight
            x: theme.spaceSm
            y: theme.spaceSm
            width: parent.width - theme.spaceSm * 2
            spacing: 0

            SettingsRow {
                Layout.fillWidth: true
                visible: sec.matches(tr.id("#000088"), tr.id("#000541"))
                highlighted: sec.searchText.length > 0 && visible
                title: tr.id("#000088")
                desc: tr.id("#000541")
                valueText: conversation && conversation.customReady
                           ? (conversation.apiModel + " · " + tr.id("#000523"))
                           : tr.id("#000524")
                actionText: tr.id("#000520")
                showDivider: false
                onActionClicked: sec.editRequested("ai")
            }
        }
    }
}