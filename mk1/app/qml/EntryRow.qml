import QtQuick
import QtQuick.Layouts
import QtQuick.Window
import Crusader

// Una cuenta en la lista, en movil y en escritorio.
Rectangle {
    id: row

    required property string entryId
    required property string name
    required property string username
    property bool selected: false
    // Elegida con el teclado, aun sin abrir.
    property bool current: false

    readonly property real scaleFactor: Window.window?.scaleFactor ?? 1

    signal clicked

    height: 64 * scaleFactor
    radius: 12
    color: selected ? Qt.tint("#161616", Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.12)) : (hover.hovered && !mobileUi ? "#1e1e1e" : "#161616")
    border.color: selected || current ? Theme.accent : "#262626"
    border.width: 1

    HoverHandler {
        id: hover
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 14
        anchors.rightMargin: 14
        spacing: 12

        Rectangle {
            Layout.preferredWidth: 36 * row.scaleFactor
            Layout.preferredHeight: 36 * row.scaleFactor
            radius: width / 2
            color: Theme.accent

            Text {
                anchors.centerIn: parent
                text: row.name.length > 0 ? row.name.charAt(0).toUpperCase() : "?"
                font.family: Theme.fontFamily
                font.bold: true
                color: Theme.background
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2

            Text {
                Layout.fillWidth: true
                text: row.name
                textFormat: Text.PlainText
                color: Theme.foreground
                font.family: Theme.fontFamily
                font.pixelSize: 15 * row.scaleFactor
                elide: Text.ElideRight
            }
            Text {
                Layout.fillWidth: true
                text: row.username.length > 0 ? row.username : "Sin usuario"
                textFormat: Text.PlainText
                color: Theme.foreground
                opacity: 0.55
                font.family: Theme.fontFamily
                font.pixelSize: 12 * row.scaleFactor
                elide: Text.ElideRight
            }
        }

        Text {
            text: "›"
            color: Theme.foreground
            opacity: 0.4
            font.pixelSize: 20 * row.scaleFactor
        }
    }

    MouseArea {
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        onClicked: row.clicked()
    }
}
