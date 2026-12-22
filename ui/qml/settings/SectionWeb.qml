import QtQuick 2.15
import QtQuick.Layouts 1.15
import ".."

Column {
    id: sec

    ThemeTokens { id: theme }

    property string searchText: ""
    signal editRequested(string kind)
    signal removeTokenRequested(string host)

    function matches(t, d, query) {
        var s = (query === undefined ? searchText : query)
        if (s.length === 0) return true
        var q = s.toLowerCase()
        return t.toLowerCase().indexOf(q) >= 0 || d.toLowerCase().indexOf(q) >= 0
    }
    function tokenHosts() {
        if (!petSettings) return []
        return Object.keys(petSettings.webTokenHosts())
    }
    function matchCount(query) {
        if ((query === undefined ? searchText : query).length === 0) return 0
        var n = 0
        if (matches(tr.id("#000557"), tr.id("#000558"), query)) ++n
        if (matches(tr.id("#000038"), tr.id("#000543"), query)) ++n
        var hs = tokenHosts()
        for (var i = 0; i < hs.length; ++i)
            if (matches(hs[i], "", query)) ++n
        return n
    }
    function rowCount() { return 2 + tokenHosts().length }

    spacing: theme.spaceMd

    Rectangle {
        width: parent ? parent.width : 0
        height: wcol.implicitHeight + theme.spaceSm * 2
        radius: theme.radiusCardSpec
        color: theme.surfaceCard
        border.width: theme.borderWidthCard
        border.color: theme.borderCard

        ColumnLayout {
            id: wcol
            height: implicitHeight
            x: theme.spaceSm
            y: theme.spaceSm
            width: parent.width - theme.spaceSm * 2
    spacing: 0

            SettingsRow {
                Layout.fillWidth: true
                visible: sec.matches(tr.id("#000557"), tr.id("#000558"))
                highlighted: sec.searchText.length > 0 && visible
                title: tr.id("#000557")
                desc: tr.id("#000558")
                showSwitch: true
                switchChecked: petSettings ? petSettings.webOpenNet : false
                showDivider: true
                onSwitchToggled: if (petSettings) petSettings.setWebOpenNet(on)
            }
            SettingsRow {
                Layout.fillWidth: true
                visible: sec.matches(tr.id("#000038"), tr.id("#000543"))
                highlighted: sec.searchText.length > 0 && visible
                title: tr.id("#000038")
                desc: tr.id("#000543")
                valueText: (typeof webRead !== "undefined" && webRead && webRead.searchKeySet())
                           ? tr.id("#000523") : tr.id("#000524")
                actionText: tr.id("#000520")
                showDivider: false
                onActionClicked: sec.editRequested("search")
            }
        }
    }

    Rectangle {
        width: parent ? parent.width : 0
        height: tcol.implicitHeight + theme.spaceSm * 2
        radius: theme.radiusCardSpec
        color: theme.surfaceCard
        border.width: theme.borderWidthCard
        border.color: theme.borderCard

        ColumnLayout {
            id: tcol
            height: implicitHeight
            x: theme.spaceSm
            y: theme.spaceSm
            width: parent.width - theme.spaceSm * 2
            spacing: 0

            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: theme.spaceMd
                Layout.rightMargin: theme.spaceSm
                Layout.topMargin: theme.spaceSm
                Layout.bottomMargin: theme.spaceXs
                Text {
                    Layout.fillWidth: true
                    text: tr.id("#000046")
                    font.pixelSize: theme.fontBodySpec
                    font.weight: Font.Medium
                    color: theme.inkPrimary
                }
                TextButton {
                    objectName: "webTokenAdd"
                    text: tr.id("#000058")
                    onClicked: sec.editRequested("token")
                }
            }
            Text {
                Layout.fillWidth: true
                Layout.leftMargin: theme.spaceMd
                Layout.bottomMargin: theme.spaceSm
                text: tr.id("#000544")
                font.pixelSize: theme.fontCaptionSpec
                color: theme.inkSecondary
                wrapMode: Text.Wrap
            }

            Repeater {
                model: sec.tokenHosts()
                delegate: SettingsRow {
                    Layout.fillWidth: true
                    visible: sec.matches(modelData, "")
                    highlighted: sec.searchText.length > 0 && visible
                    title: modelData
                    desc: petSettings.webTokenScheme(modelData) + " · "
                          + (petSettings.webTokenAccess(modelData) === "write" ? tr.id("#000048") : tr.id("#000049"))
                    actionText: tr.id("#000053")
                    showDivider: index < sec.tokenHosts().length - 1
                    onActionClicked: sec.removeTokenRequested(modelData)
                }
            }
            Text {
                Layout.fillWidth: true
                Layout.leftMargin: theme.spaceMd
                Layout.bottomMargin: theme.spaceSm
                visible: sec.tokenHosts().length === 0
                text: tr.id("#000054")
                font.pixelSize: theme.fontHint
                color: theme.inkTertiary
            }
        }
    }
}