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
        if (matches(tr.id("#000100"), tr.id("#000101"), query)) ++n
        if (matches(tr.id("#000098"), tr.id("#000099"), query)) ++n
        return n
    }

    function rowCount() { return 2 }
    spacing: 0

    Rectangle {
        width: parent ? parent.width : 0
        height: gcol.implicitHeight + theme.spaceSm * 2
        radius: theme.radiusCardSpec
        color: theme.surfaceCard
        border.width: theme.borderWidthCard
        border.color: theme.borderCard

        ColumnLayout {
            id: gcol
            height: implicitHeight
            x: theme.spaceSm
            y: theme.spaceSm
            width: parent.width - theme.spaceSm * 2
            spacing: 0

            SettingsRow {
                Layout.fillWidth: true
                visible: sec.matches(tr.id("#000100"), tr.id("#000101"))
                highlighted: sec.searchText.length > 0 && visible
                title: tr.id("#000100")
                desc: tr.id("#000101")
                switchObjectName: "setAutoStart"
                showSwitch: true
                switchChecked: petSettings ? petSettings.autoStart : false
                showDivider: true
                onSwitchToggled: if (petSettings) petSettings.setAutoStart(on)
            }
            SettingsRow {
                Layout.fillWidth: true
                visible: sec.matches(tr.id("#000098"), tr.id("#000099"))
                highlighted: sec.searchText.length > 0 && visible
                title: tr.id("#000098")
                desc: tr.id("#000099")
                switchObjectName: "setTaskNotification"
                showSwitch: true
                switchChecked: petSettings ? petSettings.taskNotification : true
                showDivider: false
                onSwitchToggled: if (petSettings) petSettings.setTaskNotification(on)
            }
        }
    }
}